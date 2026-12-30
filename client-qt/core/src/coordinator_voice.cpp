// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "binguschat/core/overloaded.hpp"
#include "backoff.hpp"
#include "validation.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    // The guild learns of a join from LiveKit's webhook, a moment after the engine connects: a report
    // that arrives first is answered not_in_voice, and tried again.
    constexpr std::chrono::milliseconds SELF_RETRY_DELAY = 1s;
    constexpr int SELF_RETRY_LIMIT = 5;

    constexpr std::string_view INPUT_KEY = "voice.input";
    constexpr std::string_view OUTPUT_KEY = "voice.output";

    constexpr float MIN_SENSITIVITY_DB = -100.0F;

    constexpr float LEVEL_STEP = 0.02F;

    // A lost call is joined again at once, then with these waits, for about a minute.
    constexpr Backoff REJOIN_BACKOFF { .first = 1s, .cap = 8s, .max_doublings = 3 };
    constexpr std::chrono::seconds REJOIN_LIMIT = 60s;

    // A call connected this long starts over with the waits when it drops.
    constexpr std::chrono::seconds STABLE_AFTER = 30s;

    bool is_final(const std::string& reason)
    {
        return reason == "duplicate_identity" || reason == "participant_removed" || reason == "room_deleted" || reason == "join_unauthorized"
            || reason == "join_unsupported";
    }

    std::size_t slot(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? 0 : 1;
    }

    std::optional<VoiceState> to_voice_state(const net::guild_api::VoiceStateData& data)
    {
        if (!is_uuid(data.member_id) || !data.channel_id || !is_uuid(*data.channel_id)) {
            return std::nullopt;
        }

        return VoiceState {
            .member_id = data.member_id,
            .channel_id = *data.channel_id,
            .self_mute = data.self_mute,
            .self_deaf = data.self_deaf,
            .server_mute = data.server_mute,
            .camera = data.camera,
            .screen = data.screen,
        };
    }

    // A frame with no channel means the member left voice.
    void apply_voice_change(std::vector<VoiceState>& states, const net::guild_api::VoiceStateData& data)
    {
        auto existing = std::ranges::find(states, data.member_id, &VoiceState::member_id);

        if (!data.channel_id) {
            if (existing != states.end()) {
                states.erase(existing);
            }

            return;
        }

        VoiceState state = *to_voice_state(data);

        if (existing != states.end()) {
            *existing = std::move(state);
        } else {
            states.push_back(std::move(state));
        }
    }

} // namespace

void Coordinator::restore_voice_setting(const Setting& setting)
{
    if (setting.key == INPUT_KEY) {
        voice_settings_.input = setting.value;
    } else if (setting.key == OUTPUT_KEY) {
        voice_settings_.output = setting.value;
    }
}

void Coordinator::save_voice_setting(const std::string& key, const std::string& value)
{
    restore_voice_setting(Setting { key, value });
    save(storage::SaveSetting { key, value });
}

bool Coordinator::ensure_media()
{
    if (media_) {
        return true;
    }

    auto self = *self_;

    // Runs on an engine thread: must never wait for room.
    media_ = media::MediaEngine::create([self](media::Event&& event) { static_cast<void>(self.reply(CoordinatorMessage { std::move(event) })); },
        [video = video_](std::string_view track, std::unique_ptr<VideoFrame> frame) { video->deliver(track, std::move(frame)); });

    if (!media_) {
        return false;
    }

    video_->attach(*media_);

    // Lists both kinds once, which calls wait for.
    for (AudioKind kind : { AudioKind::INPUT, AudioKind::OUTPUT }) {
        ask_devices(internal_request(), { .kind = kind, .selecting = std::nullopt, .quiet = true });
    }

    // A saved device that is gone says so.
    if (voice_settings_.input) {
        ask_devices(internal_request(), { .kind = AudioKind::INPUT, .selecting = *voice_settings_.input });
    }

    if (voice_settings_.output) {
        ask_devices(internal_request(), { .kind = AudioKind::OUTPUT, .selecting = *voice_settings_.output });
    }

    apply_voice_audio();
    apply_voice_processing();

    return true;
}

void Coordinator::preload_audio_devices()
{
    if (media::MediaEngine::supported()) {
        static_cast<void>(ensure_media());
    }
}

