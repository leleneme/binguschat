// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QObject>
#include <QtQmlIntegration>

class QQuickView;
class QWindow;

namespace binguschat::ui {

class Bridge;

// Joining a guild, in a window of its own: its address, and an invite code when the guild needs one.
// If the guild says its address is another one, the user is asked before continuing there. It closes
// once joined, and deletes itself when closed.
class JoinDialog : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the main window")

    Q_PROPERTY(QString address READ address WRITE set_address NOTIFY changed)
    Q_PROPERTY(QString invite READ invite WRITE set_invite NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

    // Why joining failed; it may hold the guild's own words.
    Q_PROPERTY(QString message READ message NOTIFY changed)

    // While the guild's move is asked about: the address it had and the one it says it has now.
    Q_PROPERTY(QString moved_from READ moved_from NOTIFY changed)
    Q_PROPERTY(QString moved_to READ moved_to NOTIFY changed)

public:
    explicit JoinDialog(Bridge& bridge, QWindow* parent = nullptr);
    ~JoinDialog() override;

    void open();

    [[nodiscard]] QString address() const { return address_; }
    void set_address(const QString& address);
    [[nodiscard]] QString invite() const { return invite_; }
    void set_invite(const QString& invite);
    [[nodiscard]] bool busy() const noexcept { return request_ != 0; }
    [[nodiscard]] QString message() const { return message_; }
    [[nodiscard]] QString moved_from() const { return moved_from_; }
    [[nodiscard]] QString moved_to() const { return moved_to_; }

    Q_INVOKABLE void submit();
    Q_INVOKABLE void answer_move(bool accept);
    Q_INVOKABLE void close();

signals:
    void changed();
    void joined(const QString& origin);

private:
    void fit();

    Bridge& bridge_;
    QQuickView* view_;
    quint64 request_ = 0;
    quint64 move_request_ = 0;
    QString address_;
    QString invite_;
    QString message_;
    QString moved_from_;
    QString moved_to_;
};

} // namespace binguschat::ui
