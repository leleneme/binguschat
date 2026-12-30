// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/app_audio.hpp"
#include "voice/app_audio_mixer.hpp"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace binguschat::core::detail::media {

namespace {

    constexpr std::string_view PLAYBACK_CLASS = "Stream/Output/Audio";
    constexpr const char* CAPTURE_NAME = "binguschat-application-audio";

    // What tells an application apart; native PipeWire clients put it on the client rather than
    // the node.
    struct Props {
        std::string name;
        std::string pid;
        std::string binary;
        std::string icon;
        std::string node_name;
        std::string serial;
        std::string client_id;
        std::string sec_pid;
    };

    std::string lookup(const spa_dict* dict, const char* key)
    {
        const char* value = spa_dict_lookup(dict, key);
        return value != nullptr ? value : "";
    }

    Props read_props(const spa_dict* dict)
    {
        return {
            .name = lookup(dict, PW_KEY_APP_NAME),
            .pid = lookup(dict, PW_KEY_APP_PROCESS_ID),
            .binary = lookup(dict, PW_KEY_APP_PROCESS_BINARY),
            .icon = lookup(dict, PW_KEY_APP_ICON_NAME),
            .node_name = lookup(dict, PW_KEY_NODE_NAME),
            .serial = lookup(dict, PW_KEY_OBJECT_SERIAL),
            .client_id = lookup(dict, PW_KEY_CLIENT_ID),
            .sec_pid = lookup(dict, PW_KEY_SEC_PID),
        };
    }

    std::string lowercase(std::string text)
    {
        std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return text;
    }

} // namespace

struct AppAudio::Impl {
    // A node or client of the registry's; `props` come with its info.
    struct Object {
        Impl* owner = nullptr;
        std::uint32_t id = 0;
        pw_proxy* proxy = nullptr;
        spa_hook listener { };
        std::optional<Props> props;

        Object() = default;
        Object(const Object&) = delete;
        Object& operator=(const Object&) = delete;
        Object(Object&&) = delete;
        Object& operator=(Object&&) = delete;

        ~Object()
        {
            if (proxy != nullptr) {
                spa_hook_remove(&listener);
                pw_proxy_destroy(proxy);
            }
        }
    };

    struct Capture {
        Impl* owner = nullptr;
        std::uint32_t node = 0;
        std::string serial;
        pw_stream* stream = nullptr;
        spa_hook listener { };

        Capture() = default;
        Capture(const Capture&) = delete;
        Capture& operator=(const Capture&) = delete;
        Capture(Capture&&) = delete;
        Capture& operator=(Capture&&) = delete;

        ~Capture()
        {
            if (stream != nullptr) {
                pw_stream_destroy(stream);
            }
        }
    };

    struct Playback {
        std::string serial;
        ShareableApp app;
    };

    // Holds the loop's lock, under which everything below is used once the loop runs.
    class Lock {
    public:
        explicit Lock(pw_thread_loop* loop)
            : loop_ { loop }
        {
            pw_thread_loop_lock(loop_);
        }

        ~Lock() { pw_thread_loop_unlock(loop_); }

        Lock(const Lock&) = delete;
        Lock& operator=(const Lock&) = delete;
        Lock(Lock&&) = delete;
        Lock& operator=(Lock&&) = delete;

    private:
        pw_thread_loop* loop_;
    };

    Sinks sinks;
    AppAudioMixer mixer;

    pw_thread_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    pw_registry* registry = nullptr;
    spa_hook core_listener { };
    spa_hook registry_listener { };

    std::map<std::uint32_t, Object> nodes;
    std::map<std::uint32_t, Object> clients;
    std::map<std::uint32_t, Capture> captures;

    std::optional<ScreenAudio> selection;
    bool watching = false;
    std::optional<std::vector<ShareableApp>> sent;

    // The registry is complete after two round trips: one for the objects, one for their info.
    int sync = 0;
    int round_trips = 0;
    bool lost = false;

    std::string own_pid = std::to_string(::getpid());
    std::string own_binary;

