// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/protocol.hpp"

#include "net/api.hpp"

#include <chrono>
#include <format>
#include <string>
#include <utility>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::size_t MAX_DISCOVERY_BYTES = 64 * 1024;
    constexpr std::chrono::milliseconds DISCOVERY_TIMEOUT = 10s;

    // Files move slowly on poor connections; a stalled one still fails eventually.
    constexpr std::chrono::milliseconds FILE_TIMEOUT = 10min;
    constexpr std::size_t MAX_DOWNLOAD_BYTES = std::size_t { 1 } << 30;

    // A held poll answers by the end of its wait; this covers the exchange around it.
    constexpr std::chrono::milliseconds POLL_TIMEOUT_MARGIN = 20s;

    // Calls to a server's API name the protocol version we speak; discovery and files do not need it.
    template <typename... Body>
    HttpRequest versioned_request(int version, HttpMethod method, std::string url, const Body&... body)
    {
        HttpRequest request = api_request(method, std::move(url), body...);
        request.headers.push_back({ PROTOCOL_HEADER, std::to_string(version) });
        return request;
    }

    template <typename... Body>
    HttpRequest id_request(HttpMethod method, std::string url, const Body&... body)
    {
        return versioned_request(id_api::PROTOCOL_VERSION, method, std::move(url), body...);
    }

    template <typename... Body>
    HttpRequest guild_request(HttpMethod method, std::string url, const Body&... body)
    {
        return versioned_request(guild_api::PROTOCOL_VERSION, method, std::move(url), body...);
    }

} // namespace

namespace id_api {

    HttpRequest login(const std::string& issuer, const LoginBody& body)
    {
        return id_request(HttpMethod::POST, issuer + "/api/v1/auth/login", body);
    }

    HttpRequest logout(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/auth/logout");
        authorize(request, token);
        return request;
    }

    HttpRequest logout_all(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/auth/logout-all", body);
        authorize(request, token);
        return request;
    }

    HttpRequest me(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = id_request(HttpMethod::GET, issuer + "/api/v1/me");
        authorize(request, token);
        return request;
    }

    HttpRequest update_profile(const std::string& issuer, const std::string& token, const ProfileBody& body)
    {
        HttpRequest request = id_request(HttpMethod::PATCH, issuer + "/api/v1/me", body);
        authorize(request, token);
        return request;
    }

    HttpRequest set_avatar(const std::string& issuer, const std::string& token, std::string image, const std::string& content_type)
    {
        HttpRequest request = id_request(HttpMethod::PUT, issuer + "/api/v1/me/avatar");
        request.headers.push_back({ "Content-Type", content_type });
        request.body = std::move(image);
        request.timeout = FILE_TIMEOUT;
        authorize(request, token);
        return request;
    }

    HttpRequest remove_avatar(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = id_request(HttpMethod::DELETE_, issuer + "/api/v1/me/avatar");
        authorize(request, token);
        return request;
    }

    HttpRequest change_username(const std::string& issuer, const std::string& token, const UsernameBody& body)
    {
        HttpRequest request = id_request(HttpMethod::PATCH, issuer + "/api/v1/me/username", body);
        authorize(request, token);
        return request;
    }

    HttpRequest change_email(const std::string& issuer, const std::string& token, const EmailBody& body)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/me/email-change", body);
        authorize(request, token);
        return request;
    }

    HttpRequest change_password(const std::string& issuer, const std::string& token, const PasswordChangeBody& body)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/me/password", body);
        authorize(request, token);
        return request;
    }

    HttpRequest regenerate_recovery_code(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/me/recovery-code/regenerate", body);
        authorize(request, token);
        return request;
    }

    HttpRequest sessions(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = id_request(HttpMethod::GET, issuer + "/api/v1/me/sessions");
        authorize(request, token);
        return request;
    }

    HttpRequest revoke_session(const std::string& issuer, const std::string& token, const std::string& session_id)
    {
        HttpRequest request = id_request(HttpMethod::DELETE_, std::format("{}/api/v1/me/sessions/{}", issuer, session_id));
        authorize(request, token);
        return request;
    }

    HttpRequest delete_account(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = id_request(HttpMethod::DELETE_, issuer + "/api/v1/me", body);
        authorize(request, token);
        return request;
    }

    HttpRequest public_profile(const std::string& issuer, const std::string& subject)
    {
        return id_request(HttpMethod::GET, std::format("{}/api/v1/users/{}", issuer, subject));
    }

    HttpRequest download_avatar(const std::string& url, const std::filesystem::path& destination)
    {
        HttpRequest request = api_request(HttpMethod::GET, url);
        request.response_file = destination;
        request.timeout = FILE_TIMEOUT;
        return request;
    }

    HttpRequest guild_admission(const std::string& issuer, const std::string& token, const AdmissionBody& body)
    {
        HttpRequest request = id_request(HttpMethod::POST, issuer + "/api/v1/auth/guild-admission", body);
        authorize(request, token);
        return request;
    }

} // namespace id_api

