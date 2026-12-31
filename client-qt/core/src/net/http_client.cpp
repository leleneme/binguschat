// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/http_client.hpp"

#include "net/curl.hpp"
#include "net/origin.hpp"

#include "debug_log.hpp"
#include "path_text.hpp"
#include "private_files.hpp"

#include "binguschat/core/actor.hpp"
#include "binguschat/core/fatal.hpp"
#include "binguschat/core/overloaded.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <atomic>
#include <chrono>
#include <cctype>
#include <climits>
#include <cstdint>
#include <format>
#include <ranges>
#include <vector>
#include <limits>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::milliseconds MAX_CONNECT_TIMEOUT { 10'000 };
    constexpr std::chrono::milliseconds SHUTDOWN_DRAIN { 2000 };

    struct StartRequest {
        HttpRequestId id;
        HttpRequest request;
        HttpCompletion done;
    };

    struct CancelRequest {
        HttpRequestId id;
    };

    using NetworkMessage = std::variant<StartRequest, CancelRequest>;

    // Two downloads of the same file at once each write their own, and the last to finish wins.
    std::filesystem::path partial_path(const std::filesystem::path& path)
    {
        static std::atomic<std::uint64_t> next { 0 };

        std::filesystem::path partial = path;
        partial += std::format(".{}.part", next.fetch_add(1, std::memory_order_relaxed));
        return partial;
    }

    // A new owner-only file, replacing any of that name, in owner-only folders. Null on failure.
    File create_private_file(const std::filesystem::path& path)
    {
        if (!create_private_directories(path.parent_path())) {
            return nullptr;
        }

        return open_private_file(path, true);
    }

    // One exchange in flight. Heap-allocated so the addresses curl keeps (body, error buffer,
    // callback data) stay put.
    struct Transfer {
        HttpRequestId id;
        curl::Easy easy;
        curl::List headers;
        std::string body;
        HttpResponse response;
        std::size_t max_response_bytes = 0;
        bool finish_on_shutdown = false;
        std::size_t received = 0;
        bool too_large = false;

        // The host was not public (see HttpRequest::public_only).
        bool refused = false;
        std::array<char, CURL_ERROR_SIZE> error { };
        HttpCompletion done;

        // Uploading a file, and downloading into one (see HttpRequest).
        File upload;
        std::optional<std::filesystem::path> response_file;
        std::filesystem::path partial;
        File download;
        bool download_failed = false;

        Transfer() = default;
        Transfer(const Transfer&) = delete;
        Transfer& operator=(const Transfer&) = delete;
        Transfer(Transfer&&) = delete;
        Transfer& operator=(Transfer&&) = delete;

        // A download that did not complete leaves nothing behind.
        ~Transfer()
        {
            if (download) {
                download.reset();
                std::error_code ignored;
                std::filesystem::remove(partial, ignored);
            }
        }
    };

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

    // Called by curl once connected, with the address it reached.
    int refuse_private(void* user, char* address, char*, int, int) noexcept
    {
        auto& transfer = *static_cast<Transfer*>(user);

        if (is_public_address(address)) {
            return CURL_PREREQFUNC_OK;
        }

        transfer.refused = true;
        return CURL_PREREQFUNC_ABORT;
    }

    // Called by curl on the network thread; exceptions must not cross back into C.
    std::size_t write_body(char* data, std::size_t size, std::size_t count, void* user) noexcept
    {
        auto& transfer = *static_cast<Transfer*>(user);
        std::size_t bytes = size * count;

        if (bytes > transfer.max_response_bytes - transfer.received) {
            transfer.too_large = true;
            return CURL_WRITEFUNC_ERROR;
        }

        transfer.received += bytes;

        try {
            // Only a successful answer goes to the file; an error envelope stays readable.
            if (transfer.response_file && !transfer.download && !transfer.download_failed) {
                long status = 0;
                curl_easy_getinfo(transfer.easy.get(), CURLINFO_RESPONSE_CODE, &status);

                if (status >= 200 && status < 300) {
                    transfer.partial = partial_path(*transfer.response_file);
                    transfer.download = create_private_file(transfer.partial);

                    if (!transfer.download) {
                        transfer.download_failed = true;
                        return CURL_WRITEFUNC_ERROR;
                    }
                }
            }

            if (transfer.download) {
                return std::fwrite(data, 1, bytes, transfer.download.get()) == bytes ? bytes : CURL_WRITEFUNC_ERROR;
            }

            transfer.response.body.append(data, bytes);
        } catch (...) {
            return CURL_WRITEFUNC_ERROR;
        }

        return bytes;
    }

    std::size_t read_body(char* buffer, std::size_t size, std::size_t count, void* user) noexcept
    {
        auto& transfer = *static_cast<Transfer*>(user);
        std::size_t read = std::fread(buffer, 1, size * count, transfer.upload.get());

        return read == 0 && std::ferror(transfer.upload.get()) != 0 ? CURL_READFUNC_ABORT : read;
    }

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
            auto* start = std::get_if<StartRequest>(&message);

            if (!start) {
                return;
            }

            if (start->request.finish_on_shutdown) {
                begin(std::move(*start));
            } else {
                start->done(failure(HttpErrorKind::SHUTDOWN, "the HTTP client stopped"));
            }
        }

        void on_stop()
        {
            std::vector<std::uint64_t> cancelled;

            for (const auto& [id, transfer] : transfers_) {
                if (!transfer->finish_on_shutdown) {
                    cancelled.push_back(id);
                }
            }

            for (std::uint64_t id : cancelled) {
                finish(HttpRequestId { id }, failure(HttpErrorKind::SHUTDOWN, "the HTTP client stopped"));
            }

            Deadline give_up = Clock::now() + SHUTDOWN_DRAIN;

            while (!transfers_.empty() && Clock::now() < give_up) {
                wait_until(give_up);
            }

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
            transfer->finish_on_shutdown = start.request.finish_on_shutdown;
            transfer->response_file = std::move(start.request.response_file);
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
            set(CURLOPT_SHARE, curl::shared_cache());
            set(CURLOPT_TCP_KEEPALIVE, 1L);
            set(CURLOPT_USERAGENT, user_agent_.c_str());
            set(CURLOPT_TIMEOUT_MS, curl::milliseconds(request.timeout));
            set(CURLOPT_CONNECTTIMEOUT_MS, curl::milliseconds(connect_timeout));
            set(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(request.max_response_bytes));
            set(CURLOPT_ERRORBUFFER, transfer.error.data());
            set(CURLOPT_WRITEFUNCTION, &write_body);
            set(CURLOPT_WRITEDATA, static_cast<void*>(&transfer));
            set(CURLOPT_PRIVATE, static_cast<void*>(&transfer));

            if (request.public_only) {
                set(CURLOPT_PREREQFUNCTION, &refuse_private);
                set(CURLOPT_PREREQDATA, static_cast<void*>(&transfer));
            }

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

            if (request.body_file && (request.method == HttpMethod::POST || request.method == HttpMethod::PUT)) {
                std::error_code error;
                auto size = std::filesystem::file_size(*request.body_file, error);

#if defined(_WIN32)
                transfer.upload.reset(_wfopen(request.body_file->c_str(), L"rb"));
#else
                transfer.upload.reset(std::fopen(request.body_file->c_str(), "rb"));
#endif

                if (error || !transfer.upload) {
                    return failure(HttpErrorKind::INVALID_REQUEST, std::format("cannot read {}", path_text(*request.body_file)));
                }

                // A body in memory would win over the file.
                set(CURLOPT_POSTFIELDS, nullptr);
                set(CURLOPT_POST, 1L);
                set(CURLOPT_READFUNCTION, &read_body);
                set(CURLOPT_READDATA, static_cast<void*>(&transfer));
                set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(size));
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
            if (transfer.refused) {
                return failure(HttpErrorKind::CONNECT, "the host is not on the public internet");
            }

            if (code != CURLE_OK) {
                std::string detail = transfer.error[0] != '\0' ? transfer.error.data() : curl_easy_strerror(code);
                return failure(curl::error_kind(code, transfer.too_large), std::move(detail));
            }

            long status = 0;
            curl_easy_getinfo(transfer.easy.get(), CURLINFO_RESPONSE_CODE, &status);

            transfer.response.status = static_cast<int>(status);
            transfer.response.headers = curl::response_headers(transfer.easy.get());

            // A successful download, possibly empty: it takes its name only now, complete.
            if (transfer.response_file && status >= 200 && status < 300) {
                if (!transfer.download) {
                    transfer.partial = partial_path(*transfer.response_file);
                    transfer.download = create_private_file(transfer.partial);
                }

                bool written = transfer.download && std::fflush(transfer.download.get()) == 0;
                transfer.download.reset();
                std::error_code error;

                if (written) {
                    std::filesystem::rename(transfer.partial, *transfer.response_file, error);
                }

                if (!written || error) {
                    std::filesystem::remove(transfer.partial, error);
                    return failure(HttpErrorKind::NETWORK, std::format("cannot write {}", path_text(*transfer.response_file)));
                }
            }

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

namespace {

    bool is_secret_header(std::string_view name)
    {
        constexpr std::string_view AUTHORIZATION = "authorization";

        return std::ranges::equal(name, AUTHORIZATION, [](char a, char b) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(a))) == b;
        });
    }

    std::string headers_text(const std::vector<HttpHeader>& headers)
    {
        std::string text;

        for (const auto& header : headers) {
            text += std::format("{}: {}\n", header.name, is_secret_header(header.name) ? "<redacted>" : header.value);
        }

        return text;
    }

    std::string shown_url(const HttpRequest& request)
    {
        std::string url = request.url;

        if (auto at = request.secret.empty() ? std::string::npos : url.find(request.secret); at != std::string::npos) {
            url.replace(at, request.secret.size(), "<redacted>");
        }

        return url;
    }

    bool is_picture(std::string_view content_type)
    {
        return content_type.starts_with("image/");
    }

    std::string body_text(std::string_view body)
    {
        return body.empty() ? std::string { } : "\n" + detail::debug_json(body);
    }

    DebugEntry request_entry(const HttpRequest& request, std::string_view user_agent)
    {
        std::string_view method = method_name(request.method);
        std::string url = shown_url(request);
        std::string body_size = request.body_file ? std::format("file {}", path_text(*request.body_file)) : std::format("{} bytes", request.body.size());

        DebugEntry entry {
            .id = 0,
            .at = { },
            .channel = DebugChannel::NETWORK,
            .direction = DebugDirection::SENT,
            .kind = "HTTP",
            .summary = std::format("{} {}", method, url),
            .answers = std::nullopt,
            .metadata = {
                { "Method", std::string { method } },
                { "URL", url },
                { "Body", std::move(body_size) },
                { "Timeout", std::format("{}", request.timeout) },
            },
            .raw = std::format("{} {}\nUser-Agent: {}\n{}", method, url, user_agent, headers_text(request.headers)),
        };

        if (request.response_file) {
            entry.metadata.push_back({ "Saves to", path_text(*request.response_file) });
        }

        // Binary bodies (an avatar) are described, not copied.
        auto type = std::ranges::find_if(request.headers, [](const HttpHeader& header) { return header.name == "Content-Type"; });
        bool binary = type != request.headers.end() && is_picture(type->value);

        if (request.body_file) {
            entry.raw += std::format("\n<the contents of {}>", path_text(*request.body_file));
        } else if (binary) {
            entry.raw += std::format("\n<{} bytes of {}>", request.body.size(), type->value);
        } else {
            entry.raw += body_text(request.body);
        }

        return entry;
    }

    DebugEntry outcome_entry(const HttpResult& result, std::string_view summary, std::uint64_t request_entry, std::chrono::milliseconds took,
        const std::optional<std::filesystem::path>& saved_to)
    {
        DebugEntry entry {
            .id = 0,
            .at = { },
            .channel = DebugChannel::NETWORK,
            .direction = DebugDirection::RECEIVED,
            .kind = "HTTP",
            .summary = { },
            .answers = request_entry,
            .metadata = { },
            .raw = { },
        };

        if (!result) {
            entry.summary = std::format("{} — {}", to_string(result.error().kind), summary);
            entry.metadata = { { "Error", std::string { to_string(result.error().kind) } }, { "Detail", result.error().detail },
                { "Duration", std::format("{}", took) } };
            entry.raw = result.error().detail;
            return entry;
        }

        const HttpResponse& response = *result;
        bool to_file = saved_to && response.status >= 200 && response.status < 300;

        entry.summary = std::format("{} — {}", response.status, summary);
        entry.metadata = {
            { "Status", std::to_string(response.status) },
            { "Duration", std::format("{}", took) },
            { "Body", to_file ? std::format("saved to {}", path_text(*saved_to)) : std::format("{} bytes", response.body.size()) },
        };

        auto type = response.header("Content-Type");

        if (type) {
            entry.metadata.push_back({ "Content type", std::string { *type } });
        }

        entry.raw = std::format("{}\n{}", response.status, headers_text(response.headers));

        if (to_file) {
            entry.raw += std::format("\n<saved to {}>", path_text(*saved_to));
        } else if (type && is_picture(*type)) {
            entry.raw += std::format("\n<{} bytes of {}>", response.body.size(), *type);
        } else {
            entry.raw += body_text(response.body);
        }

        return entry;
    }

} // namespace

struct HttpClient::Impl {
    std::atomic<std::uint64_t> next_id { 1 };
    std::shared_ptr<detail::DebugLog> debug;
    std::string user_agent;
    Actor<NetworkMessage, Network> actor;

    explicit Impl(HttpClientConfig config)
        : debug { std::move(config.debug) }
        , user_agent { config.user_agent }
        , actor { "http", config.inbox_capacity, Network { std::move(config.user_agent) } }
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

    // Recorded before it is sent; the outcome is recorded before the caller sees it.
    if (impl_->debug && impl_->debug->recording()) {
        std::uint64_t entry = impl_->debug->add(request_entry(request, impl_->user_agent));
        std::string summary = std::format("{} {}", method_name(request.method), shown_url(request));

        done = [debug = impl_->debug, entry, summary = std::move(summary), saved_to = request.response_file,
                   started = std::chrono::steady_clock::now(), done = std::move(done)](HttpResult result) mutable {
            auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
            debug->add(outcome_entry(result, summary, entry, took, saved_to));
            done(std::move(result));
        };
    }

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
