// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "voice_store.hpp"

namespace binguschat::ui {

VoiceStore::VoiceStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    connect(&bridge_, &Bridge::voice_connection_changed, this, &VoiceStore::connection_changed);
    connect(&bridge_, &Bridge::voice_failed, this, [this](quint64, const QString& code, const QString& message) { failed(code, message); });

    connect(&bridge_, &Bridge::voice_states_changed, this, [this](const QString& origin, const QList<VoiceMemberState>& states) {
        if (states.isEmpty()) {
            states_.remove(origin);
        } else {
            states_.insert(origin, states);
        }

        emit states_changed(origin);
    });

    connect(&bridge_, &Bridge::voice_speakers_changed, this, [this](const QStringList& ids) {
        speakers_ = QSet<QString> { ids.begin(), ids.end() };
        emit speakers_changed();
    });

    connect(&bridge_, &Bridge::voice_level_changed, this, [this](float level) {
        level_ = level;
        emit level_changed(level);
    });

    // A new account starts with no call and no states.
    connect(&bridge_, &Bridge::signed_out, this, [this] {
        QStringList origins = states_.keys();
        states_.clear();

        for (const QString& origin : origins) {
            emit states_changed(origin);
        }
    });
}

VoiceStore::Phase VoiceStore::phase() const noexcept
{
    return phase_;
}

bool VoiceStore::in_call() const noexcept
{
    return phase_ != Phase::IDLE;
}

const QString& VoiceStore::call_origin() const noexcept
{
    return call_origin_;
}

const QString& VoiceStore::call_channel() const noexcept
{
    return call_channel_;
}

bool VoiceStore::in_channel(const QString& origin, const QString& channel_id) const
{
    return in_call() && call_origin_ == origin && call_channel_ == channel_id;
}

const QList<VoiceMemberState>& VoiceStore::states(const QString& origin) const
{
    static const QList<VoiceMemberState> none;
    auto found = states_.constFind(origin);
    return found == states_.constEnd() ? none : *found;
}

bool VoiceStore::speaking(const QString& member_id) const
{
    return in_call() && speakers_.contains(member_id);
}

bool VoiceStore::muted() const noexcept
{
    return muted_;
}

bool VoiceStore::deafened() const noexcept
{
    return deafened_;
}

void VoiceStore::toggle_muted()
{
    // Like Discord: unmuting while deafened hears again too.
    if (deafened_) {
        deafened_ = false;
        muted_ = false;
        bridge_.set_voice_muted(false);
        bridge_.set_voice_deafened(false);
    } else {
        muted_ = !muted_;
        bridge_.set_voice_muted(muted_);
    }

    emit call_changed();
}

void VoiceStore::toggle_deafened()
{
    deafened_ = !deafened_;
    bridge_.set_voice_deafened(deafened_);
    emit call_changed();
}

void VoiceStore::join(const QString& origin, const QString& channel_id)
{
    if (in_channel(origin, channel_id)) {
        return;
    }

    bridge_.join_voice(origin, channel_id);
}

void VoiceStore::leave()
{
    bridge_.leave_voice();
}

float VoiceStore::level() const noexcept
{
    return level_;
}

VoiceStore::Processing VoiceStore::processing() const noexcept
{
    return processing_;
}

void VoiceStore::set_processing(const Processing& processing)
{
    processing_ = processing;
    bridge_.set_audio_processing(processing.echo_cancellation, processing.noise_suppression, processing.auto_gain);
}

void VoiceStore::restore(const QHash<QString, QString>& settings)
{
    auto on = [&](const char* key) { return settings.value(QLatin1StringView { key }) != QStringLiteral("false"); };

    processing_ = { .echo_cancellation = on("voice.echo_cancellation"),
        .noise_suppression = on("voice.noise_suppression"),
        .auto_gain = on("voice.auto_gain") };
}

void VoiceStore::connection_changed(const QString& origin, const QString& channel_id, core::VoiceConnection state, const QString& reason)
{
    switch (state) {
    case core::VoiceConnection::CONNECTING:
        phase_ = Phase::CONNECTING;
        break;
    case core::VoiceConnection::CONNECTED:
        phase_ = Phase::CONNECTED;
        break;
    case core::VoiceConnection::RECONNECTING:
        phase_ = Phase::RECONNECTING;
        break;
    case core::VoiceConnection::DISCONNECTED:
        phase_ = Phase::IDLE;
        break;
    }

    if (phase_ == Phase::IDLE) {
        call_origin_.clear();
        call_channel_.clear();
        level_ = 0;

        if (!speakers_.isEmpty()) {
            speakers_.clear();
            emit speakers_changed();
        }

        if (reason == QStringLiteral("participant_removed")) {
            emit notice(tr("You were disconnected from voice."));
        } else if (reason == QStringLiteral("duplicate_identity")) {
            emit notice(tr("You joined voice from another device."));
        } else if (reason == QStringLiteral("connection_lost")) {
            emit notice(tr("The voice connection was lost."));
        }
    } else {
        call_origin_ = origin;
        call_channel_ = channel_id;
    }

    emit call_changed();
}

void VoiceStore::failed(const QString& code, const QString& message)
{
    // A join the user replaced or left says nothing.
    if (code == QStringLiteral("cancelled")) {
        return;
    }

    if (code == QStringLiteral("voice_unavailable")) {
        emit notice(tr("This guild does not offer voice."));
    } else if (code == QStringLiteral("voice_channel_full")) {
        emit notice(tr("That voice channel is full."));
    } else if (code == QStringLiteral("missing_permission")) {
        emit notice(tr("You cannot join that channel."));
    } else if (code == QStringLiteral("voice_unsupported")) {
        emit notice(tr("Voice is not available in this build."));
    } else if (code == QStringLiteral("device_not_found")) {
        emit notice(tr("That audio device was not found."));
    } else {
        emit notice(message.isEmpty() ? tr("Voice failed.") : message);
    }
}

} // namespace binguschat::ui
