// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "binguschat/core/overloaded.hpp"
#include "net/timestamp.hpp"
#include "validation.hpp"

#include <chrono>
#include <format>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;
    using net::guild_api::Discovery;

    Failure failure(FailureKind kind, std::string code, std::string message)
    {
        return Failure { kind, std::move(code), std::move(message) };
    }

    std::optional<WallTime> timestamp(const std::string& text)
    {
        return net::parse_timestamp(text);
    }

} // namespace

Failure failure_from_http(const net::HttpError& error)
{
    FailureKind kind = FailureKind::NETWORK;

    switch (error.kind) {
    case net::HttpErrorKind::INVALID_REQUEST:
    case net::HttpErrorKind::INSECURE_URL:
        kind = FailureKind::INVALID_INPUT;
        break;
    case net::HttpErrorKind::TLS:
        kind = FailureKind::TLS;
        break;
    case net::HttpErrorKind::TIMEOUT:
        kind = FailureKind::TIMEOUT;
        break;
    case net::HttpErrorKind::TOO_LARGE:
        kind = FailureKind::PROTOCOL;
        break;
    default:
        break;
    }

    return failure(kind, std::string { net::to_string(error.kind) }, error.detail);
}

Failure failure_from(const net::ApiFailure& api_failure)
{
    return std::visit(Overloaded {
                          [](const net::HttpError& error) { return failure_from_http(error); },
                          [](const net::ApiProblem& problem) {
                              Failure reason = failure(FailureKind::SERVER, problem.error.code, problem.error.message);
                              reason.retry_after = problem.retry_after;

                              // Which fields were refused, and why: "display_name must contain ...".
                              if (!problem.error.details.empty()) {
                                  reason.message.clear();

                                  for (const auto& issue : problem.error.details) {
                                      reason.message += std::format("{}{} {}", reason.message.empty() ? "" : "; ", issue.field, issue.message);
                                      reason.fields.push_back(issue.field);
                                  }
                              }

                              return reason;
                          },
                          [](const net::JsonError& error) {
                              return failure(FailureKind::PROTOCOL, "unexpected_response", error.message);
                          },
                      },
        api_failure);
}

Coordinator::Coordinator(std::shared_ptr<Outbox> outbox, net::HttpClient& http, net::OriginPolicy policy,
    Address<storage::StorageMessage> storage, storage::StoredState restored, std::function<WallTime()> wall_clock,
    std::shared_ptr<VideoHub> video, std::optional<std::filesystem::path> cache_directory, std::shared_ptr<DebugLog> debug, bool preload_audio,
    KlipyConfig klipy)
    : outbox_ { std::move(outbox) }
    , http_ { &http }
    , policy_ { policy }
    , storage_ { std::move(storage) }
    , id_session_ { std::move(restored.id_session) }
    , owner_ { std::move(restored.owner) }
    , wall_clock_ { std::move(wall_clock) }
    , random_ { std::random_device { }() }
    , video_ { std::move(video) }
    , preload_audio_ { preload_audio }
    , klipy_ { std::move(klipy) }
{
    cache_directory_ = std::move(cache_directory);
    debug_ = std::move(debug);

    // How long the client was off is unknown, so sessions are renewed and polled right away.
    for (auto& record : restored.guilds) {
        std::string origin = record.guild.origin;

        // Shown until the guild's own state loads, which starts at once.
        if (record.state) {
            states_.emplace(origin, std::move(record.state));
        }

        guilds_.emplace(origin, std::move(record));
        schedule(origin, true);

        polls_[origin].next_attempt = wall_now();
    }

    for (const auto& setting : restored.settings) {
        restore_voice_setting(setting);
    }

    for (const auto& volume : restored.member_volumes) {
        member_volumes_[{ volume.issuer, volume.subject }] = volume.percent;
    }

    // Failed ones wait for the user.
    for (auto& message : restored.pending) {
        unsent_.add(std::move(message), wall_now());
    }

    keep_alive_.next_attempt = wall_now();
    next_cache_sweep_ = wall_now();
}

void Coordinator::on_start(Address<CoordinatorMessage> self)
{
    self_ = std::move(self);

    if (cache_directory_) {
        save(storage::CleanCache { });
    }

    // Requests need the coordinator's own address, so restored guilds start loading only now.
    for (const auto& [origin, record] : guilds_) {
        load_guild(origin);
    }

    fetch_avatar();

    if (preload_audio_) {
        preload_audio_devices();
    }
}

