// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "quick.hpp"

#include <QMessageBox>
#include <QPushButton>
#include <QQmlError>
#include <QQuickView>
#include <QWindow>

namespace binguschat::ui {

QString SettingsDialog::sign_out_question()
{
    return tr("Log out of Binguschat on this device?");
}

QString SettingsDialog::sign_out_detail()
{
    return tr("You leave every guild on this device too. Your guilds keep your membership: sign in and "
              "join them again to come back. Unsent messages and drafts on this device are deleted.");
}

bool ask_to_sign_out(QWidget* parent)
{
    Child box { new QMessageBox { QMessageBox::Question, SettingsDialog::tr("Log Out"), SettingsDialog::sign_out_question(), QMessageBox::Cancel, parent } };
    box->setObjectName("confirm_sign_out");
    box->setInformativeText(SettingsDialog::sign_out_detail());

    QPushButton* confirm = box->addButton(SettingsDialog::tr("Log Out"), QMessageBox::DestructiveRole);
    confirm->setObjectName("confirm_sign_out_button");
    box->setDefaultButton(QMessageBox::Cancel);

    return box.exec() && box->clickedButton() == confirm;
}

void show_recovery_code(QObject* owner, QWindow* transient_for, const QString& code, const QString& intro)
{
    auto* view = new QQuickView { &quick_engine(), nullptr };
    view->setTitle(SettingsDialog::tr("Recovery Code"));
    view->setFlag(Qt::Dialog);
    view->setResizeMode(QQuickView::SizeViewToRootObject);
    view->setColor(theme_tokens().content);
    view->setModality(Qt::WindowModal);
    view->setTransientParent(transient_for);

    view->setInitialProperties({ { QStringLiteral("code"), code }, { QStringLiteral("intro"), intro } });
    view->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("RecoveryCode"));

    for (const QQmlError& error : view->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    QObject::connect(owner, &QObject::destroyed, view, &QObject::deleteLater);

    QObject::connect(view, &QWindow::visibleChanged, view, [view](bool visible) {
        if (!visible) {
            view->deleteLater();
        }
    });

    view->show();
}

} // namespace binguschat::ui
