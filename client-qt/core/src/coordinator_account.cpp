// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "cache.hpp"
#include "net/timestamp.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace binguschat::core::detail {

namespace {

    Failure not_signed_in()
    {
        return Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "not_signed_in", .message = "sign in to an ID server first" };
    }

    // Avatar file names are the server's content hashes: nothing that could leave the folder.
    bool safe_file_name(std::string_view name)
    {
        return !name.empty() && name.size() <= 128 && name.front() != '.'
            && std::ranges::all_of(name, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_'; });
    }

} // namespace

bool is_issuer_avatar(const std::string& issuer, const std::string& url)
{
    std::string prefix = issuer + "/avatars/";

    return !issuer.empty() && url.starts_with(prefix) && safe_file_name(std::string_view { url }.substr(prefix.size()));
}

std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const std::string& issuer, const std::string& url)
{
    if (!is_issuer_avatar(issuer, url)) {
        return std::nullopt;
    }

    std::string prefix = issuer + "/avatars/";
    std::string folder = issuer;
    std::ranges::replace_if(folder, [](char c) { return !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'); }, '_');

    return cache_directory / "avatars" / folder / url.substr(prefix.size());
}

std::optional<std::filesystem::path> avatar_path(const std::filesystem::path& cache_directory, const Account& account)
{
    return account.avatar ? avatar_path(cache_directory, account.issuer, *account.avatar) : std::nullopt;
}

void Coordinator::handle_sign_out(SignOut&&)
{
    forget_account(Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "signed_out", .message = "signed out on this device" }, true);
}

void Coordinator::start_account(RequestId request, AccountFlow flow, const std::function<net::HttpRequest(const std::string&, const std::string&)>& build)
{
    if (!id_session_) {
        outbox_->push(AccountActionFailed { request, not_signed_in() });
        return;
    }

    flow.id_token = id_session_->token;
    flows_[request.value] = std::move(flow);
    send(request, build(id_session_->account.issuer, id_session_->token));
}

void Coordinator::advance(RequestId request, AccountFlow& flow, net::HttpResult&& result)
{
    using Kind = AccountFlow::Kind;

    // Signed out (or in again) while it ran: the answer is about a session we no longer hold.
    if (!current_id_token(flow.id_token)) {
        fail(request, not_signed_in());
        return;
    }

    AccountActionDone done { .request = request, .recovery_code = std::nullopt, .verification_email_sent = false };
    AccountFlow finished = flow;

    switch (flow.kind) {
    case Kind::PROFILE:
    case Kind::USERNAME: {
        auto profile = net::decode_response<net::id_api::ProfileResponse>(std::move(result));

        if (!profile) {
            fail(request, failure_from(profile.error()));
            return;
        }

        flows_.erase(request.value);
        apply_profile(std::move(*profile));
        break;
    }

    case Kind::AVATAR: {
        auto avatar = net::decode_response<net::id_api::AvatarResponse>(std::move(result));

        if (!avatar) {
            fail(request, failure_from(avatar.error()));
            return;
        }

        flows_.erase(request.value);
        id_session_->account.avatar = std::move(avatar->avatar);
        id_session_->account.profile_version = avatar->profile_version;
        account_changed();
        break;
    }

    case Kind::EMAIL: {
        auto email = net::decode_response<net::id_api::EmailChangeResponse>(std::move(result));

        if (!email) {
            fail(request, failure_from(email.error()));
            return;
        }

        flows_.erase(request.value);
        done.verification_email_sent = email->verification_email_sent;
        break;
    }

    case Kind::PASSWORD:
    case Kind::RECOVERY_CODE: {
        auto code = net::decode_response<net::id_api::RecoveryCodeResponse>(std::move(result));

        if (!code) {
            fail(request, failure_from(code.error()));
            return;
        }

        flows_.erase(request.value);
        done.recovery_code = std::move(code->recovery_code);
        break;
    }

    case Kind::SESSIONS: {
        auto listed = net::decode_response<std::vector<net::id_api::SessionData>>(std::move(result));

        if (!listed) {
            fail(request, failure_from(listed.error()));
            return;
        }

        std::vector<IdSessionInfo> sessions;

        for (auto& data : *listed) {
            auto created = net::parse_timestamp(data.created_at);
            auto active = net::parse_timestamp(data.last_activity_at);
            auto expires = net::parse_timestamp(data.expires_at);

            if (!created || !active || !expires) {
                fail(request, Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "invalid session times" });
                return;
            }

            sessions.push_back({ .id = std::move(data.session_id), .created_at = *created, .last_activity_at = *active, .expires_at = *expires,
                .current = data.current });
        }

        std::ranges::sort(sessions, std::ranges::greater { }, &IdSessionInfo::last_activity_at);

        flows_.erase(request.value);
        outbox_->push(IdSessionsListed { request, std::move(sessions) });
        return;
    }

    case Kind::REVOKE:
    case Kind::EVERYWHERE:
    case Kind::DELETE: {
        auto ended = net::decode_response<net::NoContent>(std::move(result));

        if (!ended) {
            fail(request, failure_from(ended.error()));
            return;
        }

        flows_.erase(request.value);
        break;
    }
    }

    outbox_->push(std::move(done));

    // Some changes end this device's ID session; the server already did, so only the guilds are told.
    switch (finished.kind) {
    case Kind::PASSWORD:
        // Guild sessions stay: signing in again with the new password picks them up.
        sign_out(Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "password_changed", .message = "the password was changed" });
        break;
    case Kind::REVOKE:
        if (finished.session_id == id_session_->session_id) {
            forget_account(Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "signed_out", .message = "this session was ended" }, false);
        }

        break;
    case Kind::EVERYWHERE:
        forget_account(Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "signed_out_everywhere", .message = "signed out on every device" }, false);
        break;
    case Kind::DELETE:
        forget_account(Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "account_deleted", .message = "the account was deleted" }, false);
        break;
    default:
        break;
    }
}

