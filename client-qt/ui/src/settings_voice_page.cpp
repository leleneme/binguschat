// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "sensitivity_slider.hpp"
#include "voice_store.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace binguschat::ui {

namespace {

    void show_devices(QComboBox* combo, const QStringList& devices, const QString& current)
    {
        QSignalBlocker blocker { combo };
        combo->clear();

        if (devices.isEmpty()) {
            combo->addItem(SettingsDialog::tr("No devices found"));
            combo->setEnabled(false);
            return;
        }

        combo->setEnabled(true);

        for (const QString& device : devices) {
            combo->addItem(device, device);
        }

        if (int index = combo->findData(current); index >= 0) {
            combo->setCurrentIndex(index);
        }
    }

} // namespace

QWidget* SettingsDialog::build_voice_page()
{
    auto* content = new QWidget { this };

    input_device_ = new QComboBox { content };
    input_device_->setObjectName("input_device");
    output_device_ = new QComboBox { content };
    output_device_->setObjectName("output_device");

    for (QComboBox* combo : { input_device_, output_device_ }) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(24);
        combo->addItem(tr("Loading…"));
        combo->setEnabled(false);
    }

    automatic_sensitivity_ = new QCheckBox { tr("Automatically determine input sensitivity"), content };
    automatic_sensitivity_->setObjectName("automatic_sensitivity");

    sensitivity_ = new SensitivitySlider { content };
    sensitivity_->setObjectName("input_sensitivity");
    sensitivity_hint_ = muted_label({ }, content);

    auto* suppression = new QWidget { content };
    auto* suppression_layout = new QVBoxLayout { suppression };
    suppression_layout->setContentsMargins(0, 0, 0, 0);
    suppression_layout->setSpacing(4);

    noise_suppression_ = new QButtonGroup { suppression };

    struct Choice {
        core::NoiseSuppression value;
        QString label;
    };

    for (const Choice& choice : { Choice { core::NoiseSuppression::HIGH, tr("High: removes background noise like fans, traffic and typing") },
             Choice { core::NoiseSuppression::LOW, tr("Low: lowers background noise, for a more natural voice") },
             Choice { core::NoiseSuppression::OFF, tr("Off: sends your microphone as it is") } }) {
        auto* button = new QRadioButton { choice.label, suppression };
        noise_suppression_->addButton(button, static_cast<int>(choice.value));
        suppression_layout->addWidget(button);
    }

    microphone_test_ = new QPushButton { content };
    microphone_test_->setObjectName("microphone_test");
    microphone_test_status_ = muted_label({ }, content);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Input Device"), content));
    layout->addWidget(input_device_);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Input Sensitivity"), content));
    layout->addWidget(automatic_sensitivity_);
    layout->addWidget(sensitivity_);
    layout->addWidget(sensitivity_hint_);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Noise Suppression"), content));
    layout->addWidget(suppression);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Microphone Test"), content));
    layout->addWidget(muted_label(tr("Hear yourself as the others do, to compare these settings. Use headphones."), content));
    layout->addWidget(microphone_test_, 0, Qt::AlignLeft);
    layout->addWidget(microphone_test_status_);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Output Device"), content));
    layout->addWidget(output_device_);
    layout->addStretch();

    show_processing();
    update_microphone_test();

    connect(&voice_, &VoiceStore::processing_changed, this, [this] { show_processing(); });

    connect(automatic_sensitivity_, &QCheckBox::toggled, this, [this](bool automatic) {
        VoiceStore::Processing processing = voice_.processing();
        processing.automatic_sensitivity = automatic;
        voice_.set_processing(processing);
    });

    connect(sensitivity_, &SensitivitySlider::threshold_changed, this, [this](float threshold) {
        VoiceStore::Processing processing = voice_.processing();
        processing.sensitivity_db = threshold;
        voice_.set_processing(processing);
    });

    connect(noise_suppression_, &QButtonGroup::idClicked, this, [this](int id) {
        VoiceStore::Processing processing = voice_.processing();
        processing.noise_suppression = static_cast<core::NoiseSuppression>(id);
        voice_.set_processing(processing);
    });

    connect(&voice_, &VoiceStore::microphone_level, sensitivity_, &SensitivitySlider::set_level);

    connect(microphone_test_, &QPushButton::clicked, this, [this] {
        bool listening = voice_.microphone_check() == core::MicrophoneCheck::LISTEN;
        microphone_test_status_->clear();
        voice_.check_microphone(listening ? core::MicrophoneCheck::METER : core::MicrophoneCheck::LISTEN);
    });

    connect(&voice_, &VoiceStore::microphone_check_changed, this, [this] { update_microphone_test(); });
    connect(&voice_, &VoiceStore::microphone_check_failed, microphone_test_status_, &QLabel::setText);

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        update_microphone_test();
        update_meter();
    });

    // The microphone stays open only while the dialog shows this page.
    connect(this, &QDialog::finished, this, [this] { voice_.check_microphone(core::MicrophoneCheck::OFF); });

    connect(&bridge_, &Bridge::audio_devices_listed, this,
        [this](quint64 request, core::AudioKind kind, const QStringList& devices, const QString& current) {
            device_lists_.remove(request);
            device_selections_.remove(request);
            show_devices(kind == core::AudioKind::INPUT ? input_device_ : output_device_, devices, current);
        });

    // A list that failed has nothing to show. A device the engine refused is not the one in use: show the one
    // that is, unless there is no audio to ask.
    connect(&bridge_, &Bridge::voice_failed, this, [this](quint64 request, const QString& code, const QString&) {
        if (request == 0) {
            return;
        }

        if (auto list = device_lists_.find(request); list != device_lists_.end()) {
            show_devices(list.value() == core::AudioKind::INPUT ? input_device_ : output_device_, { }, { });
            device_lists_.erase(list);
            return;
        }

        if (auto selection = device_selections_.find(request); selection != device_selections_.end()) {
            core::AudioKind kind = selection.value();
            device_selections_.erase(selection);

            if (code != QStringLiteral("audio_unavailable")) {
                load_devices(kind);
            }
        }
    });

    auto choose = [this](QComboBox* combo, core::AudioKind kind) {
        QString name = combo->currentData().toString();

        if (!name.isEmpty()) {
            device_selections_.insert(bridge_.select_audio_device(kind, name), kind);
        }
    };

    connect(input_device_, &QComboBox::activated, this, [choose, this] { choose(input_device_, core::AudioKind::INPUT); });
    connect(output_device_, &QComboBox::activated, this, [choose, this] { choose(output_device_, core::AudioKind::OUTPUT); });

    return titled_page(tr("Voice & Audio"), content, this);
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