void Coordinator::handle(CoordinatorMessage&& message)
{
    std::visit(Overloaded {
                   [this](Command& command) {
                       std::visit(Overloaded {
                                      [this](Ping& ping) { handle_ping(std::move(ping)); },
                                      [this](SignIn& sign_in) { handle_sign_in(std::move(sign_in)); },
                                      [this](JoinGuild& join) { handle_join(std::move(join)); },
                                      [this](AnswerOriginChange& answer) { handle_answer(std::move(answer)); },
                                      [this](SetSetting& setting) { handle_setting(std::move(setting)); },
                                      [this](RefreshGuild& refresh) { handle_refresh(std::move(refresh)); },
                                      [this](RefreshAccount& refresh) { handle_refresh_account(std::move(refresh)); },
                                      [this](ViewGuild& view) { handle_view(std::move(view)); },
                                      [this](SetPresence& presence) { handle_presence(std::move(presence)); },
                                      [this](SendTyping& typing) { handle_typing(std::move(typing)); },
                                      [this](OpenChannel& open) { handle_open_channel(std::move(open)); },
                                      [this](CloseChannel& close) { handle_close_channel(std::move(close)); },
                                      [this](LoadOlderMessages& older) { handle_load_older(std::move(older)); },
                                      [this](LoadNewerMessages& newer) { handle_load_newer(std::move(newer)); },
                                      [this](LoadMessagesAround& around) { handle_load_around(std::move(around)); },
                                      [this](SendMessage& send) { handle_send(std::move(send)); },
                                      [this](RetryMessage& retry) { handle_retry(std::move(retry)); },
                                      [this](DiscardMessage& discard) { handle_discard(std::move(discard)); },
                                      [this](EditMessage& edit) { handle_edit(std::move(edit)); },
                                      [this](DeleteMessage& remove) { handle_delete(std::move(remove)); },
                                      [this](ReactToMessage& react) { handle_react(std::move(react)); },
                                      [this](PinMessage& pin) { handle_pin(std::move(pin)); },
                                      [this](ListPins& list) { handle_list_pins(std::move(list)); },
                                      [this](SaveDraft& draft) { handle_draft(std::move(draft)); },
                                      [this](FetchAttachment& fetch) { handle_fetch_attachment(std::move(fetch)); },
                                      [this](SignOut& sign_out) { handle_sign_out(std::move(sign_out)); },
                                      [this](FetchAvatar& fetch) { handle_fetch_avatar(std::move(fetch)); },
                                      [this](FetchGuildIcon& fetch) { handle_fetch_guild_icon(std::move(fetch)); },
                                      [this](FetchGuildEmoji& fetch) { handle_fetch_guild_emoji(std::move(fetch)); },
                                      [this](FetchProfile& fetch) { handle_fetch_profile(std::move(fetch)); },
                                      [this](ManageGuild& manage) { handle_manage(std::move(manage)); },
                                      [this](LeaveGuild& leave) { handle_leave(std::move(leave)); },
                                      [this](SearchMessages& search) { handle_search(std::move(search)); },
                                      [this](SearchGifs& search) { handle_search_gifs(std::move(search)); },
                                      [this](FetchGif& fetch) { handle_fetch_gif(std::move(fetch)); },
                                      [this](FetchLinkedImage& fetch) { handle_fetch_linked_image(std::move(fetch)); },
                                      [this](JoinVoice& join) { handle_join_voice(std::move(join)); },
                                      [this](LeaveVoice& leave) { handle_leave_voice(std::move(leave)); },
                                      [this](SetVoiceMuted& muted) { handle_voice_muted(std::move(muted)); },
                                      [this](SetVoiceDeafened& deafened) { handle_voice_deafened(std::move(deafened)); },
                                      [this](ListAudioDevices& list) { handle_list_devices(std::move(list)); },
                                      [this](SelectAudioDevice& select) { handle_select_device(std::move(select)); },
                                      [this](SetVideo& video) { handle_set_video(std::move(video)); },
                                      [this](WatchShareableApps& watch) { handle_watch_shareable_apps(std::move(watch)); },
                                      [this](WatchVideo& watch) { handle_watch_video(std::move(watch)); },
                                      [this](UnwatchVideo& unwatch) { handle_unwatch_video(std::move(unwatch)); },
                                      [this](SetScreenVolume& volume) { handle_screen_volume(std::move(volume)); },
                                      [this](SetMemberVolume& volume) { handle_member_volume(std::move(volume)); },
                                      [this](SetVoiceProcessing& processing) { handle_voice_processing(std::move(processing)); },
                                      [this](SetHardwareEncoding& encoding) { handle_hardware_encoding(encoding); },
                                      [this](CheckMicrophone& check) { handle_check_microphone(std::move(check)); },
                                      [this](UpdateProfile& update) {
                                          net::id_api::ProfileBody body { std::move(update.display_name), std::move(update.bio) };
                                          start_account(update.request, { .kind = AccountFlow::Kind::PROFILE }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::update_profile(issuer, token, body);
                                          });
                                      },
                                      [this](SetAvatar& avatar) {
                                          start_account(avatar.request, { .kind = AccountFlow::Kind::AVATAR }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::set_avatar(issuer, token, std::move(avatar.image), avatar.content_type);
                                          });
                                      },
                                      [this](RemoveAvatar& remove) {
                                          start_account(remove.request, { .kind = AccountFlow::Kind::PROFILE },
                                              [](const auto& issuer, const auto& token) { return net::id_api::remove_avatar(issuer, token); });
                                      },
                                      [this](ChangeUsername& change) {
                                          net::id_api::UsernameBody body { std::move(change.username), std::move(change.password) };
                                          start_account(change.request, { .kind = AccountFlow::Kind::USERNAME }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::change_username(issuer, token, body);
                                          });
                                      },
                                      [this](ChangeEmail& change) {
                                          net::id_api::EmailBody body { std::move(change.email), std::move(change.password) };
                                          start_account(change.request, { .kind = AccountFlow::Kind::EMAIL }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::change_email(issuer, token, body);
                                          });
                                      },
                                      [this](ChangePassword& change) {
                                          net::id_api::PasswordChangeBody body { std::move(change.current_password), std::move(change.new_password) };
                                          start_account(change.request, { .kind = AccountFlow::Kind::PASSWORD }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::change_password(issuer, token, body);
                                          });
                                      },
                                      [this](RegenerateRecoveryCode& regenerate) {
                                          net::id_api::PasswordBody body { std::move(regenerate.password) };
                                          start_account(regenerate.request, { .kind = AccountFlow::Kind::RECOVERY_CODE }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::regenerate_recovery_code(issuer, token, body);
                                          });
                                      },
                                      [this](ListIdSessions& list) {
                                          start_account(list.request, { .kind = AccountFlow::Kind::SESSIONS },
                                              [](const auto& issuer, const auto& token) { return net::id_api::sessions(issuer, token); });
                                      },
                                      [this](RevokeIdSession& revoke) {
                                          std::string id = revoke.session_id;
                                          start_account(revoke.request, { .kind = AccountFlow::Kind::REVOKE, .session_id = id }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::revoke_session(issuer, token, id);
                                          });
                                      },
                                      [this](SignOutEverywhere& everywhere) {
                                          net::id_api::PasswordBody body { std::move(everywhere.password) };
                                          start_account(everywhere.request, { .kind = AccountFlow::Kind::EVERYWHERE }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::logout_all(issuer, token, body);
                                          });
                                      },
                                      [this](DeleteAccount& remove) {
                                          net::id_api::PasswordBody body { std::move(remove.password) };
                                          start_account(remove.request, { .kind = AccountFlow::Kind::DELETE }, [&](const auto& issuer, const auto& token) {
                                              return net::id_api::delete_account(issuer, token, body);
                                          });
                                      },
                                  },
                           command);
                   },
                   [this](HttpDone& done) { handle_http(std::move(done)); },
                   [this](SocketReport& report) { handle_socket(std::move(report)); },
                   [this](CachedChannelLoaded& loaded) { handle_cached_channel(std::move(loaded)); },
                   [this](VoiceSocketReport& report) { handle_voice_socket(std::move(report)); },
                   [this](media::Event& event) { handle_media_event(std::move(event)); },
                   [this](AppAudioReport& report) { handle_app_audio(std::move(report)); },
                   [this](OpenMedia& open) { handle_open_media(std::move(open)); },
               },
        message);

    update_connections();
}

