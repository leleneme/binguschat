// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QAudioFormat>
#include <QObject>
#include <QString>

#include <memory>

class QAudioSource;
class QIODevice;

namespace binguschat::ui {

// The level of an input device, for the settings while no call is running (the voice engine reports
// the level during one).
class MicrophoneMeter : public QObject {
    Q_OBJECT

public:
    explicit MicrophoneMeter(QObject* parent = nullptr);
    ~MicrophoneMeter() override;

    // Listens to the input device with this name, or the default one when there is none by that name.
    void start(const QString& device_name);
    void stop();

signals:
    // 0 to 1.
    void level_changed(float level);

private:
    void read();

    std::unique_ptr<QAudioSource> source_;
    QIODevice* input_ = nullptr;
    QAudioFormat format_;
};

} // namespace binguschat::ui
