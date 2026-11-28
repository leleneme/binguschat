// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

namespace binguschat::ui {

// The voice call and who is in the voice channels of the guilds, kept from the bridge's signals.
// Views read it and listen for changes.
class VoiceStore : public QObject {
    Q_OBJECT

public:
    enum class Phase {
        IDLE,
        CONNECTING,
        CONNECTED,
        RECONNECTING,
    };

    struct Processing {
        bool echo_cancellation = true;
        bool noise_suppression = true;
        bool auto_gain = true;
    };

    explicit VoiceStore(Bridge& bridge, QObject* parent = nullptr);

    [[nodiscard]] Phase phase() const noexcept;
    [[nodiscard]] bool in_call() const noexcept;

    // The call's guild and channel; empty while idle.
    [[nodiscard]] const QString& call_origin() const noexcept;
    [[nodiscard]] const QString& call_channel() const noexcept;

    // Whether the user is in this channel's call, or joining it.
    [[nodiscard]] bool in_channel(const QString& origin, const QString& channel_id) const;

    // The members of a guild's voice channels; empty for guilds that are not active.
    [[nodiscard]] const QList<VoiceMemberState>& states(const QString& origin) const;

    // Speaking now; only known while the user is in the call.
    [[nodiscard]] bool speaking(const QString& member_id) const;

    // Muting and deafening stay as the user set them between calls. Deafening mutes too.
    [[nodiscard]] bool muted() const noexcept;
    [[nodiscard]] bool deafened() const noexcept;
    void toggle_muted();
    void toggle_deafened();

    void join(const QString& origin, const QString& channel_id);
    void leave();

    [[nodiscard]] float level() const noexcept;

    [[nodiscard]] Processing processing() const noexcept;
    void set_processing(const Processing& processing);

    // Reads the saved processing choices.
    void restore(const QHash<QString, QString>& settings);

signals:
    void call_changed();
    void states_changed(const QString& origin);
    void speakers_changed();
    void level_changed(float level);

    // Ready to show in the status bar.
    void notice(const QString& message);

private:
    void connection_changed(const QString& origin, const QString& channel_id, core::VoiceConnection state, const QString& reason);
    void failed(const QString& code, const QString& message);

    Bridge& bridge_;
    Phase phase_ = Phase::IDLE;
    QString call_origin_;
    QString call_channel_;
    bool muted_ = false;
    bool deafened_ = false;
    float level_ = 0;
    QSet<QString> speakers_;
    QHash<QString, QList<VoiceMemberState>> states_;
    Processing processing_;
};

} // namespace binguschat::ui
