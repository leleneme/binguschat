// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QFrame>

namespace binguschat::ui {

class AvatarStore;
class AvatarWidget;

// A message shown away from its channel (a search result, a pin): who wrote it, where and when,
// and its text, with `terms` in bold. Clicking it says so.
class MessageCard : public QFrame {
    Q_OBJECT

public:
    MessageCard(const FoundMessage& message, const GuildStatePtr& state, const QStringList& terms, AvatarStore& avatars, QWidget* parent);

    [[nodiscard]] const QString& channel_id() const noexcept;

signals:
    void clicked();

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void refresh_avatar();

    AvatarStore& avatars_;
    AvatarWidget* avatar_ = nullptr;
    QString channel_id_;
    QString key_;
    QString name_;
    QString issuer_;
    QString avatar_url_;
    bool hovered_ = false;
};

} // namespace binguschat::ui
