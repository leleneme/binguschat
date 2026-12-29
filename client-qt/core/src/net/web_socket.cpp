// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/web_socket.hpp"

#include "net/curl.hpp"
#include "net/origin.hpp"

#include "binguschat/core/actor.hpp"
#include "binguschat/core/fatal.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <deque>
#include <format>
#include <string_view>
#include <thread>

namespace binguschat::core::net {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::milliseconds CONNECT_TIMEOUT = 10s;

    // How soon a report the sink refused is offered again.
    constexpr std::chrono::milliseconds RETRY_REPORT = 20ms;

    // A refused upgrade's body is an error envelope; anything larger is not one.
    constexpr std::size_t MAX_REFUSAL_BYTES = 64 * 1024;

    // How long closing may take to get the queued messages out.
    constexpr std::chrono::milliseconds FLUSH_TIMEOUT = 500ms;

    // How soon a send that could not finish is continued.
    constexpr std::chrono::milliseconds RETRY_SEND = 10ms;

    struct Outgoing {
        std::string data;
    };

    // The socket's behavior. The easy handle is created on the socket's own thread (on_start),
    // after the behavior has been moved into the actor, so the pointers curl keeps stay valid.
    class Connection {
    public:
        Connection(WebSocketConfig config, SocketSink sink)
            : config_ { std::move(config) }
            , sink_ { std::move(sink) }
        {
            curl::ensure_initialized();
            multi_.reset(curl_multi_init());

            if (!multi_) {
                fatal("could not create the libcurl multi handle");
            }
        }

        void on_start(Address<Outgoing>)
        {
            last_received_ = Clock::now();
            easy_.reset(curl_easy_init());

            if (!easy_) {
                fatal("could not create a libcurl easy handle");
            }

            if (auto configured = configure(); !configured) {
                closed(SocketClosed { .code = std::nullopt, .reason = { }, .refused = std::nullopt, .error = configured.error() });
                return;
            }

            if (CURLMcode code = curl_multi_add_handle(multi_.get(), easy_.get()); code != CURLM_OK) {
                fatal(std::format("curl_multi_add_handle failed: {}", curl_multi_strerror(code)));
            }

            running_ = true;
        }

        void handle(Outgoing&& message)
        {
            outbox_.push_back(std::move(message.data));
        }

        void on_unhandled(Outgoing&& message)
        {
            handle(std::move(message));
        }

        void wait_until(Deadline deadline)
        {
            if (running_) {
                deadline = std::min({ deadline, last_received_ + config_.dead_after, next_ping_ });

                if (upgraded_ && !outbox_.empty()) {
                    deadline = std::min(deadline, Clock::now() + RETRY_SEND);
                }
            }

            if (held_.empty()) {
                poll(deadline);
            } else {
                std::this_thread::sleep_for(RETRY_REPORT);
            }

            // Nothing more is read while the coordinator is behind, so the backlog stays in the socket.
            if (running_ && held_.empty()) {
                perform();
            }

            if (running_ && close_received_) {
                finish(outcome(CURLE_OK));
            }

            if (running_ && Clock::now() - last_received_ >= config_.dead_after) {
                finish(SocketClosed { .code = std::nullopt,
                    .reason = { },
                    .refused = std::nullopt,
                    .error = HttpError { HttpErrorKind::TIMEOUT, "nothing arrived on the socket" } });
            }

            if (running_ && upgraded_ && !close_received_) {
                if (CURLcode code = flush(); code != CURLE_OK && code != CURLE_AGAIN) {
                    finish(SocketClosed { .code = std::nullopt,
                        .reason = { },
                        .refused = std::nullopt,
                        .error = HttpError { curl::error_kind(code, false), curl_easy_strerror(code) } });
                }
            }

            // A ping cannot go into the middle of a message.
            if (running_ && upgraded_ && sent_ == 0 && Clock::now() >= next_ping_) {
                ping();
            }

            offer_report();
        }