    explicit Impl(Sinks callbacks)
        : sinks { std::move(callbacks) }
        , mixer { [this](std::span<const std::int16_t, APP_AUDIO_SAMPLES> frame) { sinks.frames(frame); } }
    {
        std::error_code error;
        own_binary = std::filesystem::read_symlink("/proc/self/exe", error).filename().string();
    }

    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;

    ~Impl()
    {
        if (loop != nullptr) {
            pw_thread_loop_stop(loop);
        }

        captures.clear();
        nodes.clear();
        clients.clear();

        if (registry != nullptr) {
            spa_hook_remove(&registry_listener);
            pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
        }

        if (core != nullptr) {
            spa_hook_remove(&core_listener);
            pw_core_disconnect(core);
        }

        if (context != nullptr) {
            pw_context_destroy(context);
        }

        if (loop != nullptr) {
            pw_thread_loop_destroy(loop);
        }
    }

    bool start()
    {
        static constexpr pw_core_events CORE_EVENTS = [] {
            pw_core_events events { };
            events.version = PW_VERSION_CORE_EVENTS;
            events.done = [](void* data, std::uint32_t id, int seq) { static_cast<Impl*>(data)->done(id, seq); };
            events.error = [](void* data, std::uint32_t id, int, int result, const char*) { static_cast<Impl*>(data)->failed(id, result); };
            return events;
        }();

        static constexpr pw_registry_events REGISTRY_EVENTS = [] {
            pw_registry_events events { };
            events.version = PW_VERSION_REGISTRY_EVENTS;
            events.global = [](void* data, std::uint32_t id, std::uint32_t, const char* type, std::uint32_t, const spa_dict* props) {
                static_cast<Impl*>(data)->added(id, type, props);
            };
            events.global_remove = [](void* data, std::uint32_t id) { static_cast<Impl*>(data)->removed(id); };
            return events;
        }();

        loop = pw_thread_loop_new("bv-app-audio", nullptr);

        if (loop == nullptr) {
            return false;
        }

        context = pw_context_new(pw_thread_loop_get_loop(loop), nullptr, 0);

        if (context == nullptr) {
            return false;
        }

        core = pw_context_connect(context, nullptr, 0);

        if (core == nullptr) {
            return false;
        }

        pw_core_add_listener(core, &core_listener, &CORE_EVENTS, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);

        if (registry == nullptr) {
            return false;
        }

        pw_registry_add_listener(registry, &registry_listener, &REGISTRY_EVENTS, this);
        sync = pw_core_sync(core, PW_ID_CORE, 0);

        return pw_thread_loop_start(loop) == 0;
    }

    void done(std::uint32_t id, int seq)
    {
        if (id != PW_ID_CORE || seq != sync || round_trips >= 2) {
            return;
        }

        if (++round_trips < 2) {
            sync = pw_core_sync(core, PW_ID_CORE, 0);
            return;
        }

        send_apps();
    }

    void failed(std::uint32_t id, int result)
    {
        if (id == PW_ID_CORE && result == -EPIPE && !lost) {
            lost = true;
            sinks.lost();
        }
    }

    void added(std::uint32_t id, const char* type, const spa_dict* props)
    {
        static constexpr pw_node_events NODE_EVENTS = [] {
            pw_node_events events { };
            events.version = PW_VERSION_NODE_EVENTS;
            events.info = [](void* data, const pw_node_info* info) {
                if ((info->change_mask & PW_NODE_CHANGE_MASK_PROPS) != 0 && info->props != nullptr) {
                    auto* node = static_cast<Object*>(data);
                    node->props = read_props(info->props);
                    node->owner->changed();
                }
            };
            return events;
        }();

        static constexpr pw_client_events CLIENT_EVENTS = [] {
            pw_client_events events { };
            events.version = PW_VERSION_CLIENT_EVENTS;
            events.info = [](void* data, const pw_client_info* info) {
                if ((info->change_mask & PW_CLIENT_CHANGE_MASK_PROPS) != 0 && info->props != nullptr) {
                    auto* client = static_cast<Object*>(data);
                    client->props = read_props(info->props);
                    client->owner->changed();
                }
            };
            return events;
        }();

        std::string_view interface = type;
        bool node = interface == PW_TYPE_INTERFACE_Node;

        if (node) {
            if (props == nullptr || lookup(props, PW_KEY_MEDIA_CLASS) != PLAYBACK_CLASS) {
                return;
            }
        } else if (interface != PW_TYPE_INTERFACE_Client) {
            return;
        }

        auto* proxy = static_cast<pw_proxy*>(pw_registry_bind(registry, id, type, node ? PW_VERSION_NODE : PW_VERSION_CLIENT, 0));

        if (proxy == nullptr) {
            return;
        }

        auto [entry, inserted] = (node ? nodes : clients).try_emplace(id);

        if (!inserted) {
            pw_proxy_destroy(proxy);
            return;
        }

        Object& object = entry->second;
        object.owner = this;
        object.id = id;
        object.proxy = proxy;

        if (node) {
            pw_node_add_listener(reinterpret_cast<pw_node*>(proxy), &object.listener, &NODE_EVENTS, &object);
        } else {
            pw_client_add_listener(reinterpret_cast<pw_client*>(proxy), &object.listener, &CLIENT_EVENTS, &object);
        }
    }