void Coordinator::ask_devices(RequestId request, DeviceRequest device_request)
{
    AudioKind kind = device_request.kind;

    if (device_request.selecting) {
        std::string name = *device_request.selecting;
        selecting_[slot(kind)] = request;
        device_requests_[request.value] = std::move(device_request);
        media_->select_audio_device(kind, name, request.value);
        return;
    }

    device_requests_[request.value] = std::move(device_request);
    media_->list_audio_devices(kind, request.value);
}

void Coordinator::apply_voice_audio()
{
    if (!media_) {
        return;
    }

    media_->set_deafened(voice_deafened_);

    // The room also tells the server.
    if (room_) {
        room_->set_muted(voice_muted_ || voice_deafened_);
        dispatch_room_events();
    } else {
        media_->set_muted(voice_muted_ || voice_deafened_);
    }
}

void Coordinator::apply_voice_processing()
{
    if (media_) {
        media_->set_noise_suppression(voice_processing_.noise_suppression);
        media_->set_input_sensitivity(voice_processing_.automatic_sensitivity, voice_processing_.sensitivity_db);
    }
}

void Coordinator::handle_voice_processing(SetVoiceProcessing&& command)
{
    float sensitivity = command.sensitivity_db;
    command.sensitivity_db = std::isnan(sensitivity) ? MIN_SENSITIVITY_DB : std::clamp(sensitivity, MIN_SENSITIVITY_DB, 0.0F);

    voice_processing_ = command;
    apply_voice_processing();
}

void Coordinator::handle_check_microphone(CheckMicrophone&& command)
{
    auto refuse = [&](std::string code, std::string message) {
        outbox_->push(VoiceFailed { command.request, std::move(code), std::move(message) });
    };

    if (command.mode != MicrophoneCheck::OFF) {
        if (!media::MediaEngine::supported()) {
            refuse("voice_unsupported", "this build has no voice support");
            return;
        }

        if (command.mode == MicrophoneCheck::LISTEN && voice_) {
            refuse("in_call", "the microphone cannot be played back during a call");
            return;
        }

        if (!ensure_media()) {
            refuse("engine_failed", "the voice engine could not start");
            return;
        }
    }

    check_mode_ = command.mode;
    check_request_ = command.request;

    if (media_) {
        media_->set_microphone_check(check_mode_, check_request_.value);
    }
}

void Coordinator::handle_join_voice(JoinVoice&& command)
{
    auto refuse = [&](std::string code, std::string message) {
        outbox_->push(VoiceFailed { command.request, std::move(code), std::move(message) });
    };

    if (!media::MediaEngine::supported()) {
        refuse("voice_unsupported", "this build has no voice support");
        return;
    }

    if (!guilds_.contains(command.origin)) {
        refuse("no_guild_session", std::format("no session with {}", command.origin));
        return;
    }

    if (!is_uuid(command.channel_id)) {
        refuse("invalid_input", "not a valid ID");
        return;
    }

    end_voice("client");

    if (!ensure_media()) {
        refuse("engine_failed", "the voice engine could not start");
        return;
    }

    if (check_mode_ == MicrophoneCheck::LISTEN) {
        check_mode_ = MicrophoneCheck::METER;
        media_->set_microphone_check(check_mode_, check_request_.value);
    }

    VoiceCall call;
    call.origin = std::move(command.origin);
    call.channel_id = std::move(command.channel_id);
    call.request = command.request;
    voice_ = std::move(call);

    publish_voice(*voice_, VoiceConnection::CONNECTING, "");

    // Joining before the audio devices load can leave the whole call without sound.
    if (!audio_ready()) {
        voice_->phase = VoiceCall::Phase::PREPARING;
        return;
    }

    request_voice_token();
}

bool Coordinator::audio_ready() const noexcept
{
    return devices_loaded_[0] && devices_loaded_[1];
}

void Coordinator::devices_loaded(AudioKind kind)
{
    devices_loaded_[slot(kind)] = true;
    start_prepared_call();
}

void Coordinator::start_prepared_call()
{
    if (voice_ && voice_->phase == VoiceCall::Phase::PREPARING && audio_ready()) {
        voice_->phase = VoiceCall::Phase::REQUESTING;
        request_voice_token();
    }
}

