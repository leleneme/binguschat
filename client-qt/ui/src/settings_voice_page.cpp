// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "voice_store.hpp"

#include <algorithm>

namespace binguschat::ui {

SettingsDialog::Devices& SettingsDialog::devices_of(core::AudioKind kind)
{
    return kind == core::AudioKind::INPUT ? input_ : output_;
}

QStringList SettingsDialog::input_devices() const
{
    return input_.names;
}

int SettingsDialog::input_device_index() const
{
    return input_.current;
}

bool SettingsDialog::input_devices_ready() const
{
    return input_.ready;
}

QStringList SettingsDialog::output_devices() const
{
    return output_.names;
}

int SettingsDialog::output_device_index() const
{
    return output_.current;
}

bool SettingsDialog::output_devices_ready() const
{
    return output_.ready;
}

void SettingsDialog::show_devices(core::AudioKind kind, const QStringList& devices, const QString& current)
{
    Devices& list = devices_of(kind);

    if (devices.isEmpty()) {
        list = { { tr("No devices found") }, 0, false };
    } else {
        list = { devices, std::max(0, static_cast<int>(devices.indexOf(current))), true };
    }

    emit devices_changed();
}

void SettingsDialog::load_devices()
{
    load_devices(core::AudioKind::INPUT);
    load_devices(core::AudioKind::OUTPUT);
}

void SettingsDialog::load_devices(core::AudioKind kind)
{
    device_lists_.insert(bridge_.list_audio_devices(kind), kind);
}

void SettingsDialog::choose_input_device(int index)
{
    choose_device(core::AudioKind::INPUT, index);
}

void SettingsDialog::choose_output_device(int index)
{
    choose_device(core::AudioKind::OUTPUT, index);
}

void SettingsDialog::choose_device(core::AudioKind kind, int index)
{
    Devices& list = devices_of(kind);

    if (!list.ready || index < 0 || index >= list.names.size()) {
        return;
    }

    list.current = index;
    device_selections_.insert(bridge_.select_audio_device(kind, list.names[index]), kind);
    emit devices_changed();
}

bool SettingsDialog::automatic_sensitivity() const
{
    return voice_.processing().automatic_sensitivity;
}

void SettingsDialog::set_automatic_sensitivity(bool automatic)
{
    VoiceStore::Processing processing = voice_.processing();
    processing.automatic_sensitivity = automatic;
    voice_.set_processing(processing);
}

double SettingsDialog::sensitivity_db() const
{
    return static_cast<double>(voice_.processing().sensitivity_db);
}

void SettingsDialog::set_sensitivity_db(double threshold)
{
    VoiceStore::Processing processing = voice_.processing();
    processing.sensitivity_db = static_cast<float>(threshold);
    voice_.set_processing(processing);
}

QVariantList SettingsDialog::noise_choices() const
{
    struct Choice {
        core::NoiseSuppression value;
        QString label;
    };

    QVariantList choices;

    for (const Choice& choice : { Choice { core::NoiseSuppression::HIGH, tr("High: removes background noise like fans, traffic and typing") },
             Choice { core::NoiseSuppression::LOW, tr("Low: lowers background noise, for a more natural voice") },
             Choice { core::NoiseSuppression::OFF, tr("Off: sends your microphone as it is") } }) {
        choices.append(QVariantMap { { QStringLiteral("label"), choice.label }, { QStringLiteral("value"), static_cast<int>(choice.value) } });
    }

    return choices;
}

int SettingsDialog::noise_suppression() const
{
    return static_cast<int>(voice_.processing().noise_suppression);
}

void SettingsDialog::set_noise_suppression(int mode)
{
    VoiceStore::Processing processing = voice_.processing();
    processing.noise_suppression = static_cast<core::NoiseSuppression>(mode);
    voice_.set_processing(processing);
}

bool SettingsDialog::microphone_listening() const
{
    return voice_.microphone_check() == core::MicrophoneCheck::LISTEN;
}

bool SettingsDialog::microphone_test_available() const
{
    return microphone_listening() || !voice_.in_call();
}

void SettingsDialog::toggle_microphone_test()
{
    microphone_test_status_.clear();
    voice_.check_microphone(microphone_listening() ? core::MicrophoneCheck::METER : core::MicrophoneCheck::LISTEN);
    emit microphone_test_changed();
}

void SettingsDialog::update_microphone_test()
{
    emit microphone_test_changed();
}

// Opens the microphone while the Voice page shows, for the level; listening goes on until it is stopped
// or the page is left.
void SettingsDialog::update_meter()
{
    if (page() != Page::VOICE) {
        voice_.check_microphone(core::MicrophoneCheck::OFF);
        return;
    }

    if (voice_.microphone_check() == core::MicrophoneCheck::OFF) {
        voice_.check_microphone(core::MicrophoneCheck::METER);
    }
}

} // namespace binguschat::ui