void Coordinator::on_unhandled(CoordinatorMessage&& message)
{
    // What the user wrote must survive: a message is queued for the next start, a draft is saved.
    if (auto* command = std::get_if<Command>(&message)) {
        if (auto* setting = std::get_if<SetSetting>(command)) {
            handle_setting(std::move(*setting));
        } else if (auto* send = std::get_if<SendMessage>(command); send != nullptr && !send->content.empty() && is_uuid(send->channel_id)) {
            static_cast<void>(queue_message(std::move(*send)));
        } else if (auto* draft = std::get_if<SaveDraft>(command)) {
            handle_draft(std::move(*draft));
        }
    } else if (auto* media = std::get_if<OpenMedia>(&message)) {
        media->stream->close();
    }
}

void Coordinator::handle_ping(Ping&& ping)
{
    ++handled_;
    outbox_->push(Pong { ping.request, std::move(ping.text), handled_ });
}

void Coordinator::handle_sign_in(SignIn&& command)
{
    auto issuer = net::canonical_origin(command.issuer, policy_);

    if (!issuer) {
        outbox_->push(SignInFailed { command.request, failure(FailureKind::INVALID_INPUT, "invalid_origin", issuer.error()) });
        return;
    }

    flows_[command.request.value] = SignInFlow { .step = SignInFlow::Step::LOGIN, .issuer = *issuer, .token = { } };
    send(command.request, net::id_api::login(*issuer, { std::move(command.login), std::move(command.password) }));
}

