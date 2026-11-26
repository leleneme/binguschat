// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace binguschat::ui {

QWidget* SettingsDialog::build_devices_page()
{
    auto* content = new QWidget { this };

    sessions_ = new QTreeWidget { content };
    sessions_->setObjectName("sessions");
    sessions_->setRootIsDecorated(false);
    sessions_->setHeaderLabels({ tr("Device"), tr("Signed In"), tr("Last Active"), tr("Expires") });
    sessions_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    sessions_->setMinimumHeight(200);

    sessions_status_ = muted_label({ }, content);
    sessions_status_->setObjectName("sessions_status");
    sessions_status_->hide();

    end_session_ = new QPushButton { tr("Log Out Device"), content };
    end_session_->setObjectName("end_session");
    end_session_->setEnabled(false);

    auto* refresh = new QPushButton { tr("Refresh"), content };
    auto* everywhere = new QPushButton { tr("Log Out Everywhere…"), content };
    everywhere->setObjectName("sign_out_everywhere");

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(end_session_);
    buttons->addWidget(refresh);
    buttons->addStretch();
    buttons->addWidget(everywhere);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(muted_label(tr("Where your account is signed in. Log out any device you do not recognize, then change your password."),
        content));
    layout->addWidget(sessions_);
    layout->addWidget(sessions_status_);
    layout->addLayout(buttons);

    connect(sessions_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
        end_session_->setEnabled(current != nullptr && end_request_ == 0);
    });

    connect(end_session_, &QPushButton::clicked, this, [this] {
        QTreeWidgetItem* item = sessions_->currentItem();

        if (item == nullptr || end_request_ != 0) {
            return;
        }

        // Ending this device's own session is the same as Log Out.
        if (item->data(0, SESSION_ROLE + 1).toBool()) {
            confirm_sign_out();
            return;
        }

        end_request_ = bridge_.revoke_session(item->data(0, SESSION_ROLE).toString());
        end_session_->setEnabled(false);
    });

    connect(refresh, &QPushButton::clicked, this, &SettingsDialog::load_sessions);
    connect(everywhere, &QPushButton::clicked, this, &SettingsDialog::sign_out_everywhere);

    return titled_page(tr("Devices"), content, this);
}

void SettingsDialog::load_sessions()
{
    sessions_status_->hide();
    sessions_request_ = bridge_.list_sessions();
}

void SettingsDialog::show_sessions(const QList<IdSessionRow>& sessions)
{
    sessions_->clear();

    for (const IdSessionRow& session : sessions) {
        QString name = session.current ? tr("This device") : tr("Device %1").arg(session.id.left(8));
        auto* item = new QTreeWidgetItem { sessions_,
            { name, date_text(session.created_at), date_text(session.last_activity_at), date_text(session.expires_at) } };
        item->setData(0, SESSION_ROLE, session.id);
        item->setData(0, SESSION_ROLE + 1, session.current);

        if (session.current) {
            QFont font = item->font(0);
            font = bold_font(font);
            item->setFont(0, font);
        }
    }

    for (int column = 1; column < sessions_->columnCount(); ++column) {
        sessions_->resizeColumnToContents(column);
    }

    end_session_->setEnabled(false);
}

void SettingsDialog::sign_out_everywhere()
{
    Child form { new AccountForm { bridge_, tr("Log Out Everywhere"), tr("Every device signed in to your account is logged out, this one included."), this } };
    QLineEdit* password = form->add_field(tr("Current password"), true);

    form->set_submit(tr("Log Out Everywhere"), { }, [&] { return bridge_.sign_out_everywhere(password->text()); });
    form.exec();
}

} // namespace binguschat::ui