        void wake() noexcept
        {
            curl_multi_wakeup(multi_.get());
        }

        void on_stop()
        {
            // From here on nothing reaches the sink: the owner is being destroyed.
            stopping_ = true;
            held_.clear();

            if (running_ && upgraded_ && !close_received_) {
                drain();

                // Best effort: a normal closure, so the server knows this was deliberate.
                constexpr std::array<char, 2> NORMAL { 0x03, static_cast<char>(0xE8) };
                std::size_t sent = 0;
                static_cast<void>(curl_ws_send(easy_.get(), NORMAL.data(), NORMAL.size(), &sent, 0, CURLWS_CLOSE));

                int ignored = 0;
                static_cast<void>(curl_multi_perform(multi_.get(), &ignored));
            }

            if (running_) {
                curl_multi_remove_handle(multi_.get(), easy_.get());
                running_ = false;
            }
        }

    private:
        // CURLE_AGAIN when the rest has to wait for the connection.
        CURLcode flush()
        {
            while (!outbox_.empty()) {
                const std::string& message = outbox_.front();
                std::size_t sent = 0;
                CURLcode code = curl_ws_send(easy_.get(), message.data() + sent_, message.size() - sent_, &sent, 0, CURLWS_BINARY);
                sent_ += sent;

                if (code != CURLE_OK) {
                    return code;
                }

                if (sent_ >= message.size()) {
                    outbox_.pop_front();
                    sent_ = 0;
                }
            }

            return CURLE_OK;
        }

        void drain()
        {
            Deadline give_up = Clock::now() + FLUSH_TIMEOUT;

            while (flush() == CURLE_AGAIN && Clock::now() < give_up) {
                poll(Clock::now() + RETRY_SEND);
            }
        }

        void poll(Deadline deadline)
        {
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
            auto timeout = std::clamp<std::chrono::milliseconds::rep>(remaining.count(), 0, INT_MAX);

            if (CURLMcode code = curl_multi_poll(multi_.get(), nullptr, 0, static_cast<int>(timeout), nullptr); code != CURLM_OK) {
                fatal(std::format("curl_multi_poll failed: {}", curl_multi_strerror(code)));
            }
        }