void Coordinator::handle_join(JoinGuild&& command)
{
    if (!id_session_) {
        outbox_->push(GuildJoinFailed { command.request,
            failure(FailureKind::NOT_SIGNED_IN, "not_signed_in", "sign in to an ID server first") });
        return;
    }

    auto origin = net::canonical_origin(command.origin, policy_);

    if (!origin) {
        outbox_->push(GuildJoinFailed { command.request, failure(FailureKind::INVALID_INPUT, "invalid_origin", origin.error()) });
        return;
    }

    JoinFlow flow;
    flow.requested = *origin;
    flow.invite = std::move(command.invite);

    flows_[command.request.value] = std::move(flow);
    send(command.request, net::guild_api::discovery(*origin));
}

void Coordinator::handle_answer(AnswerOriginChange&& answer)
{
    auto found = flows_.find(answer.request.value);
    auto* flow = found == flows_.end() ? nullptr : std::get_if<JoinFlow>(&found->second);

    // Stale or duplicate answers are ignored.
    if (flow == nullptr || flow->step != JoinFlow::Step::AWAIT_CONFIRM) {
        return;
    }

    if (!answer.accept) {
        fail(answer.request, failure(FailureKind::DECLINED, "declined", "the origin change was declined"));
        return;
    }

    flow->step = JoinFlow::Step::DISCOVER_HOP;
    send(answer.request, net::guild_api::discovery(flow->canonical));
}

void Coordinator::handle_setting(SetSetting&& command)
{
    save(storage::SaveSetting { std::move(command.setting.key), std::move(command.setting.value) });
}

void Coordinator::handle_http(HttpDone&& done)
{
    transfers_.erase(done.request.value);

    // Session signals first, so the flow below already sees the updated session state.
    if (auto guild_call = guild_requests_.extract(done.request.value)) {
        observe_guild_response(guild_call.mapped(), done.result);
    }

    auto found = flows_.find(done.request.value);

    if (found == flows_.end()) {
        return;
    }

    std::visit([&](auto& flow) { advance(done.request, flow, std::move(done.result)); }, found->second);
}

