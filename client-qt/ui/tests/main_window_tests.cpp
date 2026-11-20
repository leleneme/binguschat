// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"
#include "build_config.hpp"
#include "debug_window.hpp"
#include "login_page.hpp"
#include "main_window.hpp"
#include "style.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QTableView>
#include <QTest>
#include <QToolButton>

using binguschat::ui::Bridge;
using binguschat::ui::LoginPage;
using binguschat::ui::MainWindow;

namespace {

binguschat::core::Config debug_config()
{
    binguschat::core::Config config;
    config.debug_capture = true;
    return config;
}

} // namespace

class MainWindowTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Run the window under the same style as the application.
        binguschat::ui::install_style(*qApp);
        QVERIFY(QApplication::style()->inherits("PhantomStyle"));
    }

    void with_no_account_the_login_page_shows()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        QTRY_VERIFY_WITH_TIMEOUT(window.showing_login(), 5000);
        QVERIFY(window.account_text().isEmpty());
    }

    void signing_in_needs_a_login_and_a_password()
    {
        Bridge bridge;
        LoginPage page { bridge };
        page.show();

        auto* login = page.findChild<QLineEdit*>("login");
        auto* password = page.findChild<QLineEdit*>("password");
        auto* submit = page.findChild<QPushButton*>("submit");
        QVERIFY(login != nullptr && password != nullptr && submit != nullptr);
        QVERIFY(password->echoMode() == QLineEdit::Password);

        QVERIFY(!submit->isEnabled());
        QTest::keyClicks(login, QStringLiteral("marcos"));
        QVERIFY(!submit->isEnabled());
        QTest::keyClicks(password, QStringLiteral("secret"));
        QVERIFY(submit->isEnabled());

        // Blank space is not a login.
        login->setText(QStringLiteral("   "));
        QVERIFY(!submit->isEnabled());
    }

    void the_identity_provider_is_the_build_default_under_advanced()
    {
        Bridge bridge;
        LoginPage page { bridge };
        page.show();

        auto* advanced = page.findChild<QToolButton*>("advanced");
        auto* issuer = page.findChild<QLineEdit*>("issuer");
        QVERIFY(advanced != nullptr && issuer != nullptr);

        QVERIFY(!issuer->isVisible());
        QCOMPARE(page.issuer(), QString::fromUtf8(binguschat::ui::DEFAULT_ID_SERVER));

        QTest::mouseClick(advanced, Qt::LeftButton);
        QVERIFY(issuer->isVisible());

        issuer->setText(QStringLiteral("  id.example.org  "));
        QCOMPARE(page.issuer(), QStringLiteral("id.example.org"));

        // Clearing it goes back to the default.
        issuer->clear();
        QCOMPARE(page.issuer(), QString::fromUtf8(binguschat::ui::DEFAULT_ID_SERVER));

        QTest::mouseClick(advanced, Qt::LeftButton);
        QVERIFY(!issuer->isVisible());
    }

    void a_failed_sign_in_says_why_and_lets_the_user_try_again()
    {
        Bridge bridge;
        LoginPage page { bridge };
        page.show();

        auto* login = page.findChild<QLineEdit*>("login");
        auto* password = page.findChild<QLineEdit*>("password");
        auto* issuer = page.findChild<QLineEdit*>("issuer");
        auto* submit = page.findChild<QPushButton*>("submit");

        // Nothing listens on port 1: the connection is refused at once.
        issuer->setText(QStringLiteral("https://127.0.0.1:1"));
        QTest::keyClicks(login, QStringLiteral("marcos"));
        QTest::keyClicks(password, QStringLiteral("secret"));
        QTest::keyClick(password, Qt::Key_Return);

        QVERIFY(!submit->isEnabled());
        QVERIFY(!login->isEnabled());

        QTRY_VERIFY_WITH_TIMEOUT(!page.message().isEmpty(), 10000);
        QVERIFY(page.message().contains(QStringLiteral("Could not reach")));
        QVERIFY(login->isEnabled());
        QVERIFY(submit->isEnabled());
        QCOMPARE(password->text(), QStringLiteral("secret"));
    }

    void an_invalid_identity_provider_address_is_explained()
    {
        Bridge bridge;
        LoginPage page { bridge };
        page.show();

        page.findChild<QLineEdit*>("issuer")->setText(QStringLiteral("not an address"));
        QTest::keyClicks(page.findChild<QLineEdit*>("login"), QStringLiteral("marcos"));
        QTest::keyClicks(page.findChild<QLineEdit*>("password"), QStringLiteral("secret"));
        QTest::mouseClick(page.findChild<QPushButton*>("submit"), Qt::LeftButton);

        QTRY_VERIFY_WITH_TIMEOUT(page.message().contains(QStringLiteral("not valid")), 5000);
    }

    void f12_shows_and_hides_the_debug_window()
    {
        Bridge bridge { debug_config() };
        MainWindow window { bridge };
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        auto* debug = window.debug_window();
        QVERIFY(debug != nullptr);
        QVERIFY(debug->isWindow());
        QVERIFY(!debug->isVisible());

        QTest::keyClick(&window, Qt::Key_F12);
        QTRY_VERIFY(debug->isVisible());

        QTest::keyClick(debug, Qt::Key_F12);
        QTRY_VERIFY(!debug->isVisible());
    }

    void the_debug_window_lists_commands_and_events_and_shows_their_details()
    {
        Bridge bridge { debug_config() };
        binguschat::ui::DebugWindow debug { bridge };
        debug.show();

        // Nothing listens on port 1: the sign-in fails at once.
        QVERIFY(bridge.sign_in(QStringLiteral("https://127.0.0.1:1"), QStringLiteral("marcos"), QStringLiteral("secret")) != 0);

        auto* core = debug.core();
        QTRY_VERIFY_WITH_TIMEOUT(core->model().rowCount() >= 3, 10000);

        // Restored, the SignIn command, and the failure that answers it.
        const auto& model = core->model();
        QCOMPARE(model.data(model.index(0, binguschat::ui::DebugModel::SUMMARY)).toString(), QStringLiteral("Restored"));
        QCOMPARE(model.data(model.index(0, binguschat::ui::DebugModel::DIRECTION)).toString(), QStringLiteral("←"));
        QVERIFY(model.data(model.index(1, binguschat::ui::DebugModel::SUMMARY)).toString().startsWith(QStringLiteral("SignIn #")));
        QCOMPARE(model.data(model.index(1, binguschat::ui::DebugModel::DIRECTION)).toString(), QStringLiteral("→"));

        // The network tab has the request and its failure.
        QTRY_VERIFY_WITH_TIMEOUT(debug.network()->model().rowCount() >= 2, 10000);

        // Clicking a row opens the details: metadata, then the raw data, password redacted.
        QVERIFY(!core->details_shown());
        auto* view = core->view();
        view->selectRow(1);
        QVERIFY(core->details_shown());
        QVERIFY(core->details_fields().contains(QStringLiteral("Direction: Sent")));
        QVERIFY(core->details_raw().contains(QStringLiteral("\"password\": \"<redacted>\"")));
        QVERIFY(!core->details_raw().contains(QStringLiteral("secret")));

        view->selectRow(2);
        QVERIFY(core->details_fields().filter(QStringLiteral("In reply to: #")).size() == 1);
    }

    void the_account_shown_follows_updates_from_the_id_server()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        // As restored from the database, then as the ID server answers at startup.
        emit bridge.restored(true, QStringLiteral("marcos"), QStringLiteral("Old name"));
        QCOMPARE(window.account_text(), QStringLiteral("Signed in as Old name (@marcos)"));

        emit bridge.account_updated(QStringLiteral("marcos"), QStringLiteral("New name"));
        QCOMPARE(window.account_text(), QStringLiteral("Signed in as New name (@marcos)"));
    }
};

QTEST_MAIN(MainWindowTests)
#include "main_window_tests.moc"
