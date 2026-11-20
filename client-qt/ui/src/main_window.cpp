// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "main_window.hpp"

#include "bridge.hpp"
#include "debug_window.hpp"
#include "login_page.hpp"

#include <QLabel>
#include <QShortcut>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace binguschat::ui {

MainWindow::MainWindow(Bridge& bridge, QWidget* parent)
    : QMainWindow { parent }
    , bridge_ { bridge }
{
    setWindowTitle(tr("Binguschat"));

    // Widgets are owned by their Qt parents, which delete them with the window.
    pages_ = new QStackedWidget { this };

    starting_ = new QWidget { pages_ };
    login_ = new LoginPage { bridge_, pages_ };

    signed_in_ = new QWidget { pages_ };
    account_ = new QLabel { signed_in_ };
    account_->setTextFormat(Qt::PlainText);
    account_->setAlignment(Qt::AlignCenter);

    auto* signed_in_layout = new QVBoxLayout { signed_in_ };
    signed_in_layout->addWidget(account_);

    pages_->addWidget(starting_);
    pages_->addWidget(login_);
    pages_->addWidget(signed_in_);
    setCentralWidget(pages_);
    resize(960, 640);

    connect(&bridge_, &Bridge::restored, this, [this](bool signed_in, const QString& username, const QString& display_name) {
        if (signed_in) {
            show_signed_in(username, display_name);
        } else {
            show_login({ });
        }
    });

    connect(&bridge_, &Bridge::signed_in, this, [this](quint64, const QString& username, const QString& display_name) {
        show_signed_in(username, display_name);
    });

    // Names change on the ID server; the restored ones are only what was saved last time.
    connect(&bridge_, &Bridge::account_updated, this, [this](const QString& username, const QString& display_name) {
        set_account(username, display_name);
    });

    connect(&bridge_, &Bridge::signed_out, this, &MainWindow::show_login);

    // A separate top-level window, deleted with this one. The shortcut works from either window.
    debug_ = new DebugWindow { bridge_, this };
    auto* toggle_debug = new QShortcut { QKeySequence { Qt::Key_F12 }, this };
    toggle_debug->setContext(Qt::ApplicationShortcut);
    connect(toggle_debug, &QShortcut::activated, debug_, &DebugWindow::toggle);
}

DebugWindow* MainWindow::debug_window() const noexcept
{
    return debug_;
}

bool MainWindow::showing_login() const
{
    return pages_->currentWidget() == login_;
}

QString MainWindow::account_text() const
{
    return pages_->currentWidget() == signed_in_ ? account_->text() : QString { };
}

void MainWindow::show_login(const QString& message)
{
    login_->show_message(message);
    pages_->setCurrentWidget(login_);
    login_->setFocus();
}

void MainWindow::show_signed_in(const QString& username, const QString& display_name)
{
    set_account(username, display_name);
    pages_->setCurrentWidget(signed_in_);
}

void MainWindow::set_account(const QString& username, const QString& display_name)
{
    account_->setText(tr("Signed in as %1 (@%2)").arg(display_name, username));
}

} // namespace binguschat::ui
