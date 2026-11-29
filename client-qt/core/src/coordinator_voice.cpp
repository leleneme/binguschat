// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Voice (client spec §6, voice): joining and leaving the one call, the engine's events, the user's own
// mute and deafen, audio devices, and the voice states of active guilds.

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
    constexpr std::string_view ECHO_KEY = "voice.echo_cancellation";
    constexpr std::string_view NOISE_KEY = "voice.noise_suppression";
    constexpr std::string_view GAIN_KEY = "voice.auto_gain";

    // Levels are sent in steps of this size.
    constexpr float LEVEL_STEP = 0.02F;

    std::size_t slot(AudioKind kind)
    {
        return kind == AudioKind::INPUT ? 0 : 1;
    }

    std::string flag(bool value)
    {
        return value ? "true" : "false";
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
    } else if (setting.key == ECHO_KEY) {
        voice_settings_.echo_cancellation = setting.value != "false";
    } else if (setting.key == NOISE_KEY) {
        voice_settings_.noise_suppression = setting.value != "false";
    } else if (setting.key == GAIN_KEY) {
        voice_settings_.auto_gain = setting.value != "false";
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

    // Runs on an engine thread: hands the event over, never waits for room.
    engine_ = VoiceEngine::create([self](VoiceEngineEvent&& event) { static_cast<void>(self.reply(CoordinatorMessage { std::move(event) })); });

    if (!engine_) {
        return false;
    }

    engine_->set_echo_cancellation(voice_settings_.echo_cancellation);
    engine_->set_noise_suppression(voice_settings_.noise_suppression);
    engine_->set_auto_gain(voice_settings_.auto_gain);

    // A saved device that is gone says so.
    if (voice_settings_.input) {
        ask_devices(internal_request(), { .kind = AudioKind::INPUT, .selecting = *voice_settings_.input });
    }

    if (voice_settings_.output) {
        ask_devices(internal_request(), { .kind = AudioKind::OUTPUT, .selecting = *voice_settings_.output });
    }

    apply_voice_audio();
    return true;
}

void Coordinator::preload_audio_devices()
{
    if (!VoiceEngine::supported() || !ensure_engine()) {
        return;
    }

    for (AudioKind kind : { AudioKind::INPUT, AudioKind::OUTPUT }) {
        ask_devices(internal_request(), { .kind = kind, .selecting = std::nullopt, .quiet = true });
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

    // One call at a time, across guilds.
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
    request_voice_token();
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

    // Still waiting for the token: the engine knows nothing yet, and the JoinVoice gets its answer.
    bool waiting = voice_->phase == VoiceCall::Phase::REQUESTING && !voice_->renewing;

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

void Coordinator::handle_audio_processing(SetAudioProcessing&& command)
{
    if (!VoiceEngine::supported()) {
        outbox_->push(VoiceFailed { command.request, "voice_unsupported", "this build has no voice support" });
        return;
    }

    save_voice_setting(std::string { ECHO_KEY }, flag(command.echo_cancellation));
    save_voice_setting(std::string { NOISE_KEY }, flag(command.noise_suppression));
    save_voice_setting(std::string { GAIN_KEY }, flag(command.auto_gain));

    // A stopped engine takes the settings when it starts.
    if (engine_) {
        engine_->set_echo_cancellation(command.echo_cancellation);
        engine_->set_noise_suppression(command.noise_suppression);
        engine_->set_auto_gain(command.auto_gain);
    }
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
    publish_voice(*voice_, VoiceConnection::CONNECTED, "");
    report_voice_self();
}

void Coordinator::voice_disconnected(const std::string& reason)
{
    // "client" answers our own disconnect, which already ended the call. Anything else about a call
    // that is not connected (or waiting for the engine) is left over from an earlier one.
    if (reason == "client" || !voice_ || voice_->phase == VoiceCall::Phase::REQUESTING) {
        return;
    }

    // The engine reconnects by itself; once it gives up, the token it holds may be too old to try again.
    // One new token per call, and the call stays "reconnecting" meanwhile. Being removed, the room
    // going away or joining from another device is final.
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

    if (error.request != 0) {
        auto pending = device_requests_.find(error.request);

        if (pending == device_requests_.end()) {
            return;
        }

        bool quiet = pending->second.quiet;
        device_requests_.erase(pending);

        if (quiet) {
            return;
        }

        request = RequestId { error.request };
    } else if (is_device_error(error.code)) {
        // Applying the audio processing failed, which nobody waits for.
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

    outbox_->push(AudioDevicesListed { request, devices.kind, std::move(devices.names), std::move(devices.current) });
}

void Coordinator::load_voice_states(const std::string& origin)
{
    if (!guilds_.contains(origin)) {
        return;
    }

    // What the running request answers may predate this reason to ask; ask again once it ends.
    if (voice_loading_.contains(origin)) {
        voice_reload_.insert(origin);
        return;
    }

    RequestId request = internal_request();

    voice_loading_.insert(origin);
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
    voice_loading_.erase(origin);

    // Deactivated meanwhile: nothing keeps this current any more.
    if (!live_.contains(origin)) {
        voice_buffered_.erase(origin);
        voice_reload_.erase(origin);
        return;
    }

    if (voice_reload_.erase(origin) > 0) {
        voice_buffered_.erase(origin);
        load_voice_states(origin);
        return;
    }

    auto buffered = voice_buffered_.extract(origin);

    if (!states && !buffered) {
        return;
    }

    auto& current = voice_states_[origin];

    if (states) {
        current = std::move(*states);
    }

    // Frames that came while the list loaded go on top of it.
    if (buffered) {
        for (const auto& data : buffered.mapped()) {
            apply_voice_change(current, data);
        }
    }

    publish_voice_states(origin);
}

bool Coordinator::apply_voice_frame(const std::string& origin, net::guild_api::VoiceStateData&& data)
{
    if (!is_uuid(data.member_id) || (data.channel_id && !is_uuid(*data.channel_id))) {
        return false;
    }

    if (voice_loading_.contains(origin)) {
        voice_buffered_[origin].push_back(std::move(data));
        return true;
    }

    apply_voice_change(voice_states_[origin], data);
    publish_voice_states(origin);
    return true;
}

void Coordinator::publish_voice_states(const std::string& origin)
{
    outbox_->push(VoiceStatesChanged { origin, voice_states_[origin] });
}

void Coordinator::drop_voice_states(const std::string& origin, bool announce)
{
    auto found = voice_states_.find(origin);
    bool had_states = found != voice_states_.end() && !found->second.empty();

    voice_states_.erase(origin);
    voice_buffered_.erase(origin);
    voice_loading_.erase(origin);
    voice_reload_.erase(origin);

    if (announce && had_states) {
        outbox_->push(VoiceStatesChanged { origin, { } });
    }
}

} // namespace binguschat::core::detail
