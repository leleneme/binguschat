// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"
#include "main_window.hpp"
#include "style.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QTest>

using binguschat::ui::Bridge;
using binguschat::ui::MainWindow;

class MainWindowTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Run the window under the same style as the application.
        binguschat::ui::install_style(*qApp);
        QVERIFY(QApplication::style()->inherits("PhantomStyle"));
    }

    void typing_and_pressing_ping_shows_the_reply()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        auto* input = window.findChild<QLineEdit*>();
        auto* send = window.findChild<QPushButton*>();
        QVERIFY(input != nullptr && send != nullptr);

        QTest::keyClicks(input, QStringLiteral("hi"));
        QTest::mouseClick(send, Qt::LeftButton);

        QTRY_VERIFY_WITH_TIMEOUT(window.reply_text().endsWith(QStringLiteral(": hi")), 5000);
    }
};

QTEST_MAIN(MainWindowTests)
#include "main_window_tests.moc"