void Coordinator::advance(RequestId request, SignInFlow& flow, net::HttpResult&& result)
{
    switch (flow.step) {
    case SignInFlow::Step::LOGIN: {
        auto login = net::decode_response<net::id_api::LoginResponse>(std::move(result));

        if (!login) {
            fail(request, failure_from(login.error()));
            return;
        }

        flow.step = SignInFlow::Step::ME;
        flow.token = std::move(login->token);
        send(request, net::id_api::me(flow.issuer, flow.token));
        return;
    }

    case SignInFlow::Step::ME: {
        auto me = net::decode_response<net::id_api::MeResponse>(std::move(result));

        if (!me) {
            fail(request, failure_from(me.error()));
            return;
        }

        // The ID server's identity is its configured issuer. Talking to it under another origin
        // would make every proof name a different issuer than the one the user chose.
        if (me->issuer != flow.issuer) {
            Failure mismatch = failure(FailureKind::PROTOCOL, "issuer_mismatch", std::format("this ID server's issuer is {}; sign in there instead", me->issuer));
            mismatch.subject = me->issuer;
            fail(request, std::move(mismatch));
            return;
        }

        auto expires_at = timestamp(me->expires_at);

        if (!expires_at) {
            fail(request, failure(FailureKind::PROTOCOL, "unexpected_response", "invalid session expiry"));
            return;
        }

        Account account {
            .id = std::move(me->id),
            .issuer = std::move(me->issuer),
            .username = std::move(me->username),
            .display_name = std::move(me->display_name),
            .email_verified = me->email_verified,
            .bio = std::move(me->bio),
            .avatar = std::move(me->avatar),
            .profile_version = me->profile_version,
            .email = std::move(me->email).value_or(""),
            .activation_pending = me->activation_pending,
            .avatar_file = std::nullopt,
        };

        // Another account's data is not this one's, even when the previous session already ended.
        // Clearing cancels every flow, this one too.
        std::string token = std::move(flow.token);
        flows_.erase(request.value);

        if (owner_ && (owner_->id != account.id || owner_->issuer != account.issuer)) {
            clear_account_state();
        }

        owner_ = storage::AccountOwner { .id = account.id, .issuer = account.issuer };
        id_session_ = storage::IdSessionRecord { std::move(me->session_id), std::move(token), *expires_at, account };
        save(storage::SaveIdSession { *id_session_ });
        signed_in();
        outbox_->push(SignedIn { request, std::move(account), *expires_at });
        fetch_avatar();
        return;
    }
    }
}

void Coordinator::advance(RequestId request, JoinFlow& flow, net::HttpResult&& result)
{
    switch (flow.step) {
    case JoinFlow::Step::DISCOVER:
    case JoinFlow::Step::DISCOVER_HOP: {
        auto discovery = net::decode_response<Discovery>(std::move(result));

        if (!discovery) {
            fail(request, failure_from(discovery.error()));
            return;
        }

        discovered(request, flow, std::move(*discovery));
        return;
    }

    case JoinFlow::Step::AWAIT_CONFIRM:
        // No request is in flight while waiting for the user.
        return;

    case JoinFlow::Step::CHALLENGE: {
        auto challenge = net::decode_response<net::guild_api::Challenge>(std::move(result));

        if (!challenge) {
            fail(request, failure_from(challenge.error()));
            return;
        }

        if (!id_session_) {
            fail(request, failure(FailureKind::NOT_SIGNED_IN, "not_signed_in", "the ID session ended"));
            return;
        }

        // The proof's audience is the canonical origin we talk to, never a value the guild sent.
        flow.step = JoinFlow::Step::PROOF;
        send(request, net::id_api::guild_admission(id_session_->account.issuer, id_session_->token, { .guild = flow.canonical, .challenge = std::move(challenge->challenge) }));
        return;
    }

    case JoinFlow::Step::PROOF: {
        auto admission = net::decode_response<net::id_api::AdmissionResponse>(std::move(result));

        if (!admission) {
            fail(request, failure_from(admission.error()));
            return;
        }

        flow.step = JoinFlow::Step::SESSION;
        send(request, net::guild_api::create_session(flow.canonical, { .proof = std::move(admission->proof), .invite = flow.invite }));
        return;
    }

    case JoinFlow::Step::SESSION: {
        auto session = net::decode_response<net::guild_api::Session>(std::move(result));

        if (!session) {
            fail(request, failure_from(session.error()));
            return;
        }

        auto idle = timestamp(session->idle_expires_at);
        auto revalidate = timestamp(session->identity_revalidate_at);
        auto hard = timestamp(session->identity_hard_expires_at);

        if (!session->token || !idle || !revalidate || !hard) {
            fail(request, failure(FailureKind::PROTOCOL, "unexpected_response", "incomplete guild session"));
            return;
        }

        Guild guild {
            .id = flow.discovery.guild_id,
            .origin = flow.canonical,
            .member_id = std::move(session->member_id),
            .idle_expires_at = *idle,
            .identity_revalidate_at = *revalidate,
            .identity_hard_expires_at = *hard,
            .revalidation_due = session->revalidation_due,
        };

        // Joining counts as viewing; joining again keeps the ranking.
        PollStats poll { };

        if (auto existing = guilds_.find(flow.canonical); existing != guilds_.end() && existing->second.guild.id == guild.id) {
            poll = std::move(existing->second.poll);
        }

        poll.last_viewed = wall_now();
        poll.tier = PollTier::WARM;

        guilds_[flow.canonical] = storage::GuildRecord { std::move(session->session_id), std::move(*session->token), guild, std::move(poll) };
        save(storage::SaveGuild { guilds_[flow.canonical] });
        schedule(flow.canonical, false);
        schedule_poll(flow.canonical, true);
        std::string origin = flow.canonical;
        flows_.erase(request.value);
        outbox_->push(GuildJoined { request, std::move(guild) });
        load_guild(origin);
        return;
    }
    }
}