        std::expected<void, HttpError> configure()
        {
            CURL* easy = easy_.get();
            CURLcode code = CURLE_OK;

            auto set = [&](CURLoption option, auto value) {
                if (code == CURLE_OK) {
                    code = curl_easy_setopt(easy, option, value);
                }
            };

            curl::Url url { curl_url() };

            if (!url || curl_url_set(url.get(), CURLUPART_URL, config_.url.c_str(), CURLU_NON_SUPPORT_SCHEME) != CURLUE_OK) {
                return std::unexpected { HttpError { HttpErrorKind::INVALID_REQUEST, "malformed WebSocket URL" } };
            }

            auto scheme = curl::url_part(url.get(), CURLUPART_SCHEME).value_or("");
            auto host = curl::url_part(url.get(), CURLUPART_HOST).value_or("");

            if (scheme == "ws" && !is_loopback(host)) {
                return std::unexpected { HttpError { HttpErrorKind::INSECURE_URL, std::format("plain ws:// to '{}' is not allowed", host) } };
            }

            if (scheme != "ws" && scheme != "wss") {
                return std::unexpected { HttpError { HttpErrorKind::INVALID_REQUEST, std::format("unsupported scheme '{}'", scheme) } };
            }

            curl::append(headers_, "Authorization: Bearer " + config_.token);

            set(CURLOPT_URL, config_.url.c_str());
            set(CURLOPT_PROTOCOLS_STR, "ws,wss");
            set(CURLOPT_FOLLOWLOCATION, 0L);
            set(CURLOPT_SSL_VERIFYPEER, 1L);
            set(CURLOPT_SSL_VERIFYHOST, 2L);
            set(CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
            set(CURLOPT_NOSIGNAL, 1L);
            set(CURLOPT_SHARE, curl::shared_cache());
            set(CURLOPT_TCP_KEEPALIVE, 1L);
            set(CURLOPT_USERAGENT, config_.user_agent.c_str());
            set(CURLOPT_CONNECTTIMEOUT_MS, curl::milliseconds(CONNECT_TIMEOUT));
            set(CURLOPT_HTTPHEADER, headers_.get());
            set(CURLOPT_ERRORBUFFER, error_.data());
            set(CURLOPT_WRITEFUNCTION, &Connection::write);
            set(CURLOPT_WRITEDATA, static_cast<void*>(this));

            if (code != CURLE_OK) {
                return std::unexpected { HttpError { HttpErrorKind::INVALID_REQUEST, curl_easy_strerror(code) } };
            }

            return { };
        }

        void perform()
        {
            int running = 0;

            if (CURLMcode code = curl_multi_perform(multi_.get(), &running); code != CURLM_OK) {
                fatal(std::format("curl_multi_perform failed: {}", curl_multi_strerror(code)));
            }

            int pending = 0;

            while (CURLMsg* message = curl_multi_info_read(multi_.get(), &pending)) {
                if (message->msg == CURLMSG_DONE && running_) {
                    finish(outcome(message->data.result));
                }
            }
        }

        SocketClosed outcome(CURLcode code)
        {
            if (close_code_) {
                return SocketClosed { .code = close_code_, .reason = std::move(close_reason_), .refused = std::nullopt, .error = std::nullopt };
            }

            if (failure_) {
                return SocketClosed { .code = std::nullopt, .reason = { }, .refused = std::nullopt, .error = std::move(failure_) };
            }

            long status = 0;
            curl_easy_getinfo(easy_.get(), CURLINFO_RESPONSE_CODE, &status);

            // Never upgraded: the guild answered the request with an ordinary response.
            if (!upgraded_ && status >= 200 && status != 101) {
                HttpResponse response { .status = static_cast<int>(status), .headers = curl::response_headers(easy_.get()), .body = std::move(refusal_) };
                return SocketClosed { .code = std::nullopt, .reason = { }, .refused = std::move(response), .error = std::nullopt };
            }

            std::string detail = error_[0] != '\0' ? error_.data() : curl_easy_strerror(code);

            if (code == CURLE_OK) {
                detail = "the server ended the connection";
            }

            return SocketClosed { .code = std::nullopt, .reason = { }, .refused = std::nullopt, .error = HttpError { curl::error_kind(code, false), std::move(detail) } };
        }

        void finish(SocketClosed closed_event)
        {
            curl_multi_remove_handle(multi_.get(), easy_.get());
            running_ = false;
            closed(std::move(closed_event));
        }

        void closed(SocketClosed closed_event)
        {
            held_.emplace_back(std::move(closed_event));
            offer_report();
        }

        void offer_report()
        {
            while (!held_.empty() && sink_(held_.front())) {
                held_.pop_front();
            }
        }

        void ping()
        {
            next_ping_ = Clock::now() + config_.ping_interval;

            // An unsent ping only means the connection is busy or failing; silence catches that.
            std::size_t sent = 0;
            static_cast<void>(curl_ws_send(easy_.get(), "", 0, &sent, 0, CURLWS_PING));
        }

        // Called by curl on the socket's thread; exceptions must not cross back into C.
        static std::size_t write(char* data, std::size_t size, std::size_t count, void* user) noexcept
        {
            try {
                return static_cast<Connection*>(user)->received(std::string_view { data, size * count });
            } catch (...) {
                return CURL_WRITEFUNC_ERROR;
            }
        }

        std::size_t received(std::string_view chunk)
        {
            if (stopping_) {
                return chunk.size();
            }

            const curl_ws_frame* meta = curl_ws_meta(easy_.get());

            // Not WebSocket data: the body of a response that refused the upgrade.
            if (meta == nullptr) {
                if (chunk.size() > MAX_REFUSAL_BYTES - refusal_.size()) {
                    return CURL_WRITEFUNC_ERROR;
                }

                refusal_.append(chunk);
                return chunk.size();
            }

            if (!upgraded_) {
                upgraded_ = true;
                next_ping_ = Clock::now() + config_.ping_interval;
            }

            last_received_ = Clock::now();

            if ((meta->flags & CURLWS_CLOSE) != 0) {
                close_payload_.append(chunk);

                if (meta->bytesleft > 0) {
                    return chunk.size();
                }

                if (close_payload_.size() >= 2) {
                    auto high = static_cast<unsigned char>(close_payload_[0]);
                    auto low = static_cast<unsigned char>(close_payload_[1]);
                    close_code_ = (high << 8) | low;
                    close_reason_ = close_payload_.substr(2);
                }

                // Answer with the same code, as the protocol asks, so the guild can let go at once;
                // the connection is finished after this round of curl's work.
                std::size_t sent = 0;
                std::string reply = close_payload_.substr(0, std::min<std::size_t>(close_payload_.size(), 2));
                static_cast<void>(curl_ws_send(easy_.get(), reply.data(), reply.size(), &sent, 0, CURLWS_CLOSE));
                close_received_ = true;

                return chunk.size();
            }

            if ((meta->flags & (CURLWS_TEXT | CURLWS_BINARY)) == 0) {
                return chunk.size();
            }

            if (chunk.size() > config_.max_message_bytes - message_.size()) {
                failure_ = HttpError { HttpErrorKind::TOO_LARGE, "a message was too large" };
                return CURL_WRITEFUNC_ERROR;
            }

            message_.append(chunk);

            // More of this frame, or more frames of this message, are coming.
            if (meta->bytesleft > 0 || (meta->flags & CURLWS_CONT) != 0) {
                return chunk.size();
            }

            held_.emplace_back(SocketFrame { std::move(message_), (meta->flags & CURLWS_BINARY) != 0 });
            message_.clear();
            offer_report();

            return chunk.size();
        }

        WebSocketConfig config_;
        SocketSink sink_;
        curl::Multi multi_;
        curl::Easy easy_;
        curl::List headers_;
        std::array<char, CURL_ERROR_SIZE> error_ { };

        bool running_ = false;
        bool upgraded_ = false;
        bool stopping_ = false;
        bool close_received_ = false;
        Deadline last_received_ { };
        Deadline next_ping_ { Deadline::max() };

        std::string message_;
        std::string refusal_;
        std::string close_payload_;
        std::optional<int> close_code_;
        std::string close_reason_;
        std::optional<HttpError> failure_;
        std::deque<SocketEvent> held_;
        std::deque<std::string> outbox_;

        // How much of the first queued message has been sent.
        std::size_t sent_ = 0;
    };

} // namespace

struct WebSocket::Impl {
    Actor<Outgoing, Connection> actor;

    Impl(std::string name, WebSocketConfig config, SocketSink sink)
        : actor { std::move(name), 64, Connection { std::move(config), std::move(sink) } }
    {
    }
};

WebSocket::WebSocket(std::string name, WebSocketConfig config, SocketSink sink)
    : impl_ { std::make_unique<Impl>(std::move(name), std::move(config), std::move(sink)) }
{
}

WebSocket::~WebSocket() = default;

void WebSocket::send(std::string message)
{
    // Only fails once the socket is being destroyed.
    static_cast<void>(impl_->actor.address().reply(Outgoing { std::move(message) }));
}

std::optional<std::string> event_socket_url(const std::string& origin, const std::optional<std::string>& after)
{
    std::string url;

    if (origin.starts_with("https://")) {
        url = "wss://" + origin.substr(8);
    } else if (origin.starts_with("http://")) {
        url = "ws://" + origin.substr(7);
    } else {
        return std::nullopt;
    }

    url += "/api/v1/events";

    // Cursors are decimal digits (checked by the coordinator), so they need no escaping.
    if (after) {
        url += "?after=" + *after;
    }

    return url;
}

} // namespace binguschat::core::net
