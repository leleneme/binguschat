// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat/core/core.hpp"
#include "binguschat/core/actor.hpp"
#include "cache.hpp"
#include "coordinator.hpp"
#include "debug_log.hpp"
#include "net/http_client.hpp"
#include "outbox.hpp"
#include "path_text.hpp"
#include "storage/storage.hpp"
#include "storage/store.hpp"
#include "video_hub.hpp"
#include "voice/media_engine.hpp"

#include "binguschat/core/fatal.hpp"
#include "binguschat/core/log.hpp"

#include <concepts>
#include <format>

#include <glaze/glaze.hpp>
#include <optional>
#include <string>
#include <string_view>

#include <atomic>
#include <utility>

namespace binguschat::core {

namespace {

    Restored restored_event(const storage::StoredState& state)
    {
        Restored restored;
        restored.settings = state.settings;
        restored.member_volumes = state.member_volumes;

        if (state.id_session) {
            restored.account = state.id_session->account;
        }

        for (const auto& record : state.guilds) {
            restored.guilds.push_back(record.guild);

            if (record.state) {
                restored.states.push_back(record.state);
            }
        }

        restored.pending = state.pending;
        restored.drafts = state.drafts;
        return restored;
    }

    struct Opened {
        storage::Store store;
        storage::StoredState state;
        Restored restored;
        std::optional<std::string> failure;
    };

    Opened make_opened(storage::Store store, storage::StoredState state, std::optional<std::string> failure)
    {
        Restored restored = restored_event(state);
        return Opened { std::move(store), std::move(state), std::move(restored), std::move(failure) };
    }

    // Opening happens before any thread starts, so the first command already sees restored state.
    // A database that cannot be opened is replaced by an empty in-memory one, and reported.
    Opened open_store(const Config& config)
    {
        auto fallback = [](std::string failure) {
            auto memory = storage::Store::open_in_memory();

            if (!memory) {
                fatal(std::format("cannot open even an in-memory database: {}", memory.error().message));
            }

            return make_opened(std::move(*memory), { }, std::move(failure));
        };

        if (!config.database_path) {
            return fallback("");
        }

        auto store = storage::Store::open(*config.database_path);

        if (!store) {
            return fallback(std::format("cannot open {}: {}", path_text(*config.database_path), store.error().message));
        }

        auto state = store->load();

        if (!state) {
            return fallback(std::format("cannot read {}: {}", path_text(*config.database_path), state.error().message));
        }

        // The avatar an earlier run downloaded shows at once. Reading the disk is fine here: the
        // core's threads have not started.
        if (state->id_session && config.cache_directory) {
            Account& account = state->id_session->account;
            auto path = detail::avatar_path(*config.cache_directory, account);
            std::error_code error;

            if (path && std::filesystem::is_regular_file(*path, error)) {
                account.avatar_file = path;
                detail::touch_cached_file(*path);
            }
        }

        return make_opened(std::move(*store), std::move(*state), std::nullopt);
    }

    // A command or event as a debug entry: its type, the request it carries, and its JSON.
    template <typename Variant>
    DebugEntry debug_entry(const Variant& message, DebugDirection direction, const detail::DebugLog& log)
    {
        return std::visit(
            [&]<typename T>(const T& value) {
                std::string name = detail::short_type_name(glz::name_v<T>);
                auto json = glz::write_json(value);

                DebugEntry entry {
                    .id = 0,
                    .at = { },
                    .channel = DebugChannel::CORE,
                    .direction = direction,
                    .kind = direction == DebugDirection::SENT ? "Command" : "Event",
                    .summary = name,
                    .answers = std::nullopt,
                    .metadata = { { "Type", name } },
                    .raw = json ? detail::debug_json(*json) : std::string { "<could not write JSON>" },
                };

                if constexpr (requires { value.request.value; }) {
                    entry.metadata.push_back({ "Request", std::to_string(value.request.value) });
                    entry.summary = std::format("{} #{}", name, value.request.value);

                    if (direction == DebugDirection::RECEIVED) {
                        entry.answers = log.command_entry(value.request.value);
                    }
                }

                if constexpr (requires { value.origin; }) {
                    entry.metadata.push_back({ "Origin", value.origin });
                    entry.summary += std::format(" — {}", value.origin);
                }

                return entry;
            },
            message);
    }