void Coordinator::account_failed(RequestId request, const AccountFlow& flow, Failure failure)
{
    bool session_gone = failure.kind == FailureKind::SERVER && failure.code == "invalid_session" && current_id_token(flow.id_token);
    outbox_->push(AccountActionFailed { request, failure });

    // The ID session ended elsewhere (revoked, expired): the same as the keep-alive finding out.
    if (session_gone) {
        sign_out(std::move(failure));
    }
}

void Coordinator::apply_me(net::id_api::MeResponse&& me)
{
    Account& account = id_session_->account;

    account.username = std::move(me.username);
    account.display_name = std::move(me.display_name);
    account.email_verified = me.email_verified;
    account.bio = std::move(me.bio);
    account.avatar = std::move(me.avatar);
    account.profile_version = me.profile_version;
    account.email = std::move(me.email).value_or("");
    account.activation_pending = me.activation_pending;
    account_changed();
}

void Coordinator::apply_profile(net::id_api::ProfileResponse&& profile)
{
    Account& account = id_session_->account;

    account.username = std::move(profile.username);
    account.display_name = std::move(profile.display_name);
    account.bio = std::move(profile.bio);
    account.avatar = std::move(profile.avatar);
    account.profile_version = profile.profile_version;
    account_changed();
}

void Coordinator::account_changed()
{
    Account& account = id_session_->account;

    // The file shown is the current avatar's, or none until it is downloaded.
    std::optional<std::filesystem::path> wanted = cache_directory_ ? avatar_path(*cache_directory_, account) : std::nullopt;

    if (account.avatar_file != wanted) {
        account.avatar_file = std::nullopt;
    }

    save(storage::SaveIdSession { *id_session_ });
    outbox_->push(AccountUpdated { account, id_session_->expires_at });
    fetch_avatar();
    check_profiles();
}

void Coordinator::fetch_avatar()
{
    if (!id_session_ || !cache_directory_ || id_session_->account.avatar_file) {
        return;
    }

    const Account& account = id_session_->account;
    auto path = avatar_path(*cache_directory_, account);

    if (!path || downloads_.account_avatar_running(account.avatar)) {
        return;
    }

    RequestId request = internal_request();
    downloads_.start_account_avatar(*account.avatar);
    flows_[request.value] = AvatarFlow { *account.avatar };
    send(request, net::id_api::download_avatar(*account.avatar, *path));
}

