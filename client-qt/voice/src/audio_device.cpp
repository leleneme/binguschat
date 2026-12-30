// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "audio_device.hpp"

#include "api/audio/create_audio_device_module.h"
#include "api/make_ref_counted.h"

#include <array>
#include <cstdint>
#include <optional>

namespace binguschat::voice {

namespace {

    using Adm = webrtc::AudioDeviceModule;

    std::vector<std::string> device_names(webrtc::AudioDeviceModule& device, BvAudioKind kind)
    {
        const bool input = kind == BV_AUDIO_INPUT;
        const int count = input ? device.RecordingDevices() : device.PlayoutDevices();
        std::vector<std::string> names;

        for (int index = 0; index < count; ++index) {
            char name[webrtc::kAdmMaxDeviceNameSize] = { };
            char guid[webrtc::kAdmMaxGuidSize] = { };
            const auto position = static_cast<uint16_t>(index);

            if (input) {
                device.RecordingDeviceName(position, name, guid);
            } else {
                device.PlayoutDeviceName(position, name, guid);
            }

            names.emplace_back(name);
        }

        return names;
    }

    int index_of(const std::vector<std::string>& names, const std::string& name)
    {
        for (size_t index = 0; index < names.size(); ++index) {
            if (names[index] == name) {
                return static_cast<int>(index);
            }
        }

        return -1;
    }

    // Stops the stream of one direction around the change, then starts it if `active`.
    bool switch_device(webrtc::AudioDeviceModule& device, BvAudioKind kind, uint16_t index, bool active)
    {
        if (kind == BV_AUDIO_INPUT) {
            device.StopRecording();

            if (device.SetRecordingDevice(index) != 0) {
                return false;
            }

            device.InitMicrophone();

            return !active || (device.InitRecording() == 0 && device.StartRecording() == 0);
        }

        device.StopPlayout();

        if (device.SetPlayoutDevice(index) != 0) {
            return false;
        }

        device.InitSpeaker();

        return !active || (device.InitPlayout() == 0 && device.StartPlayout() == 0);
    }

    class PlatformAudioDevice : public AudioDevice {
        // First: the return type of on_worker is deduced.
        template <typename Call>
        auto on_worker(Call&& call) const
        {
            if (worker_->IsCurrent()) {
                return call();
            }

            return worker_->BlockingCall(call);
        }

        // `fallback` answers while there is no platform module.
        template <typename Result, typename Call>
        Result forward(Result fallback, Call&& call) const
        {
            return on_worker([&]() -> Result { return device_ ? static_cast<Result>(call(*device_)) : fallback; });
        }

    public:
        PlatformAudioDevice(const webrtc::Environment& env, webrtc::Thread* worker)
            : env_(env)
            , worker_(worker)
        {
        }

        ~PlatformAudioDevice() override
        {
            on_worker([this] {
                if (device_) {
                    device_->Terminate();
                    device_ = nullptr;
                }
            });
        }

        bool ensure() override
        {
            if (device_) {
                return true;
            }

            auto device = webrtc::CreateAudioDeviceModule(env_, webrtc::AudioDeviceModule::kPlatformDefaultAudio);

            if (!device || device->Init() != 0) {
                return false;
            }

            device_ = device;
            configure();
            device_->RegisterAudioCallback(transport_);

            if (playing_ && device_->InitPlayout() == 0) {
                device_->StartPlayout();
            }

            if (recording_ && device_->InitRecording() == 0) {
                device_->StartRecording();
            }

            return true;
        }

        uint16_t chosen_index(BvAudioKind kind, uint16_t fallback) const
        {
            const auto& name = chosen_[kind];

            if (!name || !device_) {
                return fallback;
            }

            const int index = index_of(device_names(*device_, kind), *name);

            return index < 0 ? fallback : static_cast<uint16_t>(index);
        }

        DeviceList list(BvAudioKind kind) override
        {
            DeviceList list;

            if (!device_) {
                return list;
            }

            list.names = device_names(*device_, kind);

            if (chosen_[kind]) {
                list.current = index_of(list.names, *chosen_[kind]);
            } else if (!list.names.empty()) {
                list.current = 0;
            }

            return list;
        }

        Selection select(BvAudioKind kind, const std::string& name) override
        {
            if (!device_) {
                return Selection::failed;
            }

            const int index = index_of(device_names(*device_, kind), name);

            if (index < 0) {
                return Selection::not_found;
            }

            const bool active = kind == BV_AUDIO_INPUT ? recording_ : playing_;

            if (!switch_device(*device_, kind, static_cast<uint16_t>(index), active)) {
                // Back to the device in use before.
                switch_device(*device_, kind, chosen_index(kind, 0), active);
                return Selection::failed;
            }

            chosen_[kind] = name;

            return Selection::done;
        }

