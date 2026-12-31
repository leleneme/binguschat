// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "quick.hpp"

#include <QQmlError>
#include <QQuickView>
#include <QWindow>

namespace binguschat::ui {

QString SettingsDialog::sign_out_question()
{
    return qtTrId("account.log_out_binguschat_on");
}

QString SettingsDialog::sign_out_detail()
{
    return qtTrId("account.you_leave_every_guild");
}

void show_recovery_code(QObject* owner, QWindow* transient_for, const QString& code, const QString& intro)
{
    auto* view = new QQuickView { &quick_engine(), nullptr };
    view->setTitle(qtTrId("account.recovery_code"));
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
