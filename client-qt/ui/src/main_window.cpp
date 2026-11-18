// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "main_window.hpp"
#include "bridge.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace binguschat::ui {

MainWindow::MainWindow(Bridge& bridge, QWidget* parent)
    : QMainWindow { parent }
    , bridge_ { bridge }
{
    setWindowTitle(tr("BingusChat"));

    // Widgets are owned by their Qt parents, which delete them with the window.
    auto* central = new QWidget { this };
    auto* layout = new QVBoxLayout { central };
    auto* row = new QHBoxLayout { };

    input_ = new QLineEdit { central };
    input_->setPlaceholderText(tr("Say something to the core"));
    send_ = new QPushButton { tr("Ping"), central };
    reply_ = new QLabel { tr("No reply yet"), central };

    row->addWidget(input_);
    row->addWidget(send_);
    layout->addLayout(row);
    layout->addWidget(reply_);
    layout->addStretch();
    setCentralWidget(central);
    resize(480, 160);

    connect(send_, &QPushButton::clicked, this, &MainWindow::send_ping);
    connect(input_, &QLineEdit::returnPressed, this, &MainWindow::send_ping);

    connect(&bridge_, &Bridge::pong, this, [this](quint64 request, const QString& text, quint64 handled) {
        reply_->setText(tr("Reply %1 (#%2): %3").arg(request).arg(handled).arg(text));
    });
}

QString MainWindow::reply_text() const
{
    return reply_->text();
}

void MainWindow::send_ping()
{
    if (bridge_.ping(input_->text()) == 0) {
        reply_->setText(tr("The core is busy; try again"));
    }
}

} // namespace binguschat::ui