        // libwebrtc starts recording for any unmuted audio it sends, screen sound included, and stops it
        // once all of one connection is muted, whatever another sends.
        void limit_recording(bool allowed, bool held) override
        {
            recording_allowed_ = allowed;
            recording_held_ = held;
        }

        int32_t RegisterAudioCallback(webrtc::AudioTransport* transport) override
        {
            return on_worker([this, transport] {
                transport_ = transport;
                return device_ ? device_->RegisterAudioCallback(transport) : 0;
            });
        }

        // The platform module is initialized when created, so libwebrtc's Init has nothing to do.
        int32_t Init() override { return 0; }
        bool Initialized() const override { return true; }

        // libwebrtc is about to drop what the audio threads call into, and only the platform's
        // Terminate waits for them. It is initialized again at once, to keep the devices usable.
        int32_t Terminate() override
        {
            return on_worker([this] {
                if (!device_) {
                    return 0;
                }

                device_->Terminate();

                if (device_->Init() != 0) {
                    device_ = nullptr;
                } else {
                    configure();
                }

                return 0;
            });
        }

        int32_t SetPlayoutDevice(uint16_t index) override
        {
            return on_worker([this, index] {
                return device_ ? device_->SetPlayoutDevice(chosen_index(BV_AUDIO_OUTPUT, index)) : 0;
            });
        }

        int32_t SetRecordingDevice(uint16_t index) override
        {
            return on_worker([this, index] {
                return device_ ? device_->SetRecordingDevice(chosen_index(BV_AUDIO_INPUT, index)) : 0;
            });
        }

        int32_t StartPlayout() override
        {
            return on_worker([this] {
                playing_ = true;
                return device_ ? device_->StartPlayout() : 0;
            });
        }

        int32_t StopPlayout() override
        {
            return on_worker([this] {
                playing_ = false;
                return device_ ? device_->StopPlayout() : 0;
            });
        }

        int32_t StartRecording() override
        {
            return on_worker([this] {
                if (!recording_allowed_) {
                    return 0;
                }

                recording_ = true;
                return device_ ? device_->StartRecording() : 0;
            });
        }

        int32_t StopRecording() override
        {
            return on_worker([this] {
                if (recording_held_) {
                    return 0;
                }

                recording_ = false;
                return device_ ? device_->StopRecording() : 0;
            });
        }

        bool Playing() const override
        {
            return forward<bool>(playing_, [](Adm& adm) { return adm.Playing(); });
        }
        bool Recording() const override
        {
            return forward<bool>(recording_, [](Adm& adm) { return adm.Recording(); });
        }

        int32_t PlayoutDelay(uint16_t* delay_ms) const override
        {
            *delay_ms = 0;

            return forward<int32_t>(0, [&](Adm& adm) { return adm.PlayoutDelay(delay_ms); });
        }