void Coordinator::request_voice_token()
{
    RequestId request = internal_request();

    voice_->token_request = request;
    flows_[request.value] = VoiceJoinFlow { };
    send_guild(request, voice_->origin, net::guild_api::join_voice(voice_->origin, voice_->channel_id));
}

void Coordinator::advance(RequestId request, VoiceJoinFlow&, net::HttpResult&& result)
{
    if (voice_ && voice_->token_request == request && result && (result->status == 403 || result->status == 404)) {
        voice_->refused = true;
    }

    auto join = net::decode_response<net::guild_api::VoiceJoin>(std::move(result));

    if (!join) {
        fail(request, failure_from(join.error()));
        return;
    }

    bool secure = join->url.starts_with("wss://") || (policy_.allow_loopback_http && join->url.starts_with("ws://"));

    if (!secure || join->token.empty()) {
        fail(request, Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "the guild sent an unusable voice address" });
        return;
    }

    flows_.erase(request.value);

    if (!voice_ || voice_->token_request != request) {
        return;
    }

    voice_->token_request.reset();
    voice_->phase = VoiceCall::Phase::CONNECTING;
    open_room(join->url, join->token);
}

void Coordinator::open_room(const std::string& url, const std::string& token)
{
    if (!voice_->video_tracks.empty()) {
        voice_->video_tracks.clear();
        publish_video_tracks();
    }

    video_->start();

    std::uint64_t connection = ++voice_connection_;
    auto self = *self_;

    net::SocketSink sink = [self, connection](net::SocketEvent& event) {
        VoiceSocketReport report { connection, std::move(event) };

        if (self.send(std::move(report))) {
            return true;
        }

        event = std::move(report.event);
        return false;
    };

    voice::RoomConfig config {
        .url = url,
        .token = token,
        .connection = connection,
        .muted = voice_muted_ || voice_deafened_,
        .volume = [this](std::string_view member_id) { return member_volume(member_id); },
        .screen_volume =
            [this](std::string_view member_id) {
                auto kept = screen_volumes_.find(std::string { member_id });
                return kept != screen_volumes_.end() ? kept->second : 1.0F;
            },
    };

    room_ = std::make_unique<voice::Room>(*media_, std::move(config), std::move(sink));
    restore_video();
}

void Coordinator::handle_voice_socket(VoiceSocketReport&& report)
{
    if (room_ && report.connection == voice_connection_) {
        room_->socket_event(std::move(report.event));
        dispatch_room_events();
    }
}

void Coordinator::handle_media_event(media::Event&& event)
{
    if (auto* devices = std::get_if<media::Devices>(&event.data)) {
        voice_devices(std::move(*devices));
        return;
    }

    if (const auto* level = std::get_if<media::MicrophoneLevel>(&event.data)) {
        if (check_mode_ != MicrophoneCheck::OFF) {
            outbox_->push(MicrophoneLevel { level->level_db, level->open });
        }

        return;
    }

    // Errors of device commands are about no connection in particular.
    if (auto* error = std::get_if<media::Error>(&event.data); error != nullptr && (error->request != 0 || event.connection == 0)) {
        voice_error(std::move(*error));
        return;
    }

    if (room_) {
        room_->media_event(std::move(event));
        dispatch_room_events();
    }
}

// The room's reports are handled once it has returned, as they may end it.
void Coordinator::dispatch_room_events()
{
    if (!room_) {
        return;
    }

    std::uint64_t connection = voice_connection_;

    for (auto& event : room_->take_events()) {
        if (!room_ || connection != voice_connection_) {
            return;
        }

        handle_voice_event(std::move(event));
    }
}

void Coordinator::voice_join_failed(RequestId request, Failure reason)
{
    if (!voice_ || voice_->token_request != request) {
        return;
    }

    flows_.erase(request.value);
    voice_->token_request.reset();

    // While rejoining only a definite refusal ends the call: the guild may be restarting.
    if (voice_->rejoining && !voice_->refused) {
        retry_voice();
        return;
    }

    outbox_->push(VoiceFailed { voice_->request, reason.code, std::move(reason.message) });
    finish_voice(voice_->rejoining ? "connection_lost" : reason.code);
}

void Coordinator::handle_leave_voice(LeaveVoice&&)
{
    end_voice("client");
}

