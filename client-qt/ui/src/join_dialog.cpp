// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "join_dialog.hpp"

#include "bridge.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QQmlError>
#include <QQuickItem>
#include <QQuickView>
#include <QWidget>
#include <QtMath>

#include <utility>

namespace binguschat::ui {

JoinDialog::JoinDialog(Bridge& bridge, QWidget* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , view_ { new QQuickView { &quick_engine(), nullptr } }
{
    view_->setTitle(tr("Join a Guild"));
    view_->setResizeMode(QQuickView::SizeRootObjectToView);
    view_->setColor(theme_tokens().content);
    view_->setModality(Qt::WindowModal);

    if (parent != nullptr && parent->window()->windowHandle() != nullptr) {
        view_->setTransientParent(parent->window()->windowHandle());
    }

    view_->setInitialProperties({ { QStringLiteral("dialog"), QVariant::fromValue(this) } });
    view_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("JoinWindow"));

    for (const QQmlError& error : view_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    if (QQuickItem* root = view_->rootObject()) {
        connect(root, &QQuickItem::implicitHeightChanged, this, &JoinDialog::fit, Qt::QueuedConnection);
    }

    fit();

    // A move still asked about when the window closes is refused.
    connect(view_, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            answer_move(false);
            deleteLater();
        }
    });

    connect(&bridge_, &Bridge::origin_change_requested, this, [this](quint64 request, const QString& from, const QString& to) {
        if (request != request_) {
            return;
        }

        move_request_ = request;
        moved_from_ = from;
        moved_to_ = to;
        emit changed();
    });

    connect(&bridge_, &Bridge::guild_joined, this, [this](quint64 request, const QString& origin) {
        if (request != request_) {
            return;
        }

        request_ = 0;
        emit changed();
        emit joined(origin);
        close();
    });

    connect(&bridge_, &Bridge::guild_join_failed, this, [this](quint64 request, const QString& message) {
        if (request != request_) {
            return;
        }

        request_ = 0;
        message_ = message;
        emit changed();
    });
}

JoinDialog::~JoinDialog()
{
    delete view_;
}

void JoinDialog::open()
{
    view_->show();
    view_->requestActivate();
}

void JoinDialog::set_address(const QString& address)
{
    if (address != address_) {
        address_ = address;
        emit changed();
    }
}

void JoinDialog::set_invite(const QString& invite)
{
    if (invite != invite_) {
        invite_ = invite;
        emit changed();
    }
}

void JoinDialog::submit()
{
    if (request_ != 0 || address_.trimmed().isEmpty()) {
        return;
    }

    message_.clear();
    quint64 request = bridge_.join_guild(address_, invite_);

    if (request == 0) {
        message_ = tr("Binguschat is busy. Try again.");
    }

    request_ = request;
    emit changed();
}

void JoinDialog::answer_move(bool accept)
{
    if (quint64 request = std::exchange(move_request_, 0); request != 0) {
        moved_from_.clear();
        moved_to_.clear();
        emit changed();
        bridge_.answer_origin_change(request, accept);
    }
}

void JoinDialog::close()
{
    view_->close();
}

// The window is as large as what it shows, which grows with a message.
void JoinDialog::fit()
{
    if (QQuickItem* root = view_->rootObject()) {
        QSize size { qCeil(root->implicitWidth()), qCeil(root->implicitHeight()) };
        view_->setMinimumSize(size);
        view_->setMaximumSize(size);
        view_->resize(size);
    }
}

} // namespace binguschat::ui