        int32_t ActiveAudioLayer(AudioLayer* layer) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.ActiveAudioLayer(layer); });
        }
        int16_t PlayoutDevices() override
        {
            return forward<int16_t>(0, [&](Adm& adm) { return adm.PlayoutDevices(); });
        }
        int16_t RecordingDevices() override
        {
            return forward<int16_t>(0, [&](Adm& adm) { return adm.RecordingDevices(); });
        }

        int32_t PlayoutDeviceName(
            uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize], char guid[webrtc::kAdmMaxGuidSize]) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.PlayoutDeviceName(index, name, guid); });
        }

        int32_t RecordingDeviceName(
            uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize], char guid[webrtc::kAdmMaxGuidSize]) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.RecordingDeviceName(index, name, guid); });
        }

        int32_t SetPlayoutDevice(WindowsDeviceType type) override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return adm.SetPlayoutDevice(type); });
        }
        int32_t SetRecordingDevice(WindowsDeviceType type) override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return adm.SetRecordingDevice(type); });
        }
        int32_t InitPlayout() override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return adm.InitPlayout(); });
        }
        int32_t InitRecording() override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return recording_allowed_ ? adm.InitRecording() : 0; });
        }
        int32_t InitSpeaker() override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return adm.InitSpeaker(); });
        }
        int32_t InitMicrophone() override
        {
            return forward<int32_t>(0, [&](Adm& adm) { return adm.InitMicrophone(); });
        }
        bool PlayoutIsInitialized() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.PlayoutIsInitialized(); });
        }
        bool RecordingIsInitialized() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.RecordingIsInitialized(); });
        }
        bool SpeakerIsInitialized() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.SpeakerIsInitialized(); });
        }
        bool MicrophoneIsInitialized() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.MicrophoneIsInitialized(); });
        }

        int32_t PlayoutIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.PlayoutIsAvailable(available); });
        }
        int32_t RecordingIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.RecordingIsAvailable(available); });
        }
        int32_t SpeakerVolumeIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SpeakerVolumeIsAvailable(available); });
        }
        int32_t MicrophoneVolumeIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MicrophoneVolumeIsAvailable(available); });
        }
        int32_t SpeakerMuteIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SpeakerMuteIsAvailable(available); });
        }
        int32_t MicrophoneMuteIsAvailable(bool* available) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MicrophoneMuteIsAvailable(available); });
        }
        int32_t StereoPlayoutIsAvailable(bool* available) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.StereoPlayoutIsAvailable(available); });
        }
        int32_t StereoRecordingIsAvailable(bool* available) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.StereoRecordingIsAvailable(available); });
        }
        int32_t SetSpeakerVolume(uint32_t volume) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetSpeakerVolume(volume); });
        }
        int32_t SetMicrophoneVolume(uint32_t volume) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetMicrophoneVolume(volume); });
        }
        int32_t SpeakerVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SpeakerVolume(volume); });
        }
        int32_t MaxSpeakerVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MaxSpeakerVolume(volume); });
        }
        int32_t MinSpeakerVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MinSpeakerVolume(volume); });
        }
        int32_t MicrophoneVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MicrophoneVolume(volume); });
        }
        int32_t MaxMicrophoneVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MaxMicrophoneVolume(volume); });
        }
        int32_t MinMicrophoneVolume(uint32_t* volume) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MinMicrophoneVolume(volume); });
        }
        int32_t SetSpeakerMute(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetSpeakerMute(enable); });
        }
        int32_t SetMicrophoneMute(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetMicrophoneMute(enable); });
        }
        int32_t SetStereoPlayout(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetStereoPlayout(enable); });
        }
        int32_t SetStereoRecording(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SetStereoRecording(enable); });
        }
        int32_t EnableBuiltInAEC(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.EnableBuiltInAEC(enable); });
        }
        int32_t EnableBuiltInAGC(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.EnableBuiltInAGC(enable); });
        }
        int32_t EnableBuiltInNS(bool enable) override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.EnableBuiltInNS(enable); });
        }
        int32_t SpeakerMute(bool* enabled) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.SpeakerMute(enabled); });
        }
        int32_t MicrophoneMute(bool* enabled) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.MicrophoneMute(enabled); });
        }
        int32_t StereoPlayout(bool* enabled) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.StereoPlayout(enabled); });
        }
        int32_t StereoRecording(bool* enabled) const override
        {
            return forward<int32_t>(-1, [&](Adm& adm) { return adm.StereoRecording(enabled); });
        }
        bool BuiltInAECIsAvailable() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.BuiltInAECIsAvailable(); });
        }
        bool BuiltInAGCIsAvailable() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.BuiltInAGCIsAvailable(); });
        }
        bool BuiltInNSIsAvailable() const override
        {
            return forward<bool>(false, [&](Adm& adm) { return adm.BuiltInNSIsAvailable(); });
        }

    private:
        void configure()
        {
            device_->SetPlayoutDevice(chosen_index(BV_AUDIO_OUTPUT, 0));
            device_->InitSpeaker();
            bool stereo = false;
            device_->StereoPlayoutIsAvailable(&stereo);
            device_->SetStereoPlayout(stereo);

            device_->SetRecordingDevice(chosen_index(BV_AUDIO_INPUT, 0));
            device_->InitMicrophone();
        }

        const webrtc::Environment env_;
        webrtc::Thread* const worker_;
        webrtc::scoped_refptr<Adm> device_;

        // By name, indexed by BvAudioKind: indices move when devices come and go.
        std::array<std::optional<std::string>, 2> chosen_;

        // What libwebrtc asked for, to bring a late platform module up to date.
        webrtc::AudioTransport* transport_ = nullptr;
        bool playing_ = false;
        bool recording_ = false;
        bool recording_allowed_ = false;
        bool recording_held_ = false;
    };

} // namespace

webrtc::scoped_refptr<AudioDevice> create_audio_device(const webrtc::Environment& env, webrtc::Thread* worker)
{
    return webrtc::make_ref_counted<PlatformAudioDevice>(env, worker);
}

} // namespace binguschat::voice
