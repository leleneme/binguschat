// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "net/http_client.hpp"

#include "net/curl.hpp"

#include "binguschat/core/actor.hpp"
#include "binguschat/core/fatal.hpp"
#include "binguschat/core/overloaded.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <format>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::milliseconds MAX_CONNECT_TIMEOUT { 10'000 };

    struct StartRequest {
        HttpRequestId id;
        HttpRequest request;
        HttpCompletion done;
    };

    struct CancelRequest {
        HttpRequestId id;
    };

    using NetworkMessage = std::variant<StartRequest, CancelRequest>;

    // One exchange in flight. Heap-allocated so the addresses curl keeps (body, error buffer,
    // callback data) stay put.
    struct Transfer {
        HttpRequestId id;
        curl::Easy easy;
        curl::List headers;
        std::string body;
        HttpResponse response;
        std::size_t max_response_bytes = 0;
        bool too_large = false;
        std::array<char, CURL_ERROR_SIZE> error { };
        HttpCompletion done;
    };

    bool is_loopback(std::string_view host)
    {
        return host == "localhost" || host == "127.0.0.1" || host == "[::1]";
    }

    bool is_header_name(std::string_view name)
    {
        constexpr std::string_view EXTRA = "!#$%&'*+-.^_`|~";

        return !name.empty() && std::ranges::all_of(name, [&](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                || EXTRA.contains(c);
        });
    }

    bool is_header_value(std::string_view value)
    {
        return !value.contains('\r') && !value.contains('\n') && !value.contains('\0');
    }

    std::unexpected<HttpError> failure(HttpErrorKind kind, std::string detail)
    {
        return std::unexpected { HttpError { kind, std::move(detail) } };
    }

    std::expected<void, HttpError> check(const HttpRequest& request)
    {
        if (request.timeout <= 0ms) {
            return failure(HttpErrorKind::INVALID_REQUEST, "timeout must be positive");
        }

        if (request.max_response_bytes == 0) {
            return failure(HttpErrorKind::INVALID_REQUEST, "response limit must be positive");
        }

        curl::Url url { curl_url() };

        if (!url) {
            fatal("out of memory parsing a URL");
        }

        if (curl_url_set(url.get(), CURLUPART_URL, request.url.c_str(), 0) != CURLUE_OK) {
            return failure(HttpErrorKind::INVALID_REQUEST, std::format("malformed URL '{}'", request.url));
        }

        if (curl::url_part(url.get(), CURLUPART_USER)) {
            return failure(HttpErrorKind::INVALID_REQUEST, "credentials in URLs are not allowed");
        }

        auto scheme = curl::url_part(url.get(), CURLUPART_SCHEME).value_or("");
        auto host = curl::url_part(url.get(), CURLUPART_HOST).value_or("");

        if (scheme == "http" && !is_loopback(host)) {
            return failure(HttpErrorKind::INSECURE_URL, std::format("plain HTTP to '{}' is not allowed", host));
        }

        if (scheme != "https" && scheme != "http") {
            return failure(HttpErrorKind::INVALID_REQUEST, std::format("unsupported scheme '{}'", scheme));
        }

        for (const auto& header : request.headers) {
            if (!is_header_name(header.name) || !is_header_value(header.value)) {
                return failure(HttpErrorKind::INVALID_REQUEST, std::format("invalid header '{}'", header.name));
            }
        }

        return { };
    }

    // curl takes long milliseconds; the duration's own count type differs between platforms.
    long curl_milliseconds(std::chrono::milliseconds value)
    {
        return std::chrono::duration_cast<std::chrono::duration<long, std::milli>>(value).count();
    }

    std::string_view method_name(HttpMethod method)
    {
        switch (method) {
        case HttpMethod::GET:
            return "GET";
        case HttpMethod::HEAD:
            return "HEAD";
        case HttpMethod::POST:
            return "POST";
        case HttpMethod::PUT:
            return "PUT";
        case HttpMethod::PATCH:
            return "PATCH";
        case HttpMethod::DELETE_:
            return "DELETE";
        }

        return "GET";
    }

    HttpErrorKind kind_for(CURLcode code, bool too_large)
    {
        switch (code) {
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_RESOLVE_PROXY:
            return HttpErrorKind::RESOLVE;
        case CURLE_COULDNT_CONNECT:
            return HttpErrorKind::CONNECT;
        case CURLE_OPERATION_TIMEDOUT:
            return HttpErrorKind::TIMEOUT;
        case CURLE_SSL_CONNECT_ERROR:
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CERTPROBLEM:
        case CURLE_SSL_CIPHER:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_ISSUER_ERROR:
        case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
        case CURLE_SSL_INVALIDCERTSTATUS:
        case CURLE_SSL_CRL_BADFILE:
            return HttpErrorKind::TLS;
        case CURLE_FILESIZE_EXCEEDED:
            return HttpErrorKind::TOO_LARGE;
        case CURLE_WRITE_ERROR:
            return too_large ? HttpErrorKind::TOO_LARGE : HttpErrorKind::NETWORK;
        case CURLE_URL_MALFORMAT:
        case CURLE_UNSUPPORTED_PROTOCOL:
            return HttpErrorKind::INVALID_REQUEST;
        default:
            return HttpErrorKind::NETWORK;
        }
    }

    // Called by curl on the network thread; exceptions must not cross back into C.
    std::size_t write_body(char* data, std::size_t size, std::size_t count, void* user) noexcept
    {
        auto& transfer = *static_cast<Transfer*>(user);
        std::size_t bytes = size * count;

        if (bytes > transfer.max_response_bytes - transfer.response.body.size()) {
            transfer.too_large = true;
            return CURL_WRITEFUNC_ERROR;
        }

        try {
            transfer.response.body.append(data, bytes);
        } catch (...) {
            return CURL_WRITEFUNC_ERROR;
        }

        return bytes;
    }

    std::vector<HttpHeader> response_headers(CURL* easy)
    {
        std::vector<HttpHeader> headers;
        curl_header* previous = nullptr;

        // Request -1: only the final response's headers, not those of interim (1xx) responses.
        while (curl_header* header = curl_easy_nextheader(easy, CURLH_HEADER, -1, previous)) {
            headers.push_back({ header->name, header->value });
            previous = header;
        }

        return headers;
    }

    // The network actor's behavior: owns the curl multi handle and every transfer.
    class Network {
    public:
        explicit Network(std::string user_agent)
            : user_agent_ { std::move(user_agent) }
        {
            curl::ensure_initialized();
            multi_.reset(curl_multi_init());

            if (!multi_) {
                fatal("could not create the libcurl multi handle");
            }
        }

        void handle(NetworkMessage&& message)
        {
            std::visit(Overloaded {
                           [this](StartRequest& start) { begin(std::move(start)); },
                           [this](CancelRequest& cancel) { finish(cancel.id, failure(HttpErrorKind::CANCELLED, "cancelled by the caller")); },
                       },
                message);
        }

        void wait_until(Deadline deadline)
        {
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
            auto timeout = std::clamp<std::chrono::milliseconds::rep>(remaining.count(), 0, INT_MAX);

            // Also returns early when curl has its own timers due, or wake() was called.
            if (CURLMcode code = curl_multi_poll(multi_.get(), nullptr, 0, static_cast<int>(timeout), nullptr);
                code != CURLM_OK) {
                fatal(std::format("curl_multi_poll failed: {}", curl_multi_strerror(code)));
            }

            int running = 0;

            if (CURLMcode code = curl_multi_perform(multi_.get(), &running); code != CURLM_OK) {
                fatal(std::format("curl_multi_perform failed: {}", curl_multi_strerror(code)));
            }

            collect_finished();
        }

        void wake() noexcept
        {
            curl_multi_wakeup(multi_.get());
        }

        void on_unhandled(NetworkMessage&& message)
        {
            if (auto* start = std::get_if<StartRequest>(&message)) {
                start->done(failure(HttpErrorKind::SHUTDOWN, "the HTTP client stopped"));
            }
        }

        void on_stop()
        {
            while (!transfers_.empty()) {
                finish(HttpRequestId { transfers_.begin()->first }, failure(HttpErrorKind::SHUTDOWN, "the HTTP client stopped"));
            }
        }

    private:
        void begin(StartRequest&& start)
        {
            if (auto valid = check(start.request); !valid) {
                start.done(std::unexpected { std::move(valid.error()) });
                return;
            }

            auto transfer = std::make_unique<Transfer>();
            transfer->id = start.id;
            transfer->easy.reset(curl_easy_init());
            transfer->body = std::move(start.request.body);
            transfer->max_response_bytes = start.request.max_response_bytes;
            transfer->done = std::move(start.done);

            if (!transfer->easy) {
                fatal("could not create a libcurl easy handle");
            }

            if (auto configured = configure(*transfer, start.request); !configured) {
                transfer->done(std::unexpected { std::move(configured.error()) });
                return;
            }

            if (CURLMcode code = curl_multi_add_handle(multi_.get(), transfer->easy.get()); code != CURLM_OK) {
                fatal(std::format("curl_multi_add_handle failed: {}", curl_multi_strerror(code)));
            }

            transfers_.emplace(start.id.value, std::move(transfer));
        }

        std::expected<void, HttpError> configure(Transfer& transfer, const HttpRequest& request)
        {
            CURL* easy = transfer.easy.get();
            CURLcode code = CURLE_OK;

            auto set = [&](CURLoption option, auto value) {
                if (code == CURLE_OK) {
                    code = curl_easy_setopt(easy, option, value);
                }
            };

            auto connect_timeout = std::min(request.timeout, MAX_CONNECT_TIMEOUT);
            auto body_size = static_cast<curl_off_t>(transfer.body.size());

            set(CURLOPT_URL, request.url.c_str());
            set(CURLOPT_PROTOCOLS_STR, "http,https");
            set(CURLOPT_FOLLOWLOCATION, 0L);
            set(CURLOPT_SSL_VERIFYPEER, 1L);
            set(CURLOPT_SSL_VERIFYHOST, 2L);
            set(CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
            set(CURLOPT_NOSIGNAL, 1L);
            set(CURLOPT_TCP_KEEPALIVE, 1L);
            set(CURLOPT_USERAGENT, user_agent_.c_str());
            set(CURLOPT_TIMEOUT_MS, curl_milliseconds(request.timeout));
            set(CURLOPT_CONNECTTIMEOUT_MS, curl_milliseconds(connect_timeout));
            set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(request.max_response_bytes));
            set(CURLOPT_ERRORBUFFER, transfer.error.data());
            set(CURLOPT_WRITEFUNCTION, &write_body);
            set(CURLOPT_WRITEDATA, static_cast<void*>(&transfer));
            set(CURLOPT_PRIVATE, static_cast<void*>(&transfer));

            switch (request.method) {
            case HttpMethod::GET:
                set(CURLOPT_HTTPGET, 1L);
                break;
            case HttpMethod::HEAD:
                set(CURLOPT_NOBODY, 1L);
                break;
            case HttpMethod::POST:
                set(CURLOPT_POSTFIELDS, transfer.body.c_str());
                set(CURLOPT_POSTFIELDSIZE_LARGE, body_size);
                break;
            case HttpMethod::PUT:
            case HttpMethod::PATCH:
            case HttpMethod::DELETE_:
                set(CURLOPT_CUSTOMREQUEST, method_name(request.method).data());

                if (request.method != HttpMethod::DELETE_ || !transfer.body.empty()) {
                    set(CURLOPT_POSTFIELDS, transfer.body.c_str());
                    set(CURLOPT_POSTFIELDSIZE_LARGE, body_size);
                }

                break;
            }

            // An empty Expect stops curl from waiting on "100 Continue" before sending large bodies.
            curl::append(transfer.headers, "Expect:");

            for (const auto& header : request.headers) {
                curl::append(transfer.headers, std::format("{}: {}", header.name, header.value));
            }

            set(CURLOPT_HTTPHEADER, transfer.headers.get());

            if (code != CURLE_OK) {
                return failure(HttpErrorKind::INVALID_REQUEST, curl_easy_strerror(code));
            }

            return { };
        }

        void collect_finished()
        {
            int pending = 0;

            while (CURLMsg* message = curl_multi_info_read(multi_.get(), &pending)) {
                if (message->msg != CURLMSG_DONE) {
                    continue;
                }

                void* data = nullptr;
                curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &data);
                auto& transfer = *static_cast<Transfer*>(data);

                finish(transfer.id, outcome(transfer, message->data.result));
            }
        }

        static HttpResult outcome(Transfer& transfer, CURLcode code)
        {
            if (code != CURLE_OK) {
                std::string detail = transfer.error[0] != '\0' ? transfer.error.data() : curl_easy_strerror(code);
                return failure(kind_for(code, transfer.too_large), std::move(detail));
            }

            long status = 0;
            curl_easy_getinfo(transfer.easy.get(), CURLINFO_RESPONSE_CODE, &status);

            transfer.response.status = static_cast<int>(status);
            transfer.response.headers = response_headers(transfer.easy.get());
            return std::move(transfer.response);
        }

        // Removes the transfer before running its completion, so the completion may start new
        // requests. Unknown ids are ignored: the request already finished.
        void finish(HttpRequestId id, HttpResult result)
        {
            auto found = transfers_.find(id.value);

            if (found == transfers_.end()) {
                return;
            }

            auto transfer = std::move(found->second);
            transfers_.erase(found);
            curl_multi_remove_handle(multi_.get(), transfer->easy.get());

            auto done = std::move(transfer->done);
            transfer.reset();
            done(std::move(result));
        }

        curl::Multi multi_;
        std::string user_agent_;
        std::unordered_map<std::uint64_t, std::unique_ptr<Transfer>> transfers_;
    };

} // namespace

struct HttpClient::Impl {
    std::atomic<std::uint64_t> next_id { 1 };
    Actor<NetworkMessage, Network> actor;

    explicit Impl(HttpClientConfig config)
        : actor { "http", config.inbox_capacity, Network { std::move(config.user_agent) } }
    {
    }
};

HttpClient::HttpClient(HttpClientConfig config)
    : impl_ { std::make_unique<Impl>(std::move(config)) }
{
}

HttpClient::~HttpClient() = default;

std::expected<HttpRequestId, QueueError> HttpClient::start(HttpRequest request, HttpCompletion done)
{
    HttpRequestId id { impl_->next_id.fetch_add(1, std::memory_order_relaxed) };
    NetworkMessage message { StartRequest { id, std::move(request), std::move(done) } };

    if (auto sent = impl_->actor.address().send(std::move(message)); !sent) {
        return std::unexpected { sent.error() };
    }

    return id;
}

void HttpClient::cancel(HttpRequestId id)
{
    // Best effort: if the inbox is full or closed the cancel is dropped, and the request finishes
    // (or gets SHUTDOWN) as it would have anyway.
    static_cast<void>(impl_->actor.address().send(NetworkMessage { CancelRequest { id } }));
}

} // namespace binguschat::core::net