namespace guild_api {

    HttpRequest discovery(const std::string& origin)
    {
        HttpRequest request = api_request(HttpMethod::GET, origin + "/.well-known/binguschat-guild");
        request.timeout = DISCOVERY_TIMEOUT;
        request.max_response_bytes = MAX_DISCOVERY_BYTES;
        return request;
    }

    HttpRequest create_challenge(const std::string& origin)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/auth/challenges");
    }

    HttpRequest create_session(const std::string& origin, const CreateSessionBody& body)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/auth/sessions", body);
    }

    HttpRequest snapshot(const std::string& origin)
    {
        return guild_request(HttpMethod::GET, origin + "/api/v1/snapshot");
    }

    HttpRequest members(const std::string& origin, const std::optional<std::string>& after)
    {
        // Member IDs are UUIDs, so they need no escaping in the query.
        std::string url = std::format("{}/api/v1/members?limit={}", origin, MEMBER_PAGE_SIZE);

        if (after) {
            url += "&after=" + *after;
        }

        return guild_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest renew_session(const std::string& origin)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/renew");
    }

    HttpRequest end_session(const std::string& origin, const std::string& session_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/auth/sessions/{}", origin, session_id));
    }

    HttpRequest revalidate_session(const std::string& origin, const ProofBody& body)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/revalidate", body);
    }

    HttpRequest messages(const std::string& origin, const std::string& channel_id, const std::optional<std::string>& before,
        const std::optional<std::string>& after, int limit)
    {
        std::string url = std::format("{}/api/v1/channels/{}/messages?limit={}", origin, channel_id, limit);

        if (before) {
            url += "&before=" + *before;
        }

        if (after) {
            url += "&after=" + *after;
        }

        return guild_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest search_messages(const std::string& origin, const SearchQuery& query)
    {
        std::string url = std::format("{}/api/v1/search/messages?limit={}", origin, SEARCH_PAGE_SIZE);

        auto add = [&](std::string_view name, std::string_view value) {
            url += std::format("&{}={}", name, query_escape(value));
        };

        if (!query.text.empty()) {
            add("q", query.text);
        }

        for (const auto& id : query.author_ids) {
            add("author_id", id);
        }

        for (const auto& id : query.channel_ids) {
            add("channel_id", id);
        }

        for (const auto& id : query.mentions) {
            add("mentions", id);
        }

        if (query.has) {
            add("has", *query.has);
        }

        if (query.from) {
            add("from", *query.from);
        }

        if (query.until) {
            add("until", *query.until);
        }

        if (query.before) {
            add("before", *query.before);
        }

        return guild_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest send_message(const std::string& origin, const std::string& channel_id, const SendMessageBody& body)
    {
        return guild_request(HttpMethod::POST, std::format("{}/api/v1/channels/{}/messages", origin, channel_id), body);
    }

    HttpRequest edit_message(const std::string& origin, const std::string& channel_id, const std::string& message_id,
        const EditMessageBody& body)
    {
        return guild_request(HttpMethod::PATCH, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id), body);
    }

    HttpRequest upload_attachment(const std::string& origin, const std::filesystem::path& file, const std::string& filename)
    {
        HttpRequest request = guild_request(HttpMethod::POST, std::format("{}/api/v1/attachments?filename={}", origin, query_escape(filename)));
        request.headers.push_back({ "Content-Type", "application/octet-stream" });
        request.body_file = file;
        request.timeout = FILE_TIMEOUT;
        return request;
    }

    HttpRequest download_attachment(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& destination)
    {
        HttpRequest request = api_request(HttpMethod::GET, std::format("{}/attachments/{}", origin, attachment_id));
        request.response_file = destination;
        request.timeout = FILE_TIMEOUT;
        request.max_response_bytes = MAX_DOWNLOAD_BYTES;
        return request;
    }

    HttpRequest upload_thumbnail(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& file)
    {
        HttpRequest request = guild_request(HttpMethod::PUT, std::format("{}/api/v1/attachments/{}/thumbnail", origin, attachment_id));
        request.headers.push_back({ "Content-Type", "image/jpeg" });
        request.body_file = file;
        return request;
    }

    HttpRequest download_thumbnail(const std::string& origin, const std::string& attachment_id, const std::filesystem::path& destination)
    {
        HttpRequest request = api_request(HttpMethod::GET, std::format("{}/attachments/{}/thumbnail", origin, attachment_id));
        request.response_file = destination;
        return request;
    }

    HttpRequest read_attachment(const std::string& origin, const std::string& attachment_id)
    {
        return api_request(HttpMethod::GET, std::format("{}/attachments/{}", origin, attachment_id));
    }

    HttpRequest delete_message(const std::string& origin, const std::string& channel_id, const std::string& message_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id));
    }

    HttpRequest react(const std::string& origin, const std::string& channel_id, const std::string& message_id, const std::string& emoji, bool add)
    {
        return guild_request(add ? HttpMethod::PUT : HttpMethod::DELETE_,
            std::format("{}/api/v1/channels/{}/messages/{}/reactions/{}", origin, channel_id, message_id, query_escape(emoji)));
    }

    HttpRequest pins(const std::string& origin, const std::string& channel_id, const std::optional<std::string>& before)
    {
        std::string url = std::format("{}/api/v1/channels/{}/pins?limit={}", origin, channel_id, PIN_PAGE_SIZE);

        if (before) {
            url += std::format("&before={}", *before);
        }

        return guild_request(HttpMethod::GET, url);
    }

    HttpRequest pin(const std::string& origin, const std::string& channel_id, const std::string& message_id, bool pin)
    {
        return guild_request(pin ? HttpMethod::PUT : HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}/pins/{}", origin, channel_id, message_id));
    }

    HttpRequest update_guild(const std::string& origin, const GuildPatch& body)
    {
        return guild_request(HttpMethod::PATCH, origin + "/api/v1/guild", body);
    }

    HttpRequest set_icon(const std::string& origin, std::string image, const std::string& content_type)
    {
        HttpRequest request = guild_request(HttpMethod::PUT, origin + "/api/v1/guild/icon");
        request.headers.push_back({ "Content-Type", content_type });
        request.body = std::move(image);
        request.timeout = FILE_TIMEOUT;
        return request;
    }

    HttpRequest remove_icon(const std::string& origin)
    {
        return guild_request(HttpMethod::DELETE_, origin + "/api/v1/guild/icon");
    }

    HttpRequest download_icon(const std::string& origin, const std::string& hash, const std::filesystem::path& destination)
    {
        HttpRequest request = api_request(HttpMethod::GET, std::format("{}/icons/{}.webp", origin, hash));
        request.response_file = destination;
        request.timeout = FILE_TIMEOUT;
        request.max_response_bytes = MAX_DOWNLOAD_BYTES;
        return request;
    }

    HttpRequest create_emoji(const std::string& origin, const std::string& name, std::string image, const std::string& content_type)
    {
        HttpRequest request = guild_request(HttpMethod::POST, std::format("{}/api/v1/emojis?name={}", origin, query_escape(name)));
        request.headers.push_back({ "Content-Type", content_type });
        request.body = std::move(image);
        request.timeout = FILE_TIMEOUT;
        return request;
    }

    HttpRequest rename_emoji(const std::string& origin, const std::string& emoji_id, const std::string& name)
    {
        return guild_request(HttpMethod::PATCH, std::format("{}/api/v1/emojis/{}", origin, emoji_id), EmojiPatch { name });
    }

    HttpRequest delete_emoji(const std::string& origin, const std::string& emoji_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/emojis/{}", origin, emoji_id));
    }

    HttpRequest download_emoji(const std::string& origin, const std::string& hash, const std::filesystem::path& destination)
    {
        HttpRequest request = api_request(HttpMethod::GET, std::format("{}/emojis/{}.webp", origin, hash));
        request.response_file = destination;
        request.timeout = FILE_TIMEOUT;
        request.max_response_bytes = MAX_DOWNLOAD_BYTES;
        return request;
    }

    HttpRequest create_channel(const std::string& origin, const ChannelBody& body)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/channels", body);
    }

    HttpRequest update_channel(const std::string& origin, const std::string& channel_id, const ChannelPatch& body)
    {
        return guild_request(HttpMethod::PATCH, std::format("{}/api/v1/channels/{}", origin, channel_id), body);
    }

    HttpRequest delete_channel(const std::string& origin, const std::string& channel_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}", origin, channel_id));
    }

    HttpRequest set_channel_override(const std::string& origin, const std::string& channel_id, const std::string& role_id,
        const OverrideBody& body)
    {
        return guild_request(HttpMethod::PUT, std::format("{}/api/v1/channels/{}/overrides/{}", origin, channel_id, role_id), body);
    }

    HttpRequest create_role(const std::string& origin, const RoleBody& body)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/roles", body);
    }

    HttpRequest update_role(const std::string& origin, const std::string& role_id, const RolePatch& body)
    {
        return guild_request(HttpMethod::PATCH, std::format("{}/api/v1/roles/{}", origin, role_id), body);
    }

    HttpRequest delete_role(const std::string& origin, const std::string& role_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/roles/{}", origin, role_id));
    }

    HttpRequest set_member_roles(const std::string& origin, const std::string& member_id, const MemberRolesBody& body)
    {
        return guild_request(HttpMethod::PUT, std::format("{}/api/v1/members/{}/roles", origin, member_id), body);
    }

    HttpRequest kick_member(const std::string& origin, const std::string& member_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/members/{}", origin, member_id));
    }

    HttpRequest leave(const std::string& origin)
    {
        return guild_request(HttpMethod::DELETE_, origin + "/api/v1/members/me");
    }

    HttpRequest bans(const std::string& origin)
    {
        return guild_request(HttpMethod::GET, origin + "/api/v1/bans");
    }

    HttpRequest ban_member(const std::string& origin, const std::string& member_id, const BanBody& body)
    {
        return guild_request(HttpMethod::PUT, std::format("{}/api/v1/bans/{}", origin, member_id), body);
    }

    HttpRequest unban_member(const std::string& origin, const std::string& member_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/bans/{}", origin, member_id));
    }

    HttpRequest invites(const std::string& origin)
    {
        return guild_request(HttpMethod::GET, origin + "/api/v1/invites");
    }

    HttpRequest create_invite(const std::string& origin, const InviteBody& body)
    {
        return guild_request(HttpMethod::POST, origin + "/api/v1/invites", body);
    }

    HttpRequest revoke_invite(const std::string& origin, const std::string& invite_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/invites/{}", origin, invite_id));
    }

    HttpRequest audit(const std::string& origin, const std::optional<std::string>& before)
    {
        // Entry IDs are UUIDs, so they need no escaping in the query.
        std::string url = std::format("{}/api/v1/audit?limit={}", origin, AUDIT_PAGE_SIZE);

        if (before) {
            url += "&before=" + *before;
        }

        return guild_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest join_voice(const std::string& origin, const std::string& channel_id)
    {
        return guild_request(HttpMethod::POST, std::format("{}/api/v1/channels/{}/voice", origin, channel_id));
    }

    HttpRequest typing(const std::string& origin, const std::string& channel_id)
    {
        return guild_request(HttpMethod::POST, std::format("{}/api/v1/channels/{}/typing", origin, channel_id));
    }

    HttpRequest presences(const std::string& origin)
    {
        return guild_request(HttpMethod::GET, origin + "/api/v1/presence");
    }

    HttpRequest report_presence(const std::string& origin, const PresenceBody& body)
    {
        return guild_request(HttpMethod::PUT, origin + "/api/v1/presence", body);
    }

    HttpRequest voice_states(const std::string& origin)
    {
        return guild_request(HttpMethod::GET, origin + "/api/v1/voice");
    }

    HttpRequest set_voice_self(const std::string& origin, const VoiceSelfBody& body)
    {
        return guild_request(HttpMethod::PUT, origin + "/api/v1/voice/self", body);
    }

    HttpRequest set_voice_server_mute(const std::string& origin, const std::string& channel_id, const std::string& member_id,
        const VoiceMuteBody& body)
    {
        return guild_request(HttpMethod::PUT, std::format("{}/api/v1/channels/{}/voice/members/{}", origin, channel_id, member_id), body);
    }

    HttpRequest disconnect_voice_member(const std::string& origin, const std::string& channel_id, const std::string& member_id)
    {
        return guild_request(HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}/voice/members/{}", origin, channel_id, member_id));
    }

    HttpRequest poll(const std::string& origin, const std::optional<std::string>& after, std::chrono::seconds wait)
    {
        // Cursors are checked to be decimal digits before they are stored, so they need no escaping.
        std::string url = std::format("{}/api/v1/events/poll?wait={}", origin, wait.count());

        if (after) {
            url += "&after=" + *after;
        }

        HttpRequest request = guild_request(HttpMethod::GET, std::move(url));
        request.timeout = wait + POLL_TIMEOUT_MARGIN;
        return request;
    }

} // namespace guild_api

} // namespace binguschat::core::net