void Coordinator::discovered(RequestId request, JoinFlow& flow, Discovery&& discovery)
{
    if (discovery.protocol_version != net::guild_api::PROTOCOL_VERSION) {
        const char* code = discovery.protocol_version > net::guild_api::PROTOCOL_VERSION ? "client_outdated" : "server_outdated";
        fail(request, failure(FailureKind::PROTOCOL, code, std::format("the guild speaks protocol version {}", discovery.protocol_version)));
        return;
    }

    if (!net::is_canonical_origin(discovery.origin, policy_)) {
        fail(request, failure(FailureKind::PROTOCOL, "invalid_origin", "the guild named an invalid canonical origin"));
        return;
    }

    if (flow.step == JoinFlow::Step::DISCOVER_HOP) {
        // The one allowed hop must name itself; anything else is a chain or a loop.
        if (discovery.origin != flow.canonical) {
            fail(request, failure(FailureKind::PROTOCOL, "discovery_chain", std::format("{} points on to {}; only one hop is allowed", flow.canonical, discovery.origin)));
            return;
        }

        flow.discovery = std::move(discovery);
        request_challenge(request, flow);
        return;
    }

    if (discovery.origin == flow.requested) {
        flow.canonical = flow.requested;
        flow.discovery = std::move(discovery);
        request_challenge(request, flow);
        return;
    }

    // Nothing from this first document carries over; only the origin it names, if confirmed.
    flow.canonical = discovery.origin;
    flow.step = JoinFlow::Step::AWAIT_CONFIRM;
    outbox_->push(ConfirmOriginChange { request, flow.requested, flow.canonical });
}

void Coordinator::request_challenge(RequestId request, JoinFlow& flow)
{
    flow.step = JoinFlow::Step::CHALLENGE;
    send(request, net::guild_api::create_challenge(flow.canonical));
}

bool Coordinator::send(RequestId request, net::HttpRequest http_request)
{
    auto self = *self_;

    auto started = http_->start(std::move(http_request), [self, request](net::HttpResult result) {
        // Dropped only if the coordinator has stopped.
        static_cast<void>(self.reply(HttpDone { request, std::move(result) }));
    });

    if (!started) {
        fail(request, failure(FailureKind::NETWORK, "busy", "too many requests in progress"));
        return false;
    }

    transfers_[request.value] = *started;
    return true;
}

void Coordinator::cancel_transfer(std::uint64_t request)
{
    guild_requests_.erase(request);

    if (auto transfer = transfers_.extract(request)) {
        http_->cancel(transfer.mapped());
    }
}

bool Coordinator::send_guild(RequestId request, const std::string& origin, net::HttpRequest http_request)
{
    auto found = guilds_.find(origin);

    if (found == guilds_.end()) {
        fail(request, failure(FailureKind::NOT_SIGNED_IN, "no_guild_session", std::format("no session with {}", origin)));
        return false;
    }

    net::authorize(http_request, found->second.token);
    guild_requests_[request.value] = origin;

    if (!send(request, std::move(http_request))) {
        guild_requests_.erase(request.value);
        return false;
    }

    return true;
}

void Coordinator::observe_guild_response(const std::string& origin, const net::HttpResult& result)
{
    if (!result) {
        return;
    }

    if (result->header("Binguschat-Revalidation-Due") == "true") {
        revalidate_soon(origin);
    }

    if (result->status != 401 && result->status != 403 && result->status != 426) {
        return;
    }

    net::ApiProblem problem = net::problem_from(*result);
    Failure reason = failure_from(net::ApiFailure { problem });

    if (problem.error.code == "identity_revalidation_required") {
        revalidate_soon(origin);
    } else if (problem.error.code == "invalid_session" || problem.error.code == "member_banned") {
        lose_guild(origin, std::move(reason));
    } else if (is_outdated(reason) && outdated_.insert(origin).second) {
        outbox_->push(GuildLoadFailed { origin, std::move(reason) });
    }
}