void Coordinator::advance(RequestId request, AvatarFlow& flow, net::HttpResult&& result)
{
    auto downloaded = net::decode_response<net::NoContent>(std::move(result));

    if (!downloaded) {
        fail(request, failure_from(downloaded.error()));
        return;
    }

    AvatarFlow done = std::move(flow);
    flows_.erase(request.value);
    downloads_.finish_account_avatar();

    // Still the account's avatar: show it. Otherwise the newer one is fetched.
    if (id_session_ && id_session_->account.avatar == done.url && cache_directory_) {
        id_session_->account.avatar_file = avatar_path(*cache_directory_, id_session_->account);
        outbox_->push(AccountUpdated { id_session_->account, id_session_->expires_at });
        return;
    }

    fetch_avatar();
}

void Coordinator::avatar_failed(const AvatarFlow&)
{
    // Initials stand in for it; the next account change (at the latest, tomorrow's refresh) tries again.
    downloads_.finish_account_avatar();
}

void Coordinator::handle_fetch_avatar(FetchAvatar&& command)
{
    auto path = cache_directory_ ? avatar_path(*cache_directory_, command.issuer, command.url) : std::nullopt;

    if (!path) {
        outbox_->push(AvatarFailed { command.request, command.url,
            Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_avatar", .message = "not an avatar on its ID server, or no cache directory" } });
        return;
    }

    // The cache sweep and leaving a guild delete files: what was fetched once may be gone.
    if (std::error_code error; std::filesystem::exists(*path, error)) {
        touch_cached_file(*path);
        outbox_->push(AvatarReady { command.request, command.url, *path });
        return;
    }

    if (downloads_.wait_for_member_avatar(command.url, *path, command.request)) {
        run_member_avatars();
    }
}

void Coordinator::handle_fetch_guild_icon(FetchGuildIcon&& command)
{
    auto path = cache_directory_ ? guild_icon_path(*cache_directory_, command.origin, command.hash) : std::nullopt;

    if (!guilds_.contains(command.origin) || !path) {
        outbox_->push(GuildIconFailed { command.request, command.origin, command.hash,
            Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = "fetching a guild picture needs a guild session, a picture hash and a cache directory" } });
        return;
    }

    if (std::error_code error; std::filesystem::exists(*path, error)) {
        touch_cached_file(*path);
        outbox_->push(GuildIconReady { command.request, command.origin, command.hash, *path });
        return;
    }

    flows_[command.request.value] = GuildIconFlow { .origin = command.origin, .hash = command.hash };
    send_guild(command.request, command.origin, net::guild_api::download_icon(command.origin, command.hash, *path));
}

void Coordinator::advance(RequestId request, GuildIconFlow& flow, net::HttpResult&& result)
{
    auto downloaded = net::decode_response<net::NoContent>(std::move(result));

    if (!downloaded) {
        fail(request, failure_from(downloaded.error()));
        return;
    }

    GuildIconFlow done = std::move(flow);
    flows_.erase(request.value);

    if (auto path = cache_directory_ ? guild_icon_path(*cache_directory_, done.origin, done.hash) : std::nullopt) {
        outbox_->push(GuildIconReady { request, std::move(done.origin), std::move(done.hash), std::move(*path) });
    }
}

void Coordinator::handle_fetch_guild_emoji(FetchGuildEmoji&& command)
{
    auto path = cache_directory_ ? guild_emoji_path(*cache_directory_, command.origin, command.hash) : std::nullopt;

    if (!guilds_.contains(command.origin) || !path) {
        outbox_->push(GuildEmojiFailed { command.request, command.origin, command.hash,
            Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = "fetching an emoji needs a guild session, an image hash and a cache directory" } });
        return;
    }

    if (std::error_code error; std::filesystem::exists(*path, error)) {
        touch_cached_file(*path);
        outbox_->push(GuildEmojiReady { command.request, command.origin, command.hash, *path });
        return;
    }

    flows_[command.request.value] = GuildEmojiFlow { .origin = command.origin, .hash = command.hash };
    send_guild(command.request, command.origin, net::guild_api::download_emoji(command.origin, command.hash, *path));
}

void Coordinator::advance(RequestId request, GuildEmojiFlow& flow, net::HttpResult&& result)
{
    auto downloaded = net::decode_response<net::NoContent>(std::move(result));

    if (!downloaded) {
        fail(request, failure_from(downloaded.error()));
        return;
    }

    GuildEmojiFlow done = std::move(flow);
    flows_.erase(request.value);

    if (auto path = cache_directory_ ? guild_emoji_path(*cache_directory_, done.origin, done.hash) : std::nullopt) {
        outbox_->push(GuildEmojiReady { request, std::move(done.origin), std::move(done.hash), std::move(*path) });
    }
}