    void removed(std::uint32_t id)
    {
        if (nodes.erase(id) + clients.erase(id) > 0) {
            changed();
        }
    }

    void changed()
    {
        update_captures();
        send_apps();
    }

    // Nothing for this app's own playback, also of its other instances, so a call is never heard
    // twice.
    std::optional<Playback> playback_of(const Props& node) const
    {
        const Props* client = nullptr;
        std::uint32_t client_id = 0;

        if (std::from_chars(node.client_id.data(), node.client_id.data() + node.client_id.size(), client_id).ec == std::errc { }) {
            if (auto found = clients.find(client_id); found != clients.end()) {
                // Whose it is is not known yet.
                if (!found->second.props) {
                    return std::nullopt;
                }

                client = &*found->second.props;
            }
        }

        auto get = [&](std::string Props::* key) -> const std::string& {
            return !(node.*key).empty() || client == nullptr ? node.*key : client->*key;
        };

        if (node.pid == own_pid || (client != nullptr && (client->pid == own_pid || client->sec_pid == own_pid))) {
            return std::nullopt;
        }

        const std::string& binary = get(&Props::binary);
        const std::string& name = get(&Props::name);
        const std::string& node_name = get(&Props::node_name);
        const std::string& icon = get(&Props::icon);

        if (node.serial.empty() || (!binary.empty() && binary == own_binary)) {
            return std::nullopt;
        }

        // An application often plays from several processes and streams: one entry for all of them.
        const std::string& key = !binary.empty() ? binary : !name.empty() ? name
                                                                          : node_name;

        if (key.empty()) {
            return std::nullopt;
        }

        return Playback {
            .serial = node.serial,
            .app = { .key = key, .name = !name.empty() ? name : key, .icon = !icon.empty() ? icon : binary },
        };
    }

    void send_apps()
    {
        if (!watching || lost || round_trips < 2) {
            return;
        }

        std::vector<ShareableApp> apps;

        for (const auto& [id, node] : nodes) {
            auto playback = node.props ? playback_of(*node.props) : std::nullopt;

            if (playback && !std::ranges::contains(apps, playback->app.key, &ShareableApp::key)) {
                apps.push_back(std::move(playback->app));
            }
        }

        std::ranges::sort(apps, { }, [](const ShareableApp& app) { return std::pair { lowercase(app.name), app.key }; });

        auto same = [](const ShareableApp& a, const ShareableApp& b) { return a.key == b.key && a.name == b.name && a.icon == b.icon; };

        if (sent && std::ranges::equal(*sent, apps, same)) {
            return;
        }

        sent = apps;
        sinks.apps(std::move(apps));
    }

    // Captures exactly the playing streams the selection includes.
    void update_captures()
    {
        if (lost) {
            return;
        }

        std::map<std::uint32_t, std::string> wanted;

        if (selection) {
            for (const auto& [id, node] : nodes) {
                auto playback = node.props ? playback_of(*node.props) : std::nullopt;

                if (playback && (selection->all_apps || std::ranges::contains(selection->apps, playback->app.key))) {
                    wanted.emplace(id, std::move(playback->serial));
                }
            }
        }

        for (auto capture = captures.begin(); capture != captures.end();) {
            auto still = wanted.find(capture->first);

            if (still != wanted.end() && still->second == capture->second.serial) {
                ++capture;
                continue;
            }

            std::uint32_t id = capture->first;
            capture = captures.erase(capture);
            mixer.remove(id);
        }

        for (auto& [id, serial] : wanted) {
            if (!captures.contains(id)) {
                capture_node(id, std::move(serial));
            }
        }
    }

