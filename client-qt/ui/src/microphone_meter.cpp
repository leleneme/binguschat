// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "microphone_meter.hpp"

#include <QAudioDevice>
#include <QAudioSource>
#include <QMediaDevices>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace binguschat::ui {

namespace {

    // The quietest level the meter shows, in decibels below full scale.
    constexpr double FLOOR_DB = 60.0;

    template <typename Sample>
    double sum_of_squares(const QByteArray& data, double scale, double offset)
    {
        double sum = 0;
        qsizetype count = data.size() / static_cast<qsizetype>(sizeof(Sample));

        for (qsizetype i = 0; i < count; ++i) {
            Sample sample;
            std::memcpy(&sample, data.constData() + i * static_cast<qsizetype>(sizeof(Sample)), sizeof(Sample));
            double value = (static_cast<double>(sample) - offset) / scale;
            sum += value * value;
        }

        return sum;
    }

} // namespace

MicrophoneMeter::MicrophoneMeter(QObject* parent)
    : QObject { parent }
{
}

MicrophoneMeter::~MicrophoneMeter() = default;

void MicrophoneMeter::start(const QString& device_name)
{
    stop();

    QAudioDevice device = QMediaDevices::defaultAudioInput();

    for (const QAudioDevice& candidate : QMediaDevices::audioInputs()) {
        if (candidate.description() == device_name) {
            device = candidate;
            break;
        }
    }

    if (device.isNull()) {
        return;
    }

    format_ = device.preferredFormat();
    source_ = std::make_unique<QAudioSource>(device, format_);
    input_ = source_->start();

    if (input_ == nullptr) {
        source_.reset();
        return;
    }

    connect(input_, &QIODevice::readyRead, this, &MicrophoneMeter::read);
}

void MicrophoneMeter::stop()
{
    if (source_) {
        source_->stop();
    }

    source_.reset();
    input_ = nullptr;
    emit level_changed(0);
}

void MicrophoneMeter::read()
{
    if (input_ == nullptr) {
        return;
    }

    QByteArray data = input_->readAll();
    double sum = 0;
    qsizetype count = 0;

    switch (format_.sampleFormat()) {
    case QAudioFormat::UInt8:
        sum = sum_of_squares<std::uint8_t>(data, 128.0, 128.0);
        count = data.size();
        break;
    case QAudioFormat::Int16:
        sum = sum_of_squares<std::int16_t>(data, 32768.0, 0.0);
        count = data.size() / 2;
        break;
    case QAudioFormat::Int32:
        sum = sum_of_squares<std::int32_t>(data, 2147483648.0, 0.0);
        count = data.size() / 4;
        break;
    case QAudioFormat::Float:
        sum = sum_of_squares<float>(data, 1.0, 0.0);
        count = data.size() / 4;
        break;
    case QAudioFormat::Unknown:
    case QAudioFormat::NSampleFormats:
        return;
    }

    if (count == 0) {
        return;
    }

    double rms = std::sqrt(sum / static_cast<double>(count));
    double decibels = rms > 0 ? 20.0 * std::log10(rms) : -FLOOR_DB;

    emit level_changed(static_cast<float>(std::clamp((decibels + FLOOR_DB) / FLOOR_DB, 0.0, 1.0)));
}

} // namespace binguschat::ui