void Coordinator::run_member_avatars()
{
    // A guild's member list can name hundreds: a few at a time, so they never crowd out messages.
    constexpr int MAX_RUNNING = 4;

    while (auto next = downloads_.next_member_avatar(MAX_RUNNING)) {
        RequestId request = internal_request();
        flows_[request.value] = MemberAvatarFlow { next->url };
        send(request, net::id_api::download_avatar(next->url, next->path));
    }
}

void Coordinator::advance(RequestId request, MemberAvatarFlow& flow, net::HttpResult&& result)
{
    auto downloaded = net::decode_response<net::NoContent>(std::move(result));

    if (!downloaded) {
        fail(request, failure_from(downloaded.error()));
        return;
    }

    std::string url = std::move(flow.url);
    flows_.erase(request.value);
    member_avatar_finished(url, std::nullopt);
}

void Coordinator::member_avatar_finished(const std::string& url, std::optional<Failure> failure)
{
    auto done = downloads_.finish_member_avatar(url);

    if (done) {
        for (RequestId request : done->waiting) {
            if (failure) {
                outbox_->push(AvatarFailed { request, url, *failure });
            } else {
                outbox_->push(AvatarReady { request, url, done->path });
            }
        }
    }

    run_member_avatars();
}

void Coordinator::advance(RequestId request, RevokeFlow&, net::HttpResult&&)
{
    flows_.erase(request.value);
}

void Coordinator::forget_account(Failure reason, bool revoke_id_session)
{
    // Nothing started for this account may act on the next one.
    cancel_account_flows();

    // While the secrets are still here, so a copy of the database is worth nothing. Best effort.
    auto revoke = [this](net::HttpRequest http_request) {
        RequestId request = internal_request();
        flows_[request.value] = RevokeFlow { };
        http_request.finish_on_shutdown = true;
        send(request, std::move(http_request));
    };

    if (revoke_id_session && id_session_) {
        revoke(net::id_api::logout(id_session_->account.issuer, id_session_->token));
    }

    for (const auto& [origin, record] : guilds_) {
        net::HttpRequest end = net::guild_api::end_session(origin, record.session_id);
        net::authorize(end, record.token);
        revoke(std::move(end));
    }

    clear_account_state();
    id_session_.reset();
    owner_.reset();
    keep_alive_ = { };

    save(storage::ForgetAccount { cache_directory_ });
    outbox_->push(SignedOut { std::move(reason), true });
}

void Coordinator::cancel_account_flows()
{
    std::erase_if(flows_, [this](const auto& entry) {
        if (std::holds_alternative<RevokeFlow>(entry.second)) {
            return false;
        }

        cancel_transfer(entry.first);
        return true;
    });
}

void Coordinator::clear_account_state()
{
    end_voice("signed_out");

    // A late answer would publish the old account's data as the new one's, or end its session.
    cancel_account_flows();
    loading_.clear();
    downloads_.forget_running();

    // Their fetches were just cancelled; asking again starts new ones.
    Failure cancelled { .kind = FailureKind::NOT_SIGNED_IN, .code = "cancelled", .message = "the account changed" };

    for (auto& [key, requests] : std::exchange(profile_waiting_, { })) {
        for (RequestId request : requests) {
            outbox_->push(ProfileFetchFailed { request, key.first, key.second, cancelled });
        }
    }

    // The report in flight may never answer once its flow is gone.
    voice_self_in_flight_ = false;
    voice_self_dirty_ = false;
    voice_self_attempts_ = 0;
    voice_self_retry_at_.reset();

    guilds_.clear();
    upkeep_.clear();
    outdated_.clear();
    polls_.clear();
    live_.clear();
    buffered_.clear();
    states_.clear();
    unsaved_states_.clear();
    windows_.clear();
    unsent_.clear();
    reload_.clear();
    voice_states_.clear();
    presence_reports_.clear();
    presences_.clear();
    typing_.clear();
    typing_reported_.clear();
}

} // namespace binguschat::core::detail