    std::string_view to_string(VoiceConnection state)
    {
        switch (state) {
        case VoiceConnection::CONNECTING:
            return "connecting";
        case VoiceConnection::CONNECTED:
            return "connected";
        case VoiceConnection::RECONNECTING:
            return "reconnecting";
        case VoiceConnection::DISCONNECTED:
            return "disconnected";
        }

        return "unknown";
    }

    // Failures, and the state of the call.
    void log_event(const Event& event)
    {
        std::visit(
            []<typename T>(const T& value) {
                if constexpr (std::same_as<T, VoiceConnectionChanged>) {
                    log_info(std::format("voice: {}{}{}", to_string(value.state), value.reason.empty() ? "" : ": ", value.reason));
                } else if constexpr (std::same_as<T, VoiceFailed>) {
                    log_error(std::format("voice: {}: {}", value.code, value.message));
                } else if constexpr (std::same_as<T, StorageFailed>) {
                    log_error(std::format("storage: {}", value.message));
                } else if constexpr (std::same_as<T, GuildSessionLost>) {
                    log_error(std::format("{}: session lost: {}: {}", value.origin, value.reason.code, value.reason.message));
                } else if constexpr (requires { value.failure.problem; }) {
                    log_error(std::format("{}: {}", detail::short_type_name(glz::name_v<T>), value.failure.message));
                } else if constexpr (requires { value.failure.message; }) {
                    log_error(std::format("{}: {}: {}", detail::short_type_name(glz::name_v<T>), value.failure.code, value.failure.message));
                }
            },
            event);
    }

    // Sees events as the core produces them, so the debug log has them in order with the commands
    // and traffic that caused them.
    std::function<void(const Event&)> event_observer(const std::shared_ptr<detail::DebugLog>& debug)
    {
        return [debug](const Event& event) {
            log_event(event);

            // Twenty a second while the microphone is checked: they would push everything else out of the log.
            if (debug && debug->recording() && !std::holds_alternative<MicrophoneLevel>(event)) {
                debug->add(debug_entry(event, DebugDirection::RECEIVED, *debug));
            }
        };
    }

} // namespace

struct Core::Impl {
    Impl(const Config& config, std::function<void()> wake)
        : Impl { config, std::move(wake), open_store(config) }
    {
    }

    Impl(const Config& config, std::function<void()> wake, Opened opened)
        : cache_directory { config.cache_directory }
        , debug { config.debug_capture ? std::make_shared<detail::DebugLog>() : nullptr }
        , outbox { std::make_shared<detail::Outbox>(config.outbox_capacity, std::move(wake), event_observer(debug)) }
        , video { std::make_shared<detail::VideoHub>() }
        , http { net::HttpClientConfig { .debug = debug } }
        , storage { "storage", config.inbox_capacity, storage::Storage { std::move(opened.store), outbox, config.cache_directory, debug } }
        , coordinator { "coordinator", config.inbox_capacity,
            detail::Coordinator { outbox, http, net::OriginPolicy { .allow_loopback_http = config.allow_loopback_http },
                storage.address(), std::move(opened.state), config.wall_clock, video, config.cache_directory, debug, config.preload_audio, config.klipy } }
    {
        // No command can arrive before the constructor returns, so Restored is always first.
        outbox->push(std::move(opened.restored));

        if (opened.failure && !opened.failure->empty()) {
            outbox->push(StorageFailed { *opened.failure });
        }
    }

    // For cached_avatar, on the UI thread.
    std::optional<std::filesystem::path> cache_directory;

    // Null unless Config::debug_capture; shared with the outbox, the network thread and the coordinator.
    std::shared_ptr<detail::DebugLog> debug;

    std::shared_ptr<detail::Outbox> outbox;
    std::atomic<std::uint64_t> next_request { 1 };

    // Before the coordinator: the engine it holds hands frames to it until the engine stops.
    std::shared_ptr<detail::VideoHub> video;

    // Before the coordinator, so it outlives the coordinator that starts requests on it.
    net::HttpClient http;

    // Before the coordinator: it stops after it, applying every write still queued.
    Actor<storage::StorageMessage, storage::Storage> storage;

