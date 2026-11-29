// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "microphone_meter.hpp"
#include "voice_store.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QProgressBar>
#include <QStackedWidget>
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

    level_ = new QProgressBar { content };
    level_->setObjectName("voice_level");
    level_->setRange(0, 100);
    level_->setTextVisible(false);
    level_->setFixedHeight(10);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Input Device"), content));
    layout->addWidget(input_device_);
    layout->addWidget(level_);
    layout->addWidget(muted_label(tr("Speak to see the microphone's level."), content));
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Output Device"), content));
    layout->addWidget(output_device_);
    layout->addSpacing(12);
    layout->addWidget(caption(tr("Processing"), content));

    VoiceStore::Processing processing = voice_.processing();

    auto add_option = [&](const QString& text, const char* name, bool on) {
        auto* box = new QCheckBox { text, content };
        box->setObjectName(name);
        box->setChecked(on);
        layout->addWidget(box);
        connect(box, &QCheckBox::toggled, this, [this] {
            voice_.set_processing({ .echo_cancellation = echo_cancellation_->isChecked(),
                .noise_suppression = noise_suppression_->isChecked(),
                .auto_gain = auto_gain_->isChecked() });
        });
        return box;
    };

    echo_cancellation_ = add_option(tr("Echo cancellation"), "echo_cancellation", processing.echo_cancellation);
    noise_suppression_ = add_option(tr("Noise suppression"), "noise_suppression", processing.noise_suppression);
    auto_gain_ = add_option(tr("Automatic gain control"), "auto_gain", processing.auto_gain);

    layout->addWidget(muted_label(tr("They apply from the next call on, or at once when one is running."), content));
    layout->addStretch();

    meter_ = new MicrophoneMeter { this };

    auto set_level = [this](float level) { level_->setValue(static_cast<int>(level * 100.0F)); };

    connect(meter_, &MicrophoneMeter::level_changed, this, [this, set_level](float level) {
        if (!voice_.in_call()) {
            set_level(level);
        }
    });

    connect(&voice_, &VoiceStore::level_changed, this, [this, set_level](float level) {
        if (voice_.in_call()) {
            set_level(level);
        }
    });

    connect(&voice_, &VoiceStore::call_changed, this, [this] { update_meter(); });

    connect(&bridge_, &Bridge::audio_devices_listed, this,
        [this](quint64 request, core::AudioKind kind, const QStringList& devices, const QString& current) {
            device_lists_.remove(request);
            device_selections_.remove(request);
            show_devices(kind == core::AudioKind::INPUT ? input_device_ : output_device_, devices, current);

            if (kind == core::AudioKind::INPUT) {
                update_meter();
            }
        });

    // A list that failed has nothing to show. A device the engine refused is not the one in use: show the one
    // that is, unless there is no audio to ask.
    connect(&bridge_, &Bridge::voice_failed, this, [this](quint64 request, const QString& code, const QString&) {
        if (request == 0) {
            return;
        }

        if (auto list = device_lists_.find(request); list != device_lists_.end()) {
            show_devices(list.value() == core::AudioKind::INPUT ? input_device_ : output_device_, {}, {});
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

    connect(input_device_, &QComboBox::activated, this, [this, choose] {
        choose(input_device_, core::AudioKind::INPUT);
        update_meter();
    });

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

void SettingsDialog::update_meter()
{
    bool wanted = page() == Page::VOICE && !voice_.in_call() && input_device_->isEnabled();

    if (wanted) {
        meter_->start(input_device_->currentData().toString());
        return;
    }

    meter_->stop();

    if (voice_.in_call()) {
        level_->setValue(static_cast<int>(voice_.level() * 100.0F));
    }
}

} // namespace binguschat::ui