void Coordinator::end_voice(const std::string& reason)
{
    if (!voice_) {
        return;
    }

    // Still waiting for the devices or the first token: the JoinVoice gets its answer.
    bool waiting = voice_->phase == VoiceCall::Phase::PREPARING || (voice_->phase == VoiceCall::Phase::REQUESTING && !voice_->rejoining);

    if (waiting) {
        outbox_->push(VoiceFailed { voice_->request, "cancelled", "the call ended before it started" });
    }

    if (room_) {
        room_->leave();
    }

    finish_voice(reason);
}

void Coordinator::end_voice_in(const std::string& origin, const std::string& reason)
{
    if (voice_ && voice_->origin == origin) {
        end_voice(reason);
    }
}

void Coordinator::finish_voice(const std::string& reason)
{
    if (!voice_) {
        return;
    }

    VoiceCall call = std::move(*voice_);
    voice_.reset();
    room_.reset();
    video_->stop();
    static_cast<void>(sync_app_audio());

    for (auto source : { VideoSource::CAMERA, VideoSource::SCREEN }) {
        if (call.own(source).state != LocalVideoState::OFF) {
            outbox_->push(LocalVideoChanged { source, LocalVideoState::OFF });
        }
    }

    if (!call.video_tracks.empty()) {
        outbox_->push(VideoTracksChanged { call.origin, call.channel_id, { } });
    }

    if (call.token_request) {
        cancel_transfer(call.token_request->value);
        flows_.erase(call.token_request->value);
    }

    voice_self_dirty_ = false;
    voice_self_attempts_ = 0;
    voice_self_retry_at_.reset();

    publish_voice(call, VoiceConnection::DISCONNECTED, reason);
    clear_voice_activity();
}

void Coordinator::clear_voice_activity()
{
    if (!speaking_.empty()) {
        speaking_.clear();
        outbox_->push(VoiceSpeakers { });
    }

    if (voice_level_ != 0) {
        voice_level_ = 0;
        outbox_->push(VoiceLevel { 0 });
    }
}

void Coordinator::publish_voice(const VoiceCall& call, VoiceConnection state, const std::string& reason)
{
    outbox_->push(VoiceConnectionChanged { call.origin, call.channel_id, state, reason });
}