void Coordinator::save(storage::StorageMessage message)
{
    // A full storage inbox means the disk is far behind; the change still holds in memory.
    if (!storage_.send(std::move(message))) {
        outbox_->push(StorageFailed { "too many unsaved changes; some were not saved" });
    }
}

void Coordinator::fail(RequestId request, Failure reason)
{
    auto found = flows_.find(request.value);

    if (found == flows_.end()) {
        return;
    }

    // Copied out: the handlers below may start new flows, which can rehash the map.
    Flow flow = std::move(found->second);
    flows_.erase(found);

    std::visit(Overloaded {
                   [&](const SignInFlow&) { outbox_->push(SignInFailed { request, std::move(reason) }); },
                   [&](const JoinFlow&) { outbox_->push(GuildJoinFailed { request, std::move(reason) }); },
                   [&](const UpkeepFlow& upkeep) { upkeep_failed(upkeep, reason); },
                   [&](const KeepAliveFlow& keep_alive) { keep_alive_failed(keep_alive, reason); },
                   [&](const LoadFlow& load) { load_failed(load, reason); },
                   [&](const PollFlow& poll) { poll_failed(poll, reason); },
                   [&](const HistoryFlow& history) { history_failed(history, std::move(reason)); },
                   [&](const SendFlow& send) { send_failed(send, reason); },
                   [&](const UploadFlow& upload) { send_failed(SendFlow { upload.origin, upload.client_message_id }, reason); },
                   [&](const ThumbnailFlow& thumbnail) { thumbnail_finished(thumbnail); },
                   [&](const DownloadFlow& download) { download_finished(download, std::move(reason)); },
                   [&](const MessageActionFlow&) { outbox_->push(MessageActionFailed { request, std::move(reason) }); },
                   [&](const ReactionFlow& reaction) { reaction_failed(request, reaction, std::move(reason)); },
                   [&](const ManageFlow& manage) { outbox_->push(GuildActionFailed { request, manage.origin, std::move(reason) }); },
                   [&](const LeaveFlow& leave) { outbox_->push(GuildLeaveFailed { request, leave.origin, std::move(reason) }); },
                   [&](const SearchFlow& search) { outbox_->push(MessagesFailed { request, search.origin, std::move(reason) }); },
                   [&](const PinListFlow& list) { outbox_->push(PinsFailed { request, list.origin, list.channel_id, std::move(reason) }); },
                   [&](const PinFlow&) { outbox_->push(MessageActionFailed { request, std::move(reason) }); },
                   [&](const AccountFlow& account) { account_failed(request, account, std::move(reason)); },
                   [&](const AvatarFlow& avatar) { avatar_failed(avatar); },
                   [](const RevokeFlow&) { },
                   [&](const MemberAvatarFlow& avatar) { member_avatar_finished(avatar.url, std::move(reason)); },
                   [&](const GuildIconFlow& icon) { outbox_->push(GuildIconFailed { request, icon.origin, icon.hash, std::move(reason) }); },
                   [&](const GuildEmojiFlow& emoji) { outbox_->push(GuildEmojiFailed { request, emoji.origin, emoji.hash, std::move(reason) }); },
                   [&](const ProfileFlow& profile) { profile_finished({ profile.issuer, profile.subject }, std::unexpected { std::move(reason) }); },
                   [&](const VoiceJoinFlow&) { voice_join_failed(request, std::move(reason)); },
                   [&](const VoiceStatesFlow& states) { finish_voice_states(states.origin, std::nullopt); },
                   [&](const VoiceSelfFlow&) { voice_self_finished(std::move(reason)); },
                   [&](const PresenceReportFlow& report) { presence_report_failed(report); },
                   [&](const PresencesFlow& presences) { finish_presences(presences.origin, std::nullopt); },
                   [](const TypingFlow&) { },
                   [&](const GifSearchFlow&) { outbox_->push(GifSearchFailed { request, { GifProblem::UNREACHABLE, std::move(reason.message) } }); },
                   [&](const GifFetchFlow& gif) { outbox_->push(GifFetchFailed { request, gif.url, { GifProblem::UNREACHABLE, std::move(reason.message) } }); },
                   [&](const LinkedImageFlow&) { outbox_->push(LinkedImageFailed { request, std::move(reason.message) }); },
               },
        flow);
}

} // namespace binguschat::core::detail