// Opens the microphone while this page shows, for the level; listening goes on until it is stopped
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

void SettingsDialog::show_processing()
{
    const VoiceStore::Processing& processing = voice_.processing();

    QSignalBlocker automatic_blocker { automatic_sensitivity_ };
    automatic_sensitivity_->setChecked(processing.automatic_sensitivity);

    sensitivity_->set_automatic(processing.automatic_sensitivity);
    sensitivity_->set_threshold(processing.sensitivity_db);
    sensitivity_hint_->setText(processing.automatic_sensitivity
            ? tr("Only your voice is sent, leaving out keyboards, clicks and other sounds.")
            : tr("Only sound above the line is sent: drag it just above the noise you want left out."));

    if (QAbstractButton* button = noise_suppression_->button(static_cast<int>(processing.noise_suppression))) {
        button->setChecked(true);
    }
}

void SettingsDialog::update_microphone_test()
{
    bool listening = voice_.microphone_check() == core::MicrophoneCheck::LISTEN;

    microphone_test_->setText(listening ? tr("Stop Checking") : tr("Let's Check"));
    microphone_test_->setEnabled(listening || !voice_.in_call());
    microphone_test_->setToolTip(voice_.in_call() && !listening ? tr("Not available during a call.") : QString { });
}

} // namespace binguschat::ui
