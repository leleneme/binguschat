// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/protocol.hpp"

#include "net/api.hpp"

#include <chrono>
#include <format>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::size_t MAX_DISCOVERY_BYTES = 64 * 1024;
    constexpr std::chrono::milliseconds DISCOVERY_TIMEOUT = 10s;

    // Files move slowly on poor connections; a stalled one still fails eventually.
    constexpr std::chrono::milliseconds FILE_TIMEOUT = 10min;
    constexpr std::size_t MAX_DOWNLOAD_BYTES = std::size_t { 1 } << 30;

    // Percent-encodes everything but unreserved characters (RFC 3986).
    std::string query_escape(std::string_view text)
    {
        std::string escaped;

        for (char c : text) {
            auto byte = static_cast<unsigned char>(c);
            bool unreserved = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || c == '-'
                || c == '.' || c == '_' || c == '~';

            escaped += unreserved ? std::string(1, c) : std::format("%{:02X}", byte);
        }

        return escaped;
    }

    // A held poll answers by the end of its wait; this covers the exchange around it.
    constexpr std::chrono::milliseconds POLL_TIMEOUT_MARGIN = 20s;

} // namespace

namespace id_api {

    HttpRequest login(const std::string& issuer, const LoginBody& body)
    {
        return api_request(HttpMethod::POST, issuer + "/api/v1/auth/login", body);
    }

    HttpRequest logout(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/auth/logout");
        authorize(request, token);
        return request;
    }

    HttpRequest logout_all(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/auth/logout-all", body);
        authorize(request, token);
        return request;
    }

    HttpRequest me(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::GET, issuer + "/api/v1/me");
        authorize(request, token);
        return request;
    }

    HttpRequest update_profile(const std::string& issuer, const std::string& token, const ProfileBody& body)
    {
        HttpRequest request = api_request(HttpMethod::PATCH, issuer + "/api/v1/me", body);
        authorize(request, token);
        return request;
    }

    HttpRequest set_avatar(const std::string& issuer, const std::string& token, std::string image, const std::string& content_type)
    {
        HttpRequest request = api_request(HttpMethod::PUT, issuer + "/api/v1/me/avatar");
        request.headers.push_back({ "Content-Type", content_type });
        request.body = std::move(image);
        request.timeout = FILE_TIMEOUT;
        authorize(request, token);
        return request;
    }

    HttpRequest remove_avatar(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::DELETE_, issuer + "/api/v1/me/avatar");
        authorize(request, token);
        return request;
    }

    HttpRequest change_username(const std::string& issuer, const std::string& token, const UsernameBody& body)
    {
        HttpRequest request = api_request(HttpMethod::PATCH, issuer + "/api/v1/me/username", body);
        authorize(request, token);
        return request;
    }

    HttpRequest change_email(const std::string& issuer, const std::string& token, const EmailBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/me/email-change", body);
        authorize(request, token);
        return request;
    }

    HttpRequest change_password(const std::string& issuer, const std::string& token, const PasswordChangeBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/me/password", body);
        authorize(request, token);
        return request;
    }

    HttpRequest regenerate_recovery_code(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/me/recovery-code/regenerate", body);
        authorize(request, token);
        return request;
    }

    HttpRequest sessions(const std::string& issuer, const std::string& token)
    {
        HttpRequest request = api_request(HttpMethod::GET, issuer + "/api/v1/me/sessions");
        authorize(request, token);
        return request;
    }

    HttpRequest revoke_session(const std::string& issuer, const std::string& token, const std::string& session_id)
    {
        HttpRequest request = api_request(HttpMethod::DELETE_, std::format("{}/api/v1/me/sessions/{}", issuer, session_id));
        authorize(request, token);
        return request;
    }

    HttpRequest delete_account(const std::string& issuer, const std::string& token, const PasswordBody& body)
    {
        HttpRequest request = api_request(HttpMethod::DELETE_, issuer + "/api/v1/me", body);
        authorize(request, token);
        return request;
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
        HttpRequest request = api_request(HttpMethod::POST, issuer + "/api/v1/auth/guild-admission", body);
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
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/challenges");
    }

    HttpRequest create_session(const std::string& origin, const CreateSessionBody& body)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions", body);
    }

    HttpRequest snapshot(const std::string& origin)
    {
        return api_request(HttpMethod::GET, origin + "/api/v1/snapshot");
    }

    HttpRequest members(const std::string& origin, const std::optional<std::string>& after)
    {
        // Member IDs are UUIDs, so they need no escaping in the query.
        std::string url = std::format("{}/api/v1/members?limit={}", origin, MEMBER_PAGE_SIZE);

        if (after) {
            url += "&after=" + *after;
        }

        return api_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest renew_session(const std::string& origin)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/renew");
    }

    HttpRequest end_session(const std::string& origin, const std::string& session_id)
    {
        return api_request(HttpMethod::DELETE_, std::format("{}/api/v1/auth/sessions/{}", origin, session_id));
    }

    HttpRequest revalidate_session(const std::string& origin, const ProofBody& body)
    {
        return api_request(HttpMethod::POST, origin + "/api/v1/auth/sessions/revalidate", body);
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

        return api_request(HttpMethod::GET, std::move(url));
    }

    HttpRequest send_message(const std::string& origin, const std::string& channel_id, const SendMessageBody& body)
    {
        return api_request(HttpMethod::POST, std::format("{}/api/v1/channels/{}/messages", origin, channel_id), body);
    }

    HttpRequest edit_message(const std::string& origin, const std::string& channel_id, const std::string& message_id,
        const EditMessageBody& body)
    {
        return api_request(HttpMethod::PATCH, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id), body);
    }

    HttpRequest upload_attachment(const std::string& origin, const std::filesystem::path& file, const std::string& filename)
    {
        HttpRequest request = api_request(HttpMethod::POST, std::format("{}/api/v1/attachments?filename={}", origin, query_escape(filename)));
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

    HttpRequest delete_message(const std::string& origin, const std::string& channel_id, const std::string& message_id)
    {
        return api_request(HttpMethod::DELETE_, std::format("{}/api/v1/channels/{}/messages/{}", origin, channel_id, message_id));
    }

    HttpRequest poll(const std::string& origin, const std::optional<std::string>& after, std::chrono::seconds wait)
    {
        // Cursors are checked to be decimal digits before they are stored, so they need no escaping.
        std::string url = std::format("{}/api/v1/events/poll?wait={}", origin, wait.count());

        if (after) {
            url += "&after=" + *after;
        }

        HttpRequest request = api_request(HttpMethod::GET, std::move(url));
        request.timeout = wait + POLL_TIMEOUT_MARGIN;
        return request;
    }

} // namespace guild_api

} // namespace binguschat::core::net