void Coordinator::handle_voice_muted(SetVoiceMuted&& command)
{
    if (!media::MediaEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    voice_muted_ = command.muted;
    apply_voice_audio();
    report_voice_self();
}

void Coordinator::handle_voice_deafened(SetVoiceDeafened&& command)
{
    if (!media::MediaEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    voice_deafened_ = command.deafened;
    apply_voice_audio();
    report_voice_self();
}

void Coordinator::handle_screen_volume(SetScreenVolume&& command)
{
    if (!is_uuid(command.member_id) || !(command.volume >= 0 && command.volume <= MAX_SCREEN_VOLUME)) {
        outbox_->push(VoiceFailed { command.request, "invalid_input", "not a valid member or volume" });
        return;
    }

    screen_volumes_[command.member_id] = command.volume;

    if (room_) {
        room_->apply_volumes();
    }
}

void Coordinator::handle_member_volume(SetMemberVolume&& command)
{
    if (command.issuer.empty() || command.subject.empty() || command.percent < 0 || command.percent > MAX_MEMBER_VOLUME) {
        outbox_->push(VoiceFailed { command.request, "invalid_input", "not a valid user or volume" });
        return;
    }

    std::pair key { command.issuer, command.subject };

    if (command.percent == DEFAULT_MEMBER_VOLUME) {
        member_volumes_.erase(key);
    } else {
        member_volumes_[key] = command.percent;
    }

    save(storage::SaveMemberVolume { { std::move(command.issuer), std::move(command.subject), command.percent } });

    if (voice_) {
        apply_member_volumes(voice_->origin);
    }
}

void Coordinator::apply_member_volumes(const std::string& origin)
{
    if (room_ && voice_ && voice_->origin == origin) {
        room_->apply_volumes();
    }
}

// The room knows the guild's members by their member IDs there.
float Coordinator::member_volume(std::string_view member_id) const
{
    auto state = voice_ ? states_.find(voice_->origin) : states_.end();

    if (state != states_.end()) {
        for (const Member& member : state->second->members) {
            if (member.id != member_id) {
                continue;
            }

            if (auto kept = member_volumes_.find({ member.issuer, member.subject }); kept != member_volumes_.end()) {
                return static_cast<float>(kept->second) / 100.0F;
            }
        }
    }

    return 1.0F;
}

void Coordinator::report_voice_self()
{
    if (!voice_ || voice_->phase != VoiceCall::Phase::CONNECTED) {
        return;
    }

    // One report at a time, so the guild ends up with the last.
    if (voice_self_in_flight_) {
        voice_self_dirty_ = true;
        return;
    }

    RequestId request = internal_request();
    net::guild_api::VoiceSelfBody body { .self_mute = voice_muted_ || voice_deafened_, .self_deaf = voice_deafened_ };

    voice_self_in_flight_ = true;
    voice_self_dirty_ = false;
    voice_self_retry_at_.reset();
    flows_[request.value] = VoiceSelfFlow { };
    send_guild(request, voice_->origin, net::guild_api::set_voice_self(voice_->origin, body));
}

void Coordinator::advance(RequestId request, VoiceSelfFlow&, net::HttpResult&& result)
{
    auto done = net::decode_response<net::NoContent>(std::move(result));

    if (!done) {
        fail(request, failure_from(done.error()));
        return;
    }

    flows_.erase(request.value);
    voice_self_attempts_ = 0;
    voice_self_finished(std::nullopt);
}

void Coordinator::voice_self_finished(std::optional<Failure> failure)
{
    voice_self_in_flight_ = false;

    if (failure && failure->code == "not_in_voice" && voice_ && voice_self_attempts_ < SELF_RETRY_LIMIT) {
        ++voice_self_attempts_;
        voice_self_dirty_ = false;
        voice_self_retry_at_ = wall_now() + SELF_RETRY_DELAY;
        return;
    }

    if (voice_self_dirty_) {
        report_voice_self();
    }
}

void Coordinator::run_voice()
{
    if (voice_ && voice_->retry_at && Clock::now() >= *voice_->retry_at) {
        voice_->retry_at.reset();
        request_voice_token();
    }

    if (room_) {
        room_->on_deadline(Clock::now());
        dispatch_room_events();
    }

    if (voice_self_retry_at_ && wall_now() >= *voice_self_retry_at_) {
        voice_self_retry_at_.reset();
        report_voice_self();
    }
}

void Coordinator::handle_list_devices(ListAudioDevices&& command)
{
    if (!media::MediaEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    if (!ensure_media()) {
        outbox_->push(VoiceFailed { command.request, "engine_failed", "the voice engine could not start" });
        return;
    }

    ask_devices(command.request, { .kind = command.kind, .selecting = std::nullopt });
}

void Coordinator::handle_select_device(SelectAudioDevice&& command)
{
    auto refuse = [&](std::string code, std::string message) {
        outbox_->push(VoiceFailed { command.request, std::move(code), std::move(message) });
    };

    if (!media::MediaEngine::supported()) {
        refuse("voice_unsupported", "this build has no voice support");
        return;
    }

    if (command.name.empty()) {
        refuse("invalid_input", "a device needs a name");
        return;
    }

    if (!ensure_media()) {
        refuse("engine_failed", "the voice engine could not start");
        return;
    }

    // The engine still answers the older choice, which nobody waits for any more.
    if (auto pending = selecting_[slot(command.kind)]; pending && device_requests_.contains(pending->value)) {
        device_requests_[pending->value].quiet = true;
        outbox_->push(VoiceFailed { *pending, "cancelled", "another device was chosen" });
    }

    ask_devices(command.request, { .kind = command.kind, .selecting = command.name });
}

void Coordinator::handle_voice_event(voice::Event&& event)
{
    std::visit(Overloaded {
                   [this](voice::Connected&) { voice_connected(); },
                   [this](voice::Reconnecting&) {
                       if (voice_ && voice_->phase == VoiceCall::Phase::CONNECTED) {
                           voice_->phase = VoiceCall::Phase::RECONNECTING;
                           publish_voice(*voice_, VoiceConnection::RECONNECTING, "");
                       }
                   },
                   [this](voice::Reconnected&) {
                       if (voice_ && voice_->phase == VoiceCall::Phase::RECONNECTING) {
                           voice_->phase = VoiceCall::Phase::CONNECTED;
                           publish_voice(*voice_, VoiceConnection::CONNECTED, "");
                           voice_self_attempts_ = 0;
                           report_voice_self();
                       }
                   },
                   [this](voice::Disconnected& disconnected) { voice_disconnected(disconnected.reason); },
                   [this](voice::Speakers& speakers) {
                       if (voice_ && voice_->phase == VoiceCall::Phase::CONNECTED && speakers.identities != speaking_) {
                           speaking_ = speakers.identities;
                           outbox_->push(VoiceSpeakers { std::move(speakers.identities) });
                       }
                   },
                   [this](voice::Level& level) {
                       float stepped = std::round(std::clamp(level.level, 0.0F, 1.0F) / LEVEL_STEP) * LEVEL_STEP;

                       if (voice_ && voice_->phase == VoiceCall::Phase::CONNECTED && stepped != voice_level_) {
                           voice_level_ = stepped;
                           outbox_->push(VoiceLevel { stepped });
                       }
                   },
                   [this](voice::TrackPublished& track) { video_track_published(std::move(track)); },
                   [this](voice::TrackUnpublished& track) { video_track_unpublished(track); },
                   [this](voice::LocalVideo& video) { local_video_changed(video); },
                   [this](voice::VideoStream& stream) { video_->bind(stream.track, stream.identity, stream.source); },
                   [this](voice::VideoStreamEnded& stream) { video_->unbind(stream.track); },
                   [this](voice::Error& error) {
                       if (error.screen_audio) {
                           stop_screen_audio(std::move(error.message));
                       } else if (error.source) {
                           video_failed(*error.source, std::move(error));
                       } else if (voice_) {
                           outbox_->push(VoiceFailed { voice_->request, std::move(error.code), std::move(error.message) });
                       }
                   },
               },
        event);
}

void Coordinator::voice_connected()
{
    if (!voice_ || voice_->phase != VoiceCall::Phase::CONNECTING) {
        return;
    }

    voice_->phase = VoiceCall::Phase::CONNECTED;
    voice_->rejoining = false;
    voice_->connected_at = Clock::now();
    voice_self_attempts_ = 0;

    publish_voice(*voice_, VoiceConnection::CONNECTED, "");
    report_voice_self();
}

void Coordinator::voice_disconnected(const std::string& reason)
{
    if (!voice_) {
        return;
    }

    room_.reset();
    video_->stop();

    bool joining = !voice_->rejoining && !voice_->connected_at;

    if (joining && reason == "connect_failed") {
        outbox_->push(VoiceFailed { voice_->request, reason, "could not connect to the voice server" });
    }

    if (joining || is_final(reason) || !guilds_.contains(voice_->origin)) {
        finish_voice(reason);
        return;
    }

    retry_voice();
}

void Coordinator::retry_voice()
{
    Deadline now = Clock::now();

    if (voice_->connected_at && now - *voice_->connected_at >= STABLE_AFTER) {
        voice_->attempts = 0;
        voice_->lost_at.reset();
    }

    voice_->connected_at.reset();

    if (!voice_->lost_at) {
        voice_->lost_at = now;
    }

    auto wait = voice_->attempts == 0 ? std::chrono::milliseconds { 0 } : REJOIN_BACKOFF.delay(voice_->attempts - 1);

    if (now + wait - *voice_->lost_at > REJOIN_LIMIT) {
        finish_voice("connection_lost");
        return;
    }

    bool announced = voice_->rejoining || voice_->phase == VoiceCall::Phase::RECONNECTING;

    // Nothing is sent until the call is back.
    for (auto source : { VideoSource::CAMERA, VideoSource::SCREEN }) {
        if (voice_->own(source).wanted) {
            set_local_video(source, LocalVideoState::STARTING);
        }
    }

    ++voice_->attempts;
    voice_->rejoining = true;
    voice_->phase = VoiceCall::Phase::REQUESTING;
    voice_->retry_at = now + wait;

    if (!announced) {
        publish_voice(*voice_, VoiceConnection::RECONNECTING, "");
    }

    clear_voice_activity();
}

void Coordinator::voice_error(media::Error&& error)
{
    RequestId request;

    // A check that fails is left off.
    if (error.request != 0 && check_mode_ != MicrophoneCheck::OFF && error.request == check_request_.value) {
        check_mode_ = MicrophoneCheck::OFF;
        outbox_->push(VoiceFailed { check_request_, std::move(error.code), std::move(error.message) });
        return;
    }

    if (error.request != 0) {
        auto pending = device_requests_.find(error.request);

        if (pending == device_requests_.end()) {
            return;
        }

        bool quiet = pending->second.quiet;
        AudioKind kind = pending->second.kind;
        bool listing = !pending->second.selecting;
        device_requests_.erase(pending);

        // A list that failed is all there will be; a call waiting for it goes ahead.
        if (listing || error.code == "audio_unavailable") {
            devices_loaded(kind);
        }

        if (quiet) {
            return;
        }

        request = RequestId { error.request };
    } else if (voice_) {
        request = voice_->request;
    }

    outbox_->push(VoiceFailed { request, std::move(error.code), std::move(error.message) });
}

void Coordinator::voice_devices(media::Devices&& devices)
{
    RequestId request;

    if (auto pending = device_requests_.find(devices.request); pending != device_requests_.end()) {
        auto& selecting = pending->second.selecting;
        bool newest = selecting_[slot(devices.kind)] == RequestId { devices.request };

        // A choice is remembered once the engine reports using it, unless a newer one replaced it.
        if (selecting && newest && devices.current == *selecting) {
            save_voice_setting(std::string { devices.kind == AudioKind::INPUT ? INPUT_KEY : OUTPUT_KEY }, *selecting);
        }

        if (newest) {
            selecting_[slot(devices.kind)].reset();
        }

        request = RequestId { devices.request };
        device_requests_.erase(pending);
    }

    AudioKind kind = devices.kind;
    outbox_->push(AudioDevicesListed { request, kind, std::move(devices.names), std::move(devices.current) });
    devices_loaded(kind);
}

void Coordinator::load_voice_states(const std::string& origin)
{
    if (!guilds_.contains(origin)) {
        return;
    }

    if (!voice_states_.begin(origin)) {
        return;
    }

    RequestId request = internal_request();

    flows_[request.value] = VoiceStatesFlow { .origin = origin };
    send_guild(request, origin, net::guild_api::voice_states(origin));
}

void Coordinator::advance(RequestId request, VoiceStatesFlow& flow, net::HttpResult&& result)
{
    auto list = net::decode_response<std::vector<net::guild_api::VoiceStateData>>(std::move(result));

    if (!list) {
        fail(request, failure_from(list.error()));
        return;
    }

    std::vector<VoiceState> states;

    for (const auto& data : *list) {
        auto converted = to_voice_state(data);

        if (!converted) {
            fail(request, Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "a voice state is malformed" });
            return;
        }

        states.push_back(std::move(*converted));
    }

    std::string origin = flow.origin;
    flows_.erase(request.value);
    finish_voice_states(origin, std::move(states));
}

void Coordinator::finish_voice_states(const std::string& origin, std::optional<std::vector<VoiceState>>&& states)
{
    auto outcome = voice_states_.finish(origin, live_.contains(origin), std::move(states), apply_voice_change);

    if (outcome == LiveOutcome::RELOAD) {
        load_voice_states(origin);
    } else if (outcome == LiveOutcome::CHANGED) {
        publish_voice_states(origin);
    }
}

bool Coordinator::apply_voice_frame(const std::string& origin, net::guild_api::VoiceStateData&& data)
{
    if (!is_uuid(data.member_id) || (data.channel_id && !is_uuid(*data.channel_id))) {
        return false;
    }

    if (voice_states_.buffer(origin, std::move(data))) {
        return true;
    }

    apply_voice_change(voice_states_.edit(origin), data);
    publish_voice_states(origin);
    return true;
}

void Coordinator::publish_voice_states(const std::string& origin)
{
    outbox_->push(VoiceStatesChanged { origin, voice_states_.view(origin) });
}

void Coordinator::drop_voice_states(const std::string& origin)
{
    auto previous = voice_states_.drop(origin);

    if (previous && !previous->empty()) {
        outbox_->push(VoiceStatesChanged { origin, std::make_shared<const std::vector<VoiceState>>() });
    }
}

} // namespace binguschat::core::detail
