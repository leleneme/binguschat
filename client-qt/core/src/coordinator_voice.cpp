// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "binguschat/core/overloaded.hpp"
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

    std::size_t slot(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? 0 : 1;
    }

    bool is_device_error(const std::string& code)
    {
        return code == "device_not_found" || code == "device_failed" || code == "audio_unavailable";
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

bool Coordinator::ensure_engine()
{
    if (engine_) {
        return true;
    }

    auto self = *self_;

    // Runs on an engine thread: must never wait for room.
    engine_ = VoiceEngine::create([self](VoiceEngineEvent&& event) { static_cast<void>(self.reply(CoordinatorMessage { std::move(event) })); },
        [hub = video_](std::string_view identity, VideoSource source, std::unique_ptr<VideoFrame> frame) { hub->deliver(identity, source, std::move(frame)); });

    if (!engine_) {
        return false;
    }

    video_->attach(*engine_);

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

    for (const auto& [member_id, volume] : screen_volumes_) {
        engine_->set_screen_volume(member_id, volume);
    }

    return true;
}

void Coordinator::preload_audio_devices()
{
    if (VoiceEngine::supported()) {
        static_cast<void>(ensure_engine());
    }
}

void Coordinator::ask_devices(RequestId request, DeviceRequest device_request)
{
    AudioKind kind = device_request.kind;

    if (device_request.selecting) {
        std::string name = *device_request.selecting;
        selecting_[slot(kind)] = request;
        device_requests_[request.value] = std::move(device_request);
        engine_->select_device(kind, name, request.value);
        return;
    }

    device_requests_[request.value] = std::move(device_request);
    engine_->list_devices(kind, request.value);
}

void Coordinator::apply_voice_audio()
{
    if (engine_) {
        engine_->set_muted(voice_muted_ || voice_deafened_);
        engine_->set_deafened(voice_deafened_);
    }
}

void Coordinator::apply_voice_processing()
{
    if (engine_) {
        engine_->set_noise_suppression(voice_processing_.noise_suppression);
        engine_->set_input_sensitivity(voice_processing_.automatic_sensitivity, voice_processing_.sensitivity_db);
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

    if (command.mode == MicrophoneCheck::OFF) {
        check_request_.reset();

        if (engine_) {
            engine_->set_microphone_check(MicrophoneCheck::OFF, command.request.value);
        }

        return;
    }

    if (!VoiceEngine::supported()) {
        refuse("voice_unsupported", "this build has no voice support");
        return;
    }

    if (command.mode == MicrophoneCheck::LISTEN && voice_) {
        refuse("in_call", "the microphone cannot be played back during a call");
        return;
    }

    if (!ensure_engine()) {
        refuse("engine_failed", "the voice engine could not start");
        return;
    }

    check_request_ = command.request;
    engine_->set_microphone_check(command.mode, command.request.value);
}

void Coordinator::handle_join_voice(JoinVoice&& command)
{
    auto refuse = [&](std::string code, std::string message) {
        outbox_->push(VoiceFailed { command.request, std::move(code), std::move(message) });
    };

    if (!VoiceEngine::supported()) {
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

    if (!ensure_engine()) {
        refuse("engine_failed", "the voice engine could not start");
        return;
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
    voice_->renewing = false;
    voice_->phase = VoiceCall::Phase::CONNECTING;
    engine_->connect(join->url, join->token);
}

void Coordinator::voice_join_failed(RequestId request, Failure reason)
{
    if (!voice_ || voice_->token_request != request) {
        return;
    }

    outbox_->push(VoiceFailed { voice_->request, reason.code, std::move(reason.message) });

    // After a lost connection the engine is already out of the room.
    finish_voice(voice_->renewing ? "connection_lost" : reason.code);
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

    // Still waiting for the devices or the token: the engine knows nothing yet, and the JoinVoice gets its answer.
    bool waiting = voice_->phase == VoiceCall::Phase::PREPARING || (voice_->phase == VoiceCall::Phase::REQUESTING && !voice_->renewing);

    if (waiting) {
        outbox_->push(VoiceFailed { voice_->request, "cancelled", "the call ended before it started" });
    } else {
        engine_->disconnect();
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

    finish_video(call);

    if (call.token_request) {
        cancel_transfer(call.token_request->value);
        flows_.erase(call.token_request->value);
    }

    voice_self_dirty_ = false;
    voice_self_attempts_ = 0;
    voice_self_retry_at_.reset();

    publish_voice(call, VoiceConnection::DISCONNECTED, reason);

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
    if (!VoiceEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    voice_muted_ = command.muted;
    apply_voice_audio();
    report_voice_self();
}

void Coordinator::handle_voice_deafened(SetVoiceDeafened&& command)
{
    if (!VoiceEngine::supported()) {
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

    if (engine_) {
        engine_->set_screen_volume(command.member_id, command.volume);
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

// The engine knows the call's guild members by their member IDs there.
void Coordinator::apply_member_volumes(const std::string& origin)
{
    auto state = states_.find(origin);

    if (!engine_ || state == states_.end()) {
        return;
    }

    for (const Member& member : state->second->members) {
        auto kept = member_volumes_.find({ member.issuer, member.subject });
        bool was_applied = applied_member_ids_.erase(member.id) > 0;

        if (kept != member_volumes_.end()) {
            applied_member_ids_.insert(member.id);
            engine_->set_member_volume(member.id, static_cast<float>(kept->second) / 100.0F);
        } else if (was_applied) {
            engine_->set_member_volume(member.id, 1.0F);
        }
    }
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
    if (voice_self_retry_at_ && wall_now() >= *voice_self_retry_at_) {
        voice_self_retry_at_.reset();
        report_voice_self();
    }
}

void Coordinator::handle_list_devices(ListAudioDevices&& command)
{
    if (!VoiceEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    if (!ensure_engine()) {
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

    if (!VoiceEngine::supported()) {
        refuse("voice_unsupported", "this build has no voice support");
        return;
    }

    if (command.name.empty()) {
        refuse("invalid_input", "a device needs a name");
        return;
    }

    if (!ensure_engine()) {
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

void Coordinator::handle_voice_event(VoiceEngineEvent&& event)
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
                   [this](voice::Devices& devices) { voice_devices(std::move(devices)); },
                   [this](voice::Error& error) { voice_error(std::move(error)); },
                   [this](voice::TrackPublished& track) { video_track_published(std::move(track)); },
                   [this](voice::TrackUnpublished& track) { video_track_unpublished(track); },
                   [this](voice::TrackMuted& track) { video_track_muted(track); },
                   [this](voice::TrackResized& track) { video_track_resized(track); },
                   [this](voice::MicrophoneLevel& level) {
                       if (check_request_) {
                           outbox_->push(MicrophoneLevel { level.level_db, level.open });
                       }
                   },
                   [this](voice::ShareableApps& apps) {
                       if (voice_ && voice_->watching_apps) {
                           outbox_->push(ShareableAppsChanged { std::move(apps.apps) });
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
    voice_->renewed = false;
    voice_self_attempts_ = 0;

    apply_voice_audio();
    apply_member_volumes(voice_->origin);
    start_video();
    publish_voice(*voice_, VoiceConnection::CONNECTED, "");
    report_voice_self();
}

void Coordinator::voice_disconnected(const std::string& reason)
{
    // "client" answers our own disconnect, which already ended the call. Anything else about a call
    // that is not connected (or waiting for the engine) is left over from an earlier one.
    if (reason == "client" || !voice_ || voice_->phase == VoiceCall::Phase::PREPARING || voice_->phase == VoiceCall::Phase::REQUESTING) {
        return;
    }

    // Once the engine gives up reconnecting, its token may be too old: one new token per call, staying
    // "reconnecting" meanwhile.
    bool final = reason == "duplicate_identity" || reason == "participant_removed" || reason == "room_deleted";

    if (!final && !voice_->renewed && guilds_.contains(voice_->origin)) {
        voice_->renewed = true;
        voice_->renewing = true;
        voice_->phase = VoiceCall::Phase::REQUESTING;
        publish_voice(*voice_, VoiceConnection::RECONNECTING, "");
        request_voice_token();
        return;
    }

    finish_voice(reason);
}

void Coordinator::voice_error(voice::Error&& error)
{
    RequestId request;

    if (screen_audio_error(error)) {
        return;
    }

    if (auto video = video_error(error)) {
        outbox_->push(VoiceFailed { *video, std::move(error.code), std::move(error.message) });
        return;
    }

    if (check_request_ && error.request == check_request_->value) {
        check_request_.reset();
        outbox_->push(VoiceFailed { RequestId { error.request }, std::move(error.code), std::move(error.message) });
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

        // A list that failed is all there will be; a call waiting for it goes ahead and reports the audio
        // it cannot use when publishing.
        if (listing || error.code == "audio_unavailable") {
            devices_loaded(kind);
        }

        if (quiet) {
            return;
        }

        request = RequestId { error.request };
    } else if (is_device_error(error.code)) {
        // Audio that failed while publishing, which the publish failure after it reports.
        return;
    } else if (voice_) {
        request = voice_->request;
    }

    outbox_->push(VoiceFailed { request, std::move(error.code), std::move(error.message) });
}

void Coordinator::voice_devices(voice::Devices&& devices)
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