    // Declared last, so it stops (and joins) first, before everything it uses is released.
    Actor<detail::CoordinatorMessage, detail::Coordinator> coordinator;
};

Core::Core(Config config, std::function<void()> wake)
    : impl_ { std::make_unique<Impl>(config, std::move(wake)) }
{
}

Core::~Core() = default;

std::expected<void, QueueError> Core::submit(Command command)
{
    if (!impl_->debug || !impl_->debug->recording()) {
        return impl_->coordinator.address().send(detail::CoordinatorMessage { std::move(command) });
    }

    // Recorded before the coordinator can answer it, so its events find it.
    DebugEntry entry = debug_entry(command, DebugDirection::SENT, *impl_->debug);
    std::uint64_t request = std::visit([](const auto& value) { return value.request.value; }, command);
    std::uint64_t id = impl_->debug->add(std::move(entry));

    // Zero when recording stopped meanwhile: nothing to point at.
    if (id != 0) {
        impl_->debug->command_sent(request, id);
    }

    auto sent = impl_->coordinator.address().send(detail::CoordinatorMessage { std::move(command) });

    if (!sent) {
        impl_->debug->add(DebugEntry { .id = 0,
            .at = { },
            .channel = DebugChannel::CORE,
            .direction = DebugDirection::RECEIVED,
            .kind = "Refused",
            .summary = std::format("refused: {}", sent.error() == QueueError::FULL ? "the core is busy" : "the core is stopping"),
            .answers = id,
            .metadata = { },
            .raw = { } });
    }

    return sent;
}

std::vector<Event> Core::drain()
{
    return impl_->outbox->drain();
}

void Core::set_debug_recording(bool recording)
{
    if (impl_->debug) {
        impl_->debug->set_recording(recording);
    }
}

std::vector<DebugEntry> Core::debug_entries(std::uint64_t after) const
{
    return impl_->debug ? impl_->debug->after(after) : std::vector<DebugEntry> { };
}

std::optional<std::filesystem::path> Core::cached_avatar(const std::string& issuer, const std::string& url) const
{
    if (!impl_->cache_directory) {
        return std::nullopt;
    }

    auto path = detail::avatar_path(*impl_->cache_directory, issuer, url);
    std::error_code error;

    if (!path || !std::filesystem::is_regular_file(*path, error)) {
        return std::nullopt;
    }

    detail::touch_cached_file(*path);
    return path;
}

std::optional<std::filesystem::path> Core::cached_guild_icon(const std::string& origin, const std::string& hash) const
{
    if (!impl_->cache_directory) {
        return std::nullopt;
    }

    auto path = detail::guild_icon_path(*impl_->cache_directory, origin, hash);
    std::error_code error;

    if (!path || !std::filesystem::is_regular_file(*path, error)) {
        return std::nullopt;
    }

    detail::touch_cached_file(*path);
    return path;
}

std::optional<std::filesystem::path> Core::cached_guild_emoji(const std::string& origin, const std::string& hash) const
{
    if (!impl_->cache_directory) {
        return std::nullopt;
    }

    auto path = detail::guild_emoji_path(*impl_->cache_directory, origin, hash);
    std::error_code error;

    if (!path || !std::filesystem::is_regular_file(*path, error)) {
        return std::nullopt;
    }

    detail::touch_cached_file(*path);
    return path;
}

bool Core::hardware_encoding_supported() noexcept
{
    return detail::media::MediaEngine::hardware_encoding_supported();
}

std::shared_ptr<VideoInput> Core::camera_input() const
{
    return impl_->video->camera_input();
}

std::shared_ptr<VideoInput> Core::screen_input() const
{
    return impl_->video->screen_input();
}

std::shared_ptr<VideoFeed> Core::video_feed(const std::string& member_id, VideoSource source) const
{
    return impl_->video->feed(member_id, source);
}

namespace {

    std::shared_ptr<MediaStream> open_media(const Address<detail::CoordinatorMessage>& coordinator, std::string origin, std::string target)
    {
        auto stream = std::make_shared<detail::RangeStream>();

        if (!coordinator.send(detail::CoordinatorMessage { detail::OpenMedia { stream, std::move(origin), std::move(target) } })) {
            stream->fail("the app is too busy");
        }

        return stream;
    }

} // namespace

std::shared_ptr<MediaStream> Core::open_attachment(const std::string& origin, const std::string& attachment_id) const
{
    return open_media(impl_->coordinator.address(), origin, attachment_id);
}

std::shared_ptr<MediaStream> Core::open_linked_video(const std::string& url) const
{
    return open_media(impl_->coordinator.address(), { }, url);
}

RequestId Core::next_request_id() noexcept
{
    return RequestId { impl_->next_request.fetch_add(1, std::memory_order_relaxed) };
}

} // namespace binguschat::core