    // A stream that cannot be captured is left out; the others still are.
    void capture_node(std::uint32_t node, std::string serial)
    {
        static constexpr pw_stream_events STREAM_EVENTS = [] {
            pw_stream_events events { };
            events.version = PW_VERSION_STREAM_EVENTS;
            events.process = [](void* data) {
                auto* capture = static_cast<Capture*>(data);
                capture->owner->process(*capture);
            };
            return events;
        }();

        // Without the last three the session manager may link a microphone in place of a stream
        // that went away.
        pw_properties* properties = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Screen",
            PW_KEY_NODE_NAME, CAPTURE_NAME, PW_KEY_NODE_LATENCY, "480/48000", PW_KEY_TARGET_OBJECT, serial.c_str(), "node.dont-reconnect", "true",
            "node.dont-fallback", "true", "node.dont-move", "true", nullptr);

        Capture& capture = captures[node];
        capture.owner = this;
        capture.node = node;
        capture.serial = std::move(serial);
        capture.stream = pw_stream_new(core, CAPTURE_NAME, properties);

        if (capture.stream == nullptr) {
            captures.erase(node);
            return;
        }

        pw_stream_add_listener(capture.stream, &capture.listener, &STREAM_EVENTS, &capture);

        // PipeWire converts what each application plays.
        spa_audio_info_raw info { };
        info.format = SPA_AUDIO_FORMAT_F32;
        info.rate = 48000;
        info.channels = 2;
        info.position[0] = SPA_AUDIO_CHANNEL_FL;
        info.position[1] = SPA_AUDIO_CHANNEL_FR;

        std::array<std::uint8_t, 1024> buffer { };
        spa_pod_builder builder { };
        spa_pod_builder_init(&builder, buffer.data(), static_cast<std::uint32_t>(buffer.size()));
        std::array<const spa_pod*, 1> params { spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info) };

        auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);

        if (pw_stream_connect(capture.stream, PW_DIRECTION_INPUT, PW_ID_ANY, flags, params.data(), static_cast<std::uint32_t>(params.size())) < 0) {
            captures.erase(node);
        }
    }

    void process(Capture& capture)
    {
        pw_buffer* buffer = pw_stream_dequeue_buffer(capture.stream);

        if (buffer == nullptr) {
            return;
        }

        if (buffer->buffer->n_datas > 0) {
            const spa_data& data = buffer->buffer->datas[0];

            if (data.data != nullptr && data.chunk != nullptr) {
                std::uint32_t offset = std::min(data.chunk->offset, data.maxsize);
                std::uint32_t size = std::min(data.chunk->size, data.maxsize - offset);
                const auto* samples = reinterpret_cast<const float*>(static_cast<const std::uint8_t*>(data.data) + offset);

                mixer.push(capture.node, { samples, size / sizeof(float) });
            }
        }

        pw_stream_queue_buffer(capture.stream, buffer);
    }
};

std::unique_ptr<AppAudio> AppAudio::create(Sinks sinks)
{
    pw_init(nullptr, nullptr);

    auto impl = std::make_unique<Impl>(std::move(sinks));

    if (!impl->start()) {
        return nullptr;
    }

    return std::unique_ptr<AppAudio> { new AppAudio { std::move(impl) } };
}

AppAudio::AppAudio(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

AppAudio::~AppAudio() = default;

void AppAudio::watch(bool watching)
{
    Impl::Lock lock { impl_->loop };

    impl_->watching = watching;
    impl_->sent.reset();
    impl_->send_apps();
}

void AppAudio::capture(std::optional<ScreenAudio> selection)
{
    Impl::Lock lock { impl_->loop };

    impl_->selection = std::move(selection);
    impl_->update_captures();
}

} // namespace binguschat::core::detail::media
