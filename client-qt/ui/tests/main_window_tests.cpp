// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"
#include "build_config.hpp"
#include "client_page.hpp"
#include "avatar.hpp"
#include "avatar_cropper.hpp"
#include "composer.hpp"
#include "debug_window.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "join_dialog.hpp"
#include "login_page.hpp"
#include "main_window.hpp"
#include "notifications.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "settings_dialog.hpp"
#include "style.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QWindow>
#include <QPushButton>
#include <QStyle>
#include <QTableView>
#include <QTreeView>
#include <QListView>
#include <QCompleter>
#include <QAction>
#include <QDialogButtonBox>
#include <QFile>
#include <QFontInfo>
#include <QCheckBox>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTimer>
#include <QScrollBar>
#include <QWheelEvent>
#include <QSignalSpy>
#include <QSlider>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

using binguschat::ui::Bridge;
using binguschat::ui::ClientPage;
using binguschat::ui::LoginPage;
using binguschat::ui::GuildEntry;
using binguschat::ui::GuildRail;
using binguschat::ui::GuildStore;
using binguschat::ui::MainWindow;
using binguschat::ui::MessageRow;

namespace {

binguschat::core::Config debug_config()
{
    binguschat::core::Config config;
    config.debug_capture = true;
    return config;
}

binguschat::ui::GuildStatePtr fake_state(const QString& origin, bool cached = false)
{
    using namespace binguschat::core;

    auto member = [](std::string id, std::string name, std::vector<std::string> roles) {
        return Member { .id = std::move(id), .issuer = "i", .subject = "s", .username = name, .display_name = name, .bio = std::nullopt,
            .avatar = std::nullopt, .profile_version = 1, .joined_at = std::nullopt, .is_owner = false, .role_ids = std::move(roles) };
    };

    // #general lets the user write; #random does not.
    auto channel = [](std::string id, std::string name, int position, bool send) {
        return Channel { .id = std::move(id), .name = std::move(name), .topic = std::nullopt, .position = position, .slowmode_seconds = 0,
            .permissions = { .view_channel = true, .read_history = true, .send_messages = send, .manage_messages = false }, .overrides = { } };
    };

    auto role = [](std::string id, std::string name, int position, bool everyone) {
        return Role { .id = std::move(id), .name = std::move(name), .color = 0, .position = position, .is_everyone = everyone, .permissions = { } };
    };

    auto state = std::make_shared<GuildState>(GuildState {
        .origin = origin.toStdString(),
        .guild_id = "10000000-0000-4000-8000-000000000001",
        .name = "Rômulo's Place",
        .membership_mode = "open",
        .owner_member_id = std::nullopt,
        .self = member("m1", "Lena", { }),
        .permissions = { },
        .top_role_position = 0,
        .channels = { channel("c1", "general", 0, true), channel("c2", "random", 1, false) },
        .roles = { role("r2", "Mods", 2, false), role("r0", "@everyone", 0, true) },
        .members = { member("m1", "Lena", { }), member("m2", "Henrique", { "r2" }), member("m3", "Emily", { }) },
        .members_complete = true,
        .cursor = "1",
        .cached = cached,
    });

    return state;
}

using namespace std::chrono_literals;

// Noon (UTC) on 19 November 2026, plus `offset`: days apart stay apart in every time zone.
binguschat::core::WallTime at(std::chrono::minutes offset)
{
    using namespace std::chrono;
    return time_point_cast<milliseconds>(sys_days { 2026y / November / 19 } + 12h + offset);
}

binguschat::core::Message message(std::string id, std::string author, std::string content, std::chrono::minutes offset)
{
    return binguschat::core::Message { .id = id, .channel_id = "c1", .author_member_id = std::move(author), .client_message_id = "",
        .content = std::move(content), .revision = 1, .cursor = id, .created_at = at(offset), .edited_at = std::nullopt, .deleted = false,
        .attachments = { }, .mentions = { } };
}

std::shared_ptr<binguschat::core::ChannelMessages> channel_messages(const QString& origin, std::vector<binguschat::core::Message> messages, bool has_older)
{
    return std::make_shared<binguschat::core::ChannelMessages>(binguschat::core::ChannelMessages {
        .origin = origin.toStdString(), .channel_id = "c1", .messages = std::move(messages), .has_older = has_older, .cached = false, .pending = { } });
}

// Records what would be shown on the desktop.
class FakeNotifier : public binguschat::ui::Notifier {
public:
    using Notifier::Notifier;

    [[nodiscard]] bool available() const override
    {
        return true;
    }

    void show(const QString& key, const binguschat::ui::DesktopNotification& notification) override
    {
        shown.push_back({ key, notification });
    }

    void close(const QString& key) override
    {
        closed.push_back(key);
    }

    void click(const QString& key)
    {
        emit activated(key);
    }

    QList<QPair<QString, binguschat::ui::DesktopNotification>> shown;
    QStringList closed;
};

binguschat::ui::IncomingMessage incoming(const char* channel, const char* author, const char* content, QStringList mentions = { })
{
    return { .id = QStringLiteral("x"), .channel_id = QString::fromLatin1(channel), .author_member_id = QString::fromLatin1(author),
        .content = QString::fromUtf8(content), .mentions = std::move(mentions), .attachments = { } };
}

// The core's own startup event, which says no account is signed in. Tests that act out a signed-in
// account wait for it first, so it cannot arrive later and sign them out.
void wait_for_core(Bridge& bridge)
{
    QSignalSpy restored { &bridge, &Bridge::restored };
    QVERIFY(restored.wait(5000));
}

binguschat::ui::AccountInfo account(const char* username, const char* display_name)
{
    return binguschat::ui::AccountInfo { .id = QStringLiteral("u-") + QString::fromLatin1(username),
        .issuer = QStringLiteral("https://id.example.org"),
        .username = QString::fromLatin1(username),
        .display_name = QString::fromLatin1(display_name),
        .bio = { },
        .email = QString::fromLatin1(username) + QStringLiteral("@example.com"),
        .email_verified = true,
        .activation_pending = false,
        .profile_version = 1,
        .avatar_file = { } };
}

QList<MessageRow> rows_of(const binguschat::ui::MessageModel& model)
{
    QList<MessageRow> rows;

    for (int row = 0; row < model.rowCount(); ++row) {
        rows.push_back(model.row(row));
    }

    return rows;
}

} // namespace

class MainWindowTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Run the window under the same style as the application.
        binguschat::ui::install_style(*qApp);
        QVERIFY(qApp->styleSheet().contains(QStringLiteral("QTabBar#tabs")));
        QVERIFY(!qApp->styleSheet().contains(u'@'));

        // Dialog buttons are text only.
        QDialogButtonBox buttons { QDialogButtonBox::Ok | QDialogButtonBox::Cancel };
        QVERIFY(buttons.button(QDialogButtonBox::Ok)->icon().isNull());
    }

    void the_application_uses_the_bundled_adwaita_fonts()
    {
        for (const char* file : { ":/fonts/sans/AdwaitaSans-Regular.ttf", ":/fonts/mono/AdwaitaMono-Regular.ttf" }) {
            QVERIFY2(QFile::exists(QString::fromLatin1(file)), file);
        }

        QCOMPARE(QFontInfo { QApplication::font() }.family(), QStringLiteral("Adwaita Sans"));
        QCOMPARE(QFontInfo { QApplication::font() }.pixelSize(), 14);
        QCOMPARE(QFontInfo { binguschat::ui::monospace_font() }.family(), QStringLiteral("Adwaita Mono"));
        QVERIFY(QFontInfo { binguschat::ui::monospace_font() }.fixedPitch());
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

        // Closed, the log records nothing, like a browser's console.
        bridge.ping(QStringLiteral("unseen"));
        QSignalSpy pongs { &bridge, &Bridge::pong };
        QVERIFY(pongs.wait(5000));
        QVERIFY(bridge.debug_records(0).empty());

        QTest::keyClick(&window, Qt::Key_F12);
        QTRY_VERIFY(debug->isVisible());

        // Open, it does.
        bridge.ping(QStringLiteral("seen"));
        QVERIFY(pongs.wait(5000));
        QTRY_VERIFY(!bridge.debug_records(0).empty());

        // Closed again: the core lets go of what it recorded, and so does the window.
        QTest::keyClick(debug, Qt::Key_F12);
        QTRY_VERIFY(!debug->isVisible());
        QVERIFY(bridge.debug_records(0).empty());
        QCOMPARE(debug->core()->findChild<QTableView*>()->model()->rowCount(), 0);
    }

    void the_debug_window_lists_commands_and_events_and_shows_their_details()
    {
        Bridge bridge { debug_config() };
        binguschat::ui::DebugWindow debug { bridge };
        debug.show();

        // Nothing listens on port 1: the sign-in fails at once.
        QVERIFY(bridge.sign_in(QStringLiteral("https://127.0.0.1:1"), QStringLiteral("marcos"), QStringLiteral("secret")) != 0);

        auto* core = debug.core();
        QTRY_VERIFY_WITH_TIMEOUT(core->model().rowCount() >= 2, 10000);

        // The SignIn command and the failure that answers it; not Restored, which came before the
        // window opened.
        const auto& model = core->model();
        QVERIFY(model.data(model.index(0, binguschat::ui::DebugModel::SUMMARY)).toString().startsWith(QStringLiteral("SignIn #")));
        QCOMPARE(model.data(model.index(0, binguschat::ui::DebugModel::DIRECTION)).toString(), QStringLiteral("→"));
        QVERIFY(model.data(model.index(1, binguschat::ui::DebugModel::SUMMARY)).toString().startsWith(QStringLiteral("SignInFailed")));
        QCOMPARE(model.data(model.index(1, binguschat::ui::DebugModel::DIRECTION)).toString(), QStringLiteral("←"));

        // The network tab has the request and its failure.
        QTRY_VERIFY_WITH_TIMEOUT(debug.network()->model().rowCount() >= 2, 10000);

        // Clicking a row opens the details: metadata, then the raw data, password redacted.
        QVERIFY(!core->details_shown());
        auto* view = core->view();
        view->selectRow(0);
        QVERIFY(core->details_shown());
        QVERIFY(core->details_fields().contains(QStringLiteral("Direction: Sent")));
        QVERIFY(core->details_raw().contains(QStringLiteral("\"password\": \"<redacted>\"")));
        QVERIFY(!core->details_raw().contains(QStringLiteral("secret")));

        view->selectRow(1);
        QVERIFY(core->details_fields().filter(QStringLiteral("In reply to: #")).size() == 1);
    }

    void the_account_shown_follows_updates_from_the_id_server()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        // As restored from the database, then as the ID server answers at startup.
        emit bridge.account_changed(account("marcos", "Old name"));
        emit bridge.restored(true, QStringLiteral("marcos"), QStringLiteral("Old name"));
        QCOMPARE(window.account_text(), QStringLiteral("Old name (@marcos)"));

        auto* bar = window.client()->findChild<QWidget*>("account_bar");
        QVERIFY(bar->isVisible());

        emit bridge.account_changed(account("marcos", "New name"));
        QCOMPARE(window.account_text(), QStringLiteral("New name (@marcos)"));

        // No picture yet: initials. Once the avatar is downloaded, the picture.
        auto* avatar = window.client()->findChild<binguschat::ui::AvatarWidget*>("account_avatar");
        QVERIFY(!avatar->has_picture());

        QTemporaryDir dir;
        QString file = dir.filePath(QStringLiteral("avatar.png"));
        QImage picture { 64, 64, QImage::Format_RGB32 };
        picture.fill(Qt::darkCyan);
        QVERIFY(picture.save(file));

        auto with_picture = account("marcos", "New name");
        with_picture.avatar_file = file;
        emit bridge.account_changed(with_picture);
        QVERIFY(avatar->has_picture());
    }

    void settings_show_the_account_and_explain_refusals()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();
        wait_for_core(bridge);

        emit bridge.account_changed(account("emily", "Emily"));
        emit bridge.restored(true, QStringLiteral("emily"), QStringLiteral("Emily"));

        // The gear beside the account opens the settings at My Account.
        QTest::mouseClick(window.client()->findChild<QToolButton*>("open_settings"), Qt::LeftButton);
        QPointer<binguschat::ui::SettingsDialog> settings = window.settings();
        QVERIFY(settings);
        QTRY_VERIFY(settings->isVisible());
        QCOMPARE(settings->page(), binguschat::ui::SettingsDialog::Page::ACCOUNT);

        // The email is masked until asked for.
        auto* email = settings->findChild<QLabel*>("email_value");
        QCOMPARE(email->text(), QStringLiteral("e\u2022\u2022\u2022\u2022@example.com"));
        QTest::mouseClick(settings->findChild<QPushButton*>("reveal_email"), Qt::LeftButton);
        QCOMPARE(email->text(), QStringLiteral("emily@example.com"));

        // The profile saves only once something changed. This bridge has no account, so the core
        // refuses, and the page says why.
        settings->show_page(binguschat::ui::SettingsDialog::Page::PROFILE);
        auto* save = settings->findChild<QPushButton*>("save_profile");
        auto* bio = settings->findChild<QPlainTextEdit*>("bio");
        QVERIFY(!save->isEnabled());

        bio->setPlainText(QStringLiteral("Plays the cello"));
        QVERIFY(save->isEnabled());
        save->click();

        auto* status = settings->findChild<QLabel*>("profile_status");
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("You are not signed in."), 5000);
        QVERIFY(save->isEnabled());

        // A newer account from the ID server leaves what the user is typing alone.
        emit bridge.account_changed(account("emily", "Emily R."));
        QCOMPARE(bio->toPlainText(), QStringLiteral("Plays the cello"));
        QCOMPARE(settings->findChild<QLineEdit*>("display_name")->text(), QStringLiteral("Emily"));

        // Forms that need the password stay open and say why they were refused.
        binguschat::ui::AccountForm form { bridge, QStringLiteral("Change Your Username"), { }, settings };
        QLineEdit* username = form.add_field(QStringLiteral("Username"), false, QStringLiteral("emily"));
        QLineEdit* password = form.add_field(QStringLiteral("Password"), true);
        form.set_submit(
            QStringLiteral("Change"), [&] { return username->text().isEmpty() ? QStringLiteral("Needs a name.") : QString { }; },
            [&] { return bridge.change_username(username->text(), password->text()); });
        form.show();

        username->clear();
        QTest::mouseClick(form.findChild<QPushButton*>("form_submit"), Qt::LeftButton);
        QCOMPARE(form.error(), QStringLiteral("Needs a name."));

        username->setText(QStringLiteral("emily_r"));
        QTest::mouseClick(form.findChild<QPushButton*>("form_submit"), Qt::LeftButton);
        QTRY_COMPARE_WITH_TIMEOUT(form.error(), QStringLiteral("You are not signed in."), 5000);
        QVERIFY(form.isVisible());
    }

    void logging_out_from_settings_asks_first_then_leaves_every_guild()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();
        wait_for_core(bridge);

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));
        QCOMPARE(window.guilds().origins().size(), 1);

        window.open_settings();
        QPointer<binguschat::ui::SettingsDialog> settings = window.settings();
        QVERIFY(settings);

        auto* sections = settings->findChild<QListWidget*>("sections");
        auto log_out = sections->findItems(QStringLiteral("Log Out"), Qt::MatchExactly);
        QCOMPARE(log_out.size(), 1);

        // Cancelling changes nothing.
        QTimer::singleShot(0, [] { QTest::keyClick(QApplication::activeModalWidget(), Qt::Key_Escape); });
        sections->setCurrentItem(log_out.front());
        QVERIFY(!window.showing_login());
        QCOMPARE(settings->page(), binguschat::ui::SettingsDialog::Page::ACCOUNT);

        // Confirming signs out: even offline, the window goes back to the login page at once,
        // without a reason (the user chose it), and every guild is gone.
        QTimer::singleShot(0, [] {
            QTest::mouseClick(QApplication::activeModalWidget()->findChild<QPushButton*>("confirm_sign_out_button"), Qt::LeftButton);
        });
        sections->setCurrentItem(log_out.front());

        QTRY_VERIFY_WITH_TIMEOUT(window.showing_login(), 5000);
        QVERIFY(window.guilds().origins().isEmpty());
        QVERIFY(window.client()->rail()->current_origin().isEmpty());
        QTRY_VERIFY(!settings);
    }

    void the_avatar_cropper_moves_and_zooms_the_picture_under_the_frame()
    {
        // 800×400: at zoom 1 the frame holds the middle 400×400.
        QImage picture { 800, 400, QImage::Format_RGB32 };
        picture.fill(Qt::white);
        binguschat::ui::AvatarCropDialog dialog { picture };
        dialog.resize(440, 520);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* view = dialog.view();
        QCOMPARE(view->crop(), QRect(200, 0, 400, 400));

        // Dragging right shows more of the left; never past the edge.
        auto drag = [view](QPointF from, QPointF to) {
            QMouseEvent press { QEvent::MouseButtonPress, from, view->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier };
            QMouseEvent move { QEvent::MouseMove, to, view->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier };
            QMouseEvent release { QEvent::MouseButtonRelease, to, view->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier };
            QApplication::sendEvent(view, &press);
            QApplication::sendEvent(view, &move);
            QApplication::sendEvent(view, &release);
        };

        QPointF middle = view->frame().center();
        drag(middle, middle + QPointF { view->frame().width() / 4, 0 });
        QCOMPARE(view->crop(), QRect(100, 0, 400, 400));

        drag(middle, middle + QPointF { 10'000, 10'000 });
        QCOMPARE(view->crop(), QRect(0, 0, 400, 400));

        // The slider zooms around the frame's middle: half the side, the same middle.
        auto* zoom = dialog.findChild<QSlider*>("crop_zoom");
        zoom->setValue(200);
        QCOMPARE(view->zoom(), 2.0);
        QCOMPARE(view->crop(), QRect(100, 100, 200, 200));

        // Keys move and zoom too; zooming out keeps the picture over the frame.
        view->setFocus();
        QTest::keyClick(view, Qt::Key_Minus);
        QCOMPARE(zoom->value(), static_cast<int>(std::lround(view->zoom() * 100)));
        view->set_zoom(1.0);
        QCOMPARE(view->crop().height(), 400);
        QVERIFY(view->crop().left() >= 0);

        // Apply gives the square that was chosen.
        QCOMPARE(dialog.cropped().size(), QSize(400, 400));
    }

    void members_avatars_show_in_messages_and_the_member_list_once_they_arrive()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();
        wait_for_core(bridge);

        // Henrique has a picture on his ID server; Emily has none.
        const QString origin = QStringLiteral("https://guild.example.org");
        const QString issuer = QStringLiteral("https://id.example.org");
        const QString url = issuer + QStringLiteral("/avatars/0a1b2c.webp");

        auto state = std::make_shared<binguschat::core::GuildState>(*fake_state(origin));
        state->members[1].issuer = issuer.toStdString();
        state->members[1].avatar = url.toStdString();

        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, state);
        emit bridge.channel_messages_changed(channel_messages(origin, { message("a", "m2", "hello", 0min), message("b", "m3", "hi", 1min) }, false));

        auto* client = window.client();
        auto rows = rows_of(*client->messages()->messages());
        QCOMPARE(rows[1].author_avatar, url);
        QCOMPARE(rows[1].author_issuer, issuer);
        QVERIFY(rows[2].author_avatar.isEmpty());

        // Until the picture is here, initials; this bridge has no cache directory, so nothing is on disk.
        auto* avatars = client->findChild<binguschat::ui::AvatarStore*>();
        QVERIFY(avatars != nullptr);
        QVERIFY(avatars->file(issuer, url).isEmpty());

        QTemporaryDir dir;
        QString file = dir.filePath(QStringLiteral("0a1b2c.png"));
        QImage picture { 64, 64, QImage::Format_RGB32 };
        picture.fill(QColor { 255, 0, 0 });
        QVERIFY(picture.save(file));

        QSignalSpy changed { avatars, &binguschat::ui::AvatarStore::changed };
        emit bridge.avatar_ready(url, file);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(avatars->file(issuer, url), file);

        // The member list draws it beside Henrique.
        auto has_red = [](const QImage& image) {
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    QColor color = image.pixelColor(x, y);

                    if (color.red() > 240 && color.green() < 20 && color.blue() < 20) {
                        return true;
                    }
                }
            }

            return false;
        };

        QTRY_VERIFY(has_red(client->members()->viewport()->grab().toImage()));
        QVERIFY(has_red(client->messages()->viewport()->grab().toImage()));
    }

    void notifications_follow_the_levels_and_never_cover_what_the_user_sees()
    {
        using binguschat::ui::NotifyLevel;

        Bridge bridge;
        FakeNotifier notifier;
        MainWindow window { bridge, nullptr, &notifier };
        window.show();
        wait_for_core(bridge);

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));
        QCOMPARE(window.client()->current_channel(), QStringLiteral("c1"));

        auto& notifications = window.notifications();
        const QString random = origin + QStringLiteral("\nc2");

        // By default, mentions only: Henrique's mention in #random, with names for IDs.
        emit bridge.message_received(origin, incoming("c2", "m2", "look <@m1>", { QStringLiteral("m1") }));
        QCOMPARE(notifier.shown.size(), 1);
        QCOMPARE(notifier.shown[0].first, random);
        QCOMPARE(notifier.shown[0].second.summary, QStringLiteral("Henrique mentioned you (#random, Rômulo's Place)"));
        QCOMPARE(notifier.shown[0].second.body, QStringLiteral("look @Lena"));
        QVERIFY(notifier.shown[0].second.mention);

        // Not a mention, or the user's own: nothing.
        emit bridge.message_received(origin, incoming("c2", "m2", "anyone?"));
        emit bridge.message_received(origin, incoming("c2", "m1", "me <@m1>", { QStringLiteral("m1") }));
        QCOMPARE(notifier.shown.size(), 1);

        // Every message in this guild: the channel's one notification grows.
        notifications.set_guild_level(origin, NotifyLevel::ALL);
        emit bridge.message_received(origin, incoming("c2", "m3", "hello"));
        QCOMPARE(notifier.shown.size(), 2);
        QCOMPARE(notifier.shown[1].first, random);
        QCOMPARE(notifier.shown[1].second.summary, QStringLiteral("Emily (#random, Rômulo's Place)"));
        QCOMPARE(notifier.shown[1].second.body, QStringLiteral("hello\nand 1 more"));

        // Files alone say so.
        auto file = incoming("c2", "m3", "");
        file.attachments = { QStringLiteral("agenda.txt") };
        emit bridge.message_received(origin, file);
        QCOMPARE(notifier.shown.back().second.body, QStringLiteral("Sent a file: agenda.txt\nand 2 more"));

        // A channel can say otherwise; so can the whole app.
        notifications.set_channel_level(origin, QStringLiteral("c2"), NotifyLevel::NOTHING);
        emit bridge.message_received(origin, incoming("c2", "m2", "<@m1>!", { QStringLiteral("m1") }));
        QCOMPARE(notifier.shown.size(), 3);
        QCOMPARE(notifications.effective_level(origin, QStringLiteral("c1")), NotifyLevel::ALL);
        notifications.set_channel_level(origin, QStringLiteral("c2"), NotifyLevel::DEFAULT);

        notifications.set_enabled(false);
        emit bridge.message_received(origin, incoming("c2", "m2", "<@m1>!", { QStringLiteral("m1") }));
        QCOMPARE(notifier.shown.size(), 3);
        notifications.set_enabled(true);

        // Background polling only counts: worth a notification only at All Messages.
        emit bridge.messages_counted(origin, { { QStringLiteral("c2"), 4 } });
        QCOMPARE(notifier.shown.size(), 4);
        QVERIFY(notifier.shown.back().second.body.startsWith(QStringLiteral("4 new messages")));
        notifications.set_guild_level(origin, NotifyLevel::DEFAULT);
        emit bridge.messages_counted(origin, { { QStringLiteral("c2"), 4 } });
        QCOMPARE(notifier.shown.size(), 4);

        // The channel on screen in the active window never notifies.
        window.activateWindow();

        if (QTest::qWaitFor([&] { return window.isActiveWindow(); }, 2000)) {
            emit bridge.message_received(origin, incoming("c1", "m2", "<@m1>", { QStringLiteral("m1") }));
            QCOMPARE(notifier.shown.size(), 4);
        }

        // Clicking opens the channel, and reading it takes the notification away.
        notifier.click(random);
        QCOMPARE(window.client()->current_channel(), QStringLiteral("c2"));
        QVERIFY(notifier.closed.contains(random));

        // Saved settings come back at startup.
        notifications.apply_settings({ { QStringLiteral("notify.level"), QStringLiteral("all") },
            { QStringLiteral("notify.channel:%1 c1").arg(origin), QStringLiteral("nothing") } });
        QCOMPARE(notifications.default_level(), NotifyLevel::ALL);
        QCOMPARE(notifications.effective_level(origin, QStringLiteral("c1")), NotifyLevel::NOTHING);
        QCOMPARE(notifications.effective_level(origin, QStringLiteral("c2")), NotifyLevel::ALL);
        QVERIFY(notifications.enabled());

        // The settings page changes the same settings.
        window.open_settings();
        window.settings()->show_page(binguschat::ui::SettingsDialog::Page::NOTIFICATIONS);
        window.settings()->findChild<QCheckBox*>("notifications_enabled")->click();
        QVERIFY(!notifications.enabled());
        window.settings()->findChild<QPushButton*>("test_notification")->click();
        QCOMPARE(notifier.shown.back().first, QStringLiteral("test"));
    }

    void small_avatars_average_the_picture_instead_of_sampling_it()
    {
        // A 500×500 checkerboard of single pixels, like the ID server's output: every small size
        // should come out an even grey, not a scatter of black and white.
        QTemporaryDir dir;
        QString file = dir.filePath(QStringLiteral("checker.png"));
        QImage checker { 500, 500, QImage::Format_RGB32 };

        for (int y = 0; y < 500; ++y) {
            for (int x = 0; x < 500; ++x) {
                checker.setPixel(x, y, (x + y) % 2 == 0 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
            }
        }

        QVERIFY(checker.save(file));
        QVERIFY(binguschat::ui::avatar_readable(file));

        for (auto [side, ratio] : { std::pair { 32, 1.0 }, std::pair { 40, 2.0 }, std::pair { 80, 1.25 } }) {
            QPixmap picture = binguschat::ui::avatar_pixmap(file, side, ratio);
            int pixels = static_cast<int>(std::lround(side * ratio));

            // Made for the screen: exactly the device pixels it covers, so drawing does not scale it again.
            QCOMPARE(picture.size(), QSize(pixels, pixels));
            QCOMPARE(picture.devicePixelRatio(), ratio);

            QImage image = picture.toImage();
            int darkest = 255;
            int lightest = 0;

            for (int y = 2; y < pixels - 2; ++y) {
                for (int x = 2; x < pixels - 2; ++x) {
                    int grey = qGray(image.pixel(x, y));
                    darkest = std::min(darkest, grey);
                    lightest = std::max(lightest, grey);
                }
            }

            QVERIFY2(darkest > 100 && lightest < 155, qPrintable(QStringLiteral("%1 px: %2–%3").arg(pixels).arg(darkest).arg(lightest)));
        }

        QVERIFY(!binguschat::ui::avatar_readable(dir.filePath(QStringLiteral("missing.png"))));
        QVERIFY(binguschat::ui::avatar_pixmap(QString { }, 32, 1.0).isNull());
    }

    void avatars_are_cropped_square_and_kept_small()
    {
        QTemporaryDir dir;
        QString wide = dir.filePath(QStringLiteral("wide.png"));
        QImage image { 2400, 1200, QImage::Format_RGB32 };
        image.fill(Qt::darkMagenta);
        QVERIFY(image.save(wide));

        auto prepared = binguschat::ui::prepare_avatar(wide);
        QVERIFY(prepared.has_value());
        QCOMPARE(prepared->content_type, QStringLiteral("image/png"));

        QImage sent = QImage::fromData(prepared->image);
        QCOMPARE(sent.size(), QSize(1024, 1024));

        QVERIFY(!binguschat::ui::prepare_avatar(dir.filePath(QStringLiteral("missing.png"))).has_value());

        QCOMPARE(binguschat::ui::masked_email(QStringLiteral("jo@example.com")), QStringLiteral("j\u2022\u2022\u2022\u2022@example.com"));
        QCOMPARE(binguschat::ui::masked_email(QStringLiteral("not an address")), QStringLiteral("not an address"));
    }

    void guilds_show_in_the_rail_with_their_channels_and_members()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);

        auto* client = window.client();
        auto* rail = client->rail();

        // The new guild, then the add button; the first guild is selected and still loading.
        QCOMPARE(rail->model()->rowCount(), 2);
        QCOMPARE(client->current_origin(), origin);
        QVERIFY(rail->model()->index(0, 0).data(GuildRail::UNAVAILABLE).toBool());
        QVERIFY(rail->model()->index(1, 0).data(GuildRail::ADD_BUTTON).toBool());
        QVERIFY(client->notice_text().startsWith(QStringLiteral("Loading guild.example.org")));

        emit bridge.guild_state_changed(origin, fake_state(origin));

        QModelIndex icon = rail->model()->index(0, 0);
        QCOMPARE(icon.data(Qt::DisplayRole).toString(), QStringLiteral("Rômulo's Place"));
        QCOMPARE(icon.data(GuildRail::INITIALS).toString(), QStringLiteral("RP"));
        QVERIFY(!icon.data(GuildRail::UNAVAILABLE).toBool());

        // The add button comes after a separator.
        QModelIndex add = rail->model()->index(rail->model()->rowCount() - 1, 0);
        QVERIFY(add.data(GuildRail::ADD_BUTTON).toBool());
        QVERIFY(rail->sizeHintForIndex(add).height() > rail->sizeHintForIndex(icon).height());

        // Channels in order, the first selected.
        auto* channels = client->channels();
        QCOMPARE(channels->model()->rowCount(), 2);
        QCOMPARE(channels->model()->index(0, 0).data().toString(), QStringLiteral("general"));
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QCOMPARE(window.windowTitle(), QStringLiteral("#general — Rômulo's Place — Binguschat"));

        // The tab shows its guild's icon.
        QCOMPARE(client->tabs()->iconSize(), QSize(22, 22));
        QVERIFY(!client->tabs()->tabIcon(0).isNull());


        // Members under their highest role, then everyone else, by name.
        auto* members = client->members()->model();
        QStringList rows;

        for (int row = 0; row < members->rowCount(); ++row) {
            rows.push_back(members->index(row, 0).data().toString());
        }

        QCOMPARE(rows, (QStringList { QStringLiteral("MODS — 1"), QStringLiteral("Henrique"), QStringLiteral("MEMBERS — 2"), QStringLiteral("Emily"), QStringLiteral("Lena") }));

        // New messages elsewhere mark the channel and the guild; the open channel stays read.
        emit bridge.guild_activity(origin, { { QStringLiteral("c1"), 3 }, { QStringLiteral("c2"), 2 } }, 1);
        QCOMPARE(channels->model()->index(1, 0).data(ClientPage::CHANNEL_UNREAD).toInt(), 2);
        QVERIFY(channels->model()->index(1, 0).data(Qt::FontRole).value<QFont>().weight() > QFont::Normal);
        QCOMPARE(channels->model()->index(0, 0).data(ClientPage::CHANNEL_UNREAD).toInt(), 0);
        QVERIFY(rail->model()->index(0, 0).data(GuildRail::UNREAD).toBool());
        QCOMPARE(rail->model()->index(0, 0).data(GuildRail::MENTIONS).toInt(), 1);

        // Opening it reads it, and with nothing else unread the mention goes too.
        channels->setCurrentIndex(channels->model()->index(1, 0));
        QCOMPARE(client->current_channel(), QStringLiteral("c2"));
        QVERIFY(!rail->model()->index(0, 0).data(GuildRail::UNREAD).toBool());
        QCOMPARE(rail->model()->index(0, 0).data(GuildRail::MENTIONS).toInt(), 0);

        // A lost session takes the guild away and says why.
        emit bridge.guild_session_lost(origin, QStringLiteral("You were banned."));
        QCOMPARE(rail->model()->rowCount(), 1);
        QVERIFY(client->current_origin().isEmpty());
        QVERIFY(client->notice_text().contains(QStringLiteral("not joined any guild")));
    }

    void the_guild_header_shows_whether_the_guild_is_connected()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* dot = window.client()->findChild<QLabel*>("guild_dot");
        QVERIFY(dot != nullptr);
        QVERIFY(dot->isVisible());

        auto color = [&] {
            dot->ensurePolished();
            return dot->grab().toImage().pixelColor(dot->width() / 2, dot->height() / 2);
        };

        QCOMPARE(dot->toolTip(), QStringLiteral("Connecting…"));
        QColor pending = color();

        emit bridge.guild_connection_changed(origin, binguschat::core::GuildConnection::CONNECTED);
        QCOMPARE(dot->toolTip(), QStringLiteral("Connected"));
        QColor connected = color();
        QVERIFY(connected.green() > connected.red() && connected.green() > connected.blue());

        emit bridge.guild_connection_changed(origin, binguschat::core::GuildConnection::DISCONNECTED);
        QCOMPARE(dot->toolTip(), QStringLiteral("Disconnected; trying again"));
        QColor disconnected = color();
        QVERIFY(disconnected.red() > disconnected.green() && disconnected.red() > disconnected.blue());

        // Gray: neither green nor red stands out.
        QVERIFY(std::abs(pending.red() - pending.green()) < 30 && std::abs(pending.green() - pending.blue()) < 30);
    }

    void a_cached_guild_is_shown_until_its_own_state_loads_and_a_failed_load_says_why()
    {
        Bridge bridge;
        GuildStore store { bridge };
        const QString origin = QStringLiteral("https://guild.example.org");

        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin, true));
        QCOMPARE(store.find(origin)->status, GuildEntry::Status::CACHED);

        emit bridge.guild_load_failed(origin, QStringLiteral("The guild could not be reached."));
        QCOMPARE(store.find(origin)->status, GuildEntry::Status::FAILED);
        QVERIFY(store.find(origin)->state);

        emit bridge.guild_state_changed(origin, fake_state(origin));
        QCOMPARE(store.find(origin)->status, GuildEntry::Status::READY);
        QVERIFY(store.find(origin)->failure.isEmpty());
    }

    void the_open_channel_shows_its_messages_grouped_by_author_and_day()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* client = window.client();
        QCOMPARE(client->notice_text(), QStringLiteral("Loading messages…"));

        // Henrique twice in a row, Emily the next day with an edit, a deleted message, and one of
        // Lena's that failed to send; saved messages, shown while the guild answers.
        auto first = message("a", "m2", "hi <@m1> and <@m9>", 0min);
        first.mentions = { "m1" };

        auto edited = message("c", "m3", "tomorrow", 24h);
        edited.edited_at = at(24h + 5min);
        edited.attachments = { { .id = "f1", .filename = "notes.txt", .size = 2048, .url = "", .width = std::nullopt, .height = std::nullopt, .content_type = "text/plain" } };

        auto deleted = message("d", "m3", "", 24h + 1min);
        deleted.content = std::nullopt;
        deleted.deleted = true;

        auto snapshot = channel_messages(origin, { first, message("b", "m2", "second", 1min), edited, deleted }, true);
        snapshot->cached = true;
        snapshot->pending = { { .client_message_id = "p1", .origin = origin.toStdString(), .channel_id = "c1", .content = "unsent", .attachments = { },
            .created_at = at(24h + 2min), .state = binguschat::core::PendingState::FAILED, .attempts = 5, .failure_code = "missing_permission",
            .failure_message = "You cannot send messages here" } };

        emit bridge.channel_messages_changed(snapshot);

        auto* view = client->messages();
        auto rows = rows_of(*view->messages());
        QVERIFY(client->notice_text().isEmpty());
        QVERIFY(view->isVisible());
        QVERIFY(client->message_status().contains(QStringLiteral("saved messages")));
        QCOMPARE(rows.size(), 6);

        QCOMPARE(rows[0].kind, MessageRow::Kind::OLDER);

        // Mentions read as names; the user's own mention marks the message.
        QCOMPARE(rows[1].author, QStringLiteral("Henrique"));
        QCOMPARE(rows[1].text, QStringLiteral("hi @Lena and @Unknown member"));
        QCOMPARE(rows[1].spans.size(), 2);
        QVERIFY(rows[1].mentions_me && rows[1].group_start && rows[1].day_start);

        // The same author a minute later continues the group.
        QVERIFY(!rows[2].group_start && !rows[2].mentions_me);

        // A new day starts a new group.
        QVERIFY(rows[3].day_start && rows[3].group_start);
        QCOMPARE(rows[3].text, QStringLiteral("tomorrow (edited)"));
        QCOMPARE(rows[3].attachments.size(), 1);
        QVERIFY(rows[4].deleted && rows[4].text.isEmpty() && !rows[4].group_start);

        QCOMPARE(rows[5].kind, MessageRow::Kind::PENDING);
        QVERIFY(rows[5].own && rows[5].failed);
        QCOMPARE(rows[5].author, QStringLiteral("Lena"));
        QCOMPARE(rows[5].failure, QStringLiteral("You cannot send messages here"));

        // Copying leaves out the edit marker; several messages become lines with author and time.
        view->selectionModel()->select(view->model()->index(3, 0), QItemSelectionModel::ClearAndSelect);
        QCOMPARE(view->selected_text(), QStringLiteral("tomorrow\nnotes.txt"));
        view->selectionModel()->select(view->model()->index(2, 0), QItemSelectionModel::Select);
        QVERIFY(view->selected_text().contains(QStringLiteral("Henrique: second\n")));
        QVERIFY(view->selected_text().endsWith(QStringLiteral("Emily: tomorrow\nnotes.txt")));

        // The guild's own messages replace the saved ones; a new message only adds its row.
        QSignalSpy inserted { view->model(), &QAbstractItemModel::rowsInserted };
        QSignalSpy removed { view->model(), &QAbstractItemModel::rowsRemoved };

        auto live = channel_messages(origin, { first, message("b", "m2", "second", 1min), edited, deleted, message("e", "m1", "new", 24h + 3min) }, true);
        live->pending = snapshot->pending;
        emit bridge.channel_messages_changed(live);

        QVERIFY(client->message_status().isEmpty());
        QCOMPARE(view->model()->rowCount(), 7);
        QCOMPARE(removed.count(), 0);
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(inserted[0][1].toInt(), 5);
        QCOMPARE(inserted[0][2].toInt(), 5);
        QVERIFY(view->selectionModel()->isRowSelected(3));

        // Older history goes in above; with nothing older left, the channel's start is shown.
        inserted.clear();
        auto older = message("z", "m3", "first ever", -1440min);
        emit bridge.channel_messages_changed(channel_messages(origin, { older, first, message("b", "m2", "second", 1min), edited, deleted,
            message("e", "m1", "new", 24h + 3min) }, false));

        rows = rows_of(*view->messages());
        QCOMPARE(rows[0].kind, MessageRow::Kind::START);
        QCOMPARE(rows[0].text, QStringLiteral("general"));
        QCOMPARE(rows[1].text, QStringLiteral("first ever"));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(inserted.count(), 1);

        // Another channel starts empty, until its messages come.
        client->channels()->setCurrentIndex(client->channels()->model()->index(1, 0));
        QCOMPARE(view->model()->rowCount(), 0);
        QCOMPARE(client->notice_text(), QStringLiteral("Loading messages…"));

        // Messages for a channel no longer open are ignored.
        emit bridge.channel_messages_changed(live);
        QCOMPARE(view->model()->rowCount(), 0);
    }

    void a_long_channel_stays_at_the_bottom_and_keeps_its_place_when_history_loads()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 500);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        std::vector<binguschat::core::Message> messages;

        for (int i = 0; i < 60; ++i) {
            messages.push_back(message("n" + std::to_string(100 + i), i % 2 == 0 ? "m2" : "m3", "message " + std::to_string(i), std::chrono::minutes { i * 10 }));
        }

        auto* view = window.client()->messages();
        emit bridge.channel_messages_changed(channel_messages(origin, messages, true));

        QScrollBar* bar = view->verticalScrollBar();
        QVERIFY(bar->maximum() > 0);
        QCOMPARE(bar->value(), bar->maximum());

        // A new message keeps the bottom in view.
        messages.push_back(message("n999", "m2", std::string(40, 'x') + " latest, long enough to wrap when the window gets narrow " + std::string(40, 'y'), 700min));
        emit bridge.channel_messages_changed(channel_messages(origin, messages, true));
        QCOMPARE(bar->value(), bar->maximum());

        // Narrower, the long message wraps onto more lines; rows are measured again and the bottom stays.
        QModelIndex last = view->model()->index(view->model()->rowCount() - 1, 0);
        int wide = view->visualRect(last).height();
        window.resize(700, 500);
        QTRY_VERIFY(view->visualRect(last).height() > wide);
        QCOMPARE(bar->value(), bar->maximum());

        // Scrolled up, a page of history above leaves the first visible message where it was.
        bar->setValue(bar->maximum() / 2);
        QModelIndex top = view->indexAt({ 10, 40 });
        QString key = top.data(binguschat::ui::MessageModel::KEY).toString();
        int y = view->visualRect(top).top();

        std::vector<binguschat::core::Message> page;

        for (int i = 0; i < 20; ++i) {
            page.push_back(message("o" + std::to_string(100 + i), "m3", "older " + std::to_string(i), std::chrono::minutes { -2000 + i * 10 }));
        }

        page.insert(page.end(), messages.begin(), messages.end());
        emit bridge.channel_messages_changed(channel_messages(origin, page, true));

        QModelIndex same = view->model()->index(view->messages()->find(key), 0);
        QCOMPARE(view->visualRect(same).top(), y);
        QVERIFY(!view->at_bottom());
    }

    void another_channel_lets_go_of_the_last_ones_row_heights()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        std::vector<binguschat::core::Message> many;

        for (int i = 0; i < 30; ++i) {
            many.push_back(message(std::format("m{}", i), "m2", std::format("message {}", i), std::chrono::minutes { i }));
        }

        emit bridge.channel_messages_changed(channel_messages(origin, many, false));
        auto* view = window.client()->messages();
        QTRY_VERIFY(view->delegate()->cached_heights() > 0);

        // A deleted message's row leaves, and its height with it.
        std::size_t kept = view->delegate()->cached_heights();
        many.erase(many.begin() + 10, many.begin() + 20);
        emit bridge.channel_messages_changed(channel_messages(origin, many, false));
        QVERIFY(view->delegate()->cached_heights() < kept);

        // Another channel starts from nothing.
        window.client()->channels()->setCurrentIndex(window.client()->channels()->model()->index(1, 0));
        QCOMPARE(view->delegate()->cached_heights(), std::size_t { 0 });
    }

    void the_member_list_collapses_from_the_header_and_the_view_menu_alike()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* client = window.client();
        auto* button = client->findChild<QToolButton*>("toggle_members");
        QAction* menu = nullptr;

        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("&Member List")) {
                menu = action;
            }
        }

        QVERIFY(menu != nullptr);
        QVERIFY(client->member_list_shown() && button->isChecked() && menu->isChecked());

        // No title over the list: its role headings say what it is.
        for (QLabel* label : client->findChildren<QLabel*>()) {
            QVERIFY(label->text() != QStringLiteral("Members"));
        }

        // The header's button hides it, and the menu follows.
        button->click();
        QVERIFY(!client->member_list_shown());
        QVERIFY(!menu->isChecked());
        QVERIFY(!client->members()->isVisible());

        // The menu shows it again, and the button follows.
        menu->trigger();
        QVERIFY(client->member_list_shown());
        QVERIFY(button->isChecked());
        QVERIFY(client->members()->isVisible());
    }

    void the_attach_button_lines_up_with_the_first_line_of_text()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* composer = window.client()->composer();
        auto* editor = composer->editor();
        auto* attach = composer->findChild<QToolButton*>("attach");
        QTRY_VERIFY(editor->isVisible());

        // One line: the same height and the same top, so their middles meet.
        QCOMPARE(attach->height(), editor->height());
        QCOMPARE(attach->y(), editor->y());
        QCOMPARE(attach->height(), editor->line_height());

        // More lines: the box grows below; the button stays with the first.
        editor->setPlainText(QStringLiteral("one\ntwo\nthree"));
        QTRY_VERIFY(editor->height() > attach->height());
        QCOMPARE(attach->y(), editor->y());
    }

    void tabs_each_show_their_own_channel_like_a_browser()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* client = window.client();
        auto* tabs = client->tabs();
        auto* channels = client->channels();

        // Shortcuts reach only the active window.
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        // One tab, as before tabs: the first channel, and nothing to close.
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(tabs->tabText(0), QStringLiteral("#general"));
        QVERIFY(!tabs->tabsClosable());
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));

        emit bridge.channel_messages_changed(channel_messages(origin, { message("a", "m2", "hello", 0min) }, false));
        binguschat::ui::MessageView* general = client->messages();
        QCOMPARE(general->model()->rowCount(), 2);

        // A new tab starts empty, in the same guild, until a channel is picked.
        QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(tabs->tabText(1), QStringLiteral("New Tab"));
        QVERIFY(tabs->tabsClosable());
        QVERIFY(client->current_channel().isEmpty());
        QCOMPARE(client->notice_text(), QStringLiteral("Choose a channel."));
        QVERIFY(!channels->currentIndex().isValid());

        // Picking a channel changes this tab only.
        channels->setCurrentIndex(channels->model()->index(1, 0));
        QCOMPARE(tabs->tabText(1), QStringLiteral("#random"));
        QCOMPARE(tabs->tabText(0), QStringLiteral("#general"));
        QVERIFY(client->messages() != general);

        // Each tab keeps its own text; switching back shows its channel, selected in the list.
        client->composer()->editor()->setPlainText(QStringLiteral("for random"));
        tabs->setCurrentIndex(0);
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QCOMPARE(channels->currentIndex().row(), 0);
        QCOMPARE(client->messages(), general);
        QVERIFY(client->composer()->editor()->toPlainText().isEmpty());

        // The same channel in another tab, by Ctrl+click: its own view, sharing what the core has.
        QRect row = channels->visualRect(channels->model()->index(0, 0));
        QTest::mouseClick(channels->viewport(), Qt::LeftButton, Qt::ControlModifier, row.center());
        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->currentIndex(), 2);
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QVERIFY(client->messages() != general);

        emit bridge.channel_messages_changed(channel_messages(origin, { message("a", "m2", "hello", 0min), message("b", "m3", "hi", 1min) }, false));
        QCOMPARE(client->messages()->model()->rowCount(), 3);
        QCOMPARE(general->model()->rowCount(), 3);

        // Closing by the tab's own button, or Ctrl+W; the last tab stays.
        emit tabs->tabCloseRequested(2);
        QCOMPARE(tabs->count(), 2);
        QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(!tabs->tabsClosable());
        QTest::keyClick(&window, Qt::Key_W, Qt::ControlModifier);
        QCOMPARE(tabs->count(), 1);

        // The tabs are a setting, and come back.
        QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier);
        channels->setCurrentIndex(channels->model()->index(1, 0));
        QString saved = client->saved_tabs();

        Bridge other;
        MainWindow restored { other };
        restored.show();
        emit other.account_changed(account("lena", "Lena"));
        emit other.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        restored.client()->restore_tabs(saved);
        emit other.guild_added(origin);
        emit other.guild_state_changed(origin, fake_state(origin));

        QCOMPARE(restored.client()->tabs()->count(), tabs->count());
        QCOMPARE(restored.client()->tabs()->currentIndex(), tabs->currentIndex());
        QCOMPARE(restored.client()->current_channel(), QStringLiteral("c2"));
        QCOMPARE(restored.client()->tabs()->tabText(restored.client()->tabs()->currentIndex()), QStringLiteral("#random"));
    }

    void back_and_forward_follow_each_tabs_own_history()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        // Shortcuts reach only the active window; the core's own start-up comes first.
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* client = window.client();
        auto* channels = client->channels();
        auto* back = client->findChild<QToolButton*>("back");
        auto* forward = client->findChild<QToolButton*>("forward");
        QVERIFY(back && forward);

        // Signed in, the keyboard goes to the composer, not the hidden login page.
        QTRY_COMPARE(QApplication::focusWidget(), client->composer()->editor());

        // Opening the guild's first channel is not a step back.
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QVERIFY(!back->isEnabled());
        QVERIFY(!forward->isEnabled());

        channels->setCurrentIndex(channels->model()->index(1, 0));
        QVERIFY(back->isEnabled());

        back->click();
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QCOMPARE(channels->currentIndex().row(), 0);
        QVERIFY(!back->isEnabled());
        QVERIFY(forward->isEnabled());

        QTest::keyClick(&window, Qt::Key_Right, Qt::AltModifier);
        QCOMPARE(client->current_channel(), QStringLiteral("c2"));
        QVERIFY(!forward->isEnabled());

        // Somewhere new drops what was ahead.
        QTest::keyClick(&window, Qt::Key_Left, Qt::AltModifier);
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));
        QVERIFY(forward->isEnabled());
        channels->setCurrentIndex(channels->model()->index(1, 0));
        QVERIFY(!forward->isEnabled());

        // A new tab starts with no history, and the old one keeps its own.
        QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier);
        QVERIFY(!back->isEnabled());

        // Its composer takes the keyboard once it has a channel.
        channels->setCurrentIndex(channels->model()->index(0, 0));
        QTRY_COMPARE(QApplication::focusWidget(), client->composer()->editor());
        QVERIFY(back->isEnabled() == false);
        client->tabs()->setCurrentIndex(0);
        QVERIFY(back->isEnabled());

        // Not available yet, but in place.
        QVERIFY(!client->findChild<QToolButton*>("pins")->isEnabled());
        auto* search = client->findChild<QLineEdit*>("search");
        QVERIFY(search && !search->isEnabled());
        QVERIFY(search->placeholderText().startsWith(QStringLiteral("Search ")));
    }

    void tabs_that_no_longer_fit_scroll_with_a_bar_and_the_wheel()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(900, 600);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));

        auto* tabs = window.client()->tabs();
        auto* bar = window.client()->findChild<QScrollBar*>("tab_scroll_bar");
        QVERIFY(bar != nullptr);
        QVERIFY(!bar->isVisible());

        for (int i = 0; i < 12; ++i) {
            QTest::keyClick(&window, Qt::Key_T, Qt::ControlModifier);
        }

        // The newest tab, at the end, is scrolled into view.
        QWidget* viewport = tabs->parentWidget();
        auto current_shown = [&] { return viewport->rect().contains(tabs->tabRect(tabs->currentIndex()).translated(tabs->pos())); };

        QTRY_VERIFY(bar->isVisible());
        QTRY_VERIFY(current_shown());
        QVERIFY(bar->value() > 0);

        // The wheel scrolls instead of switching tabs.
        int index = tabs->currentIndex();
        QWheelEvent wheel { QPointF { 10, 10 }, tabs->mapToGlobal(QPointF { 10, 10 }), { }, QPoint { 0, 120 }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false };
        QApplication::sendEvent(tabs, &wheel);
        QVERIFY(bar->value() < bar->maximum());
        QCOMPARE(tabs->currentIndex(), index);

        // Picking the first tab brings it back into view.
        tabs->setCurrentIndex(0);
        QTRY_VERIFY(current_shown());
        QCOMPARE(bar->value(), 0);

        // A tab dragged to the edge scrolls the strip along, and goes where it is dropped.
        QObject* dragged = tabs->tabData(0).value<QObject*>();
        QPoint start = tabs->tabRect(0).center();
        QTest::mousePress(tabs, Qt::LeftButton, { }, start);
        QTest::mouseMove(tabs, start + QPoint { 20, 0 });

        QPoint edge { viewport->width() - 4, start.y() };
        QTest::mouseMove(tabs, edge - tabs->pos());
        QTRY_COMPARE(bar->value(), bar->maximum());

        QTest::mouseRelease(tabs, Qt::LeftButton, { }, edge - tabs->pos());
        QTRY_VERIFY(tabs->tabData(0).value<QObject*>() != dragged);
        QVERIFY(bar->value() > 0);
    }

    void the_window_stops_shrinking_before_the_member_list_covers_the_chat()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        window.resize(300, 300);
        QTest::qWait(50);

        QVERIFY(window.width() >= window.minimumSizeHint().width());
        QVERIFY(window.width() > 300);

        auto* members = window.client()->findChild<QWidget*>("member_column");
        auto* messages = window.client()->current_tab()->parentWidget();
        QVERIFY(members->isVisible());
        QVERIFY(members->mapTo(&window, QPoint { 0, 0 }).x() >= messages->mapTo(&window, QPoint { messages->width(), 0 }).x());
        QVERIFY(members->width() >= members->minimumWidth());
    }

    void the_menu_bar_hides_and_alt_shows_it_like_firefox()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));

        emit bridge.account_changed(account("lena", "Lena"));
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));

        QMenuBar* bar = window.menuBar();
        QWindow* handle = window.windowHandle();
        QVERIFY(bar->isHidden());

        // Shortcuts work with the bar hidden.
        QTest::keyClick(handle, Qt::Key_T, Qt::ControlModifier);
        QCOMPARE(window.client()->tabs()->count(), 2);

        // A tap shows it, another hides it; Escape and a click elsewhere hide it too.
        QTest::keyClick(handle, Qt::Key_Alt);
        QVERIFY(bar->isVisible());
        QTest::keyClick(handle, Qt::Key_Alt);
        QVERIFY(bar->isHidden());

        QTest::keyClick(handle, Qt::Key_Alt);
        QTest::keyClick(handle, Qt::Key_Escape);
        QVERIFY(bar->isHidden());

        QTest::keyClick(handle, Qt::Key_Alt);
        QTest::mouseClick(window.client()->channels()->viewport(), Qt::LeftButton);
        QVERIFY(bar->isHidden());

        // Alt with another key is not a tap.
        QTest::keyClick(handle, Qt::Key_Left, Qt::AltModifier);
        QVERIFY(bar->isHidden());

        // Alt and a menu's letter open that menu; closing it hides the bar again.
        QTest::keyClick(handle, Qt::Key_V, Qt::AltModifier);
        QVERIFY(bar->isVisible());
        QTRY_VERIFY(qobject_cast<QMenu*>(QApplication::activePopupWidget()) != nullptr);
        QCOMPARE(qobject_cast<QMenu*>(QApplication::activePopupWidget())->title(), QStringLiteral("&View"));
        QApplication::activePopupWidget()->close();
        QTRY_VERIFY(bar->isHidden());

        // View → Menu Bar keeps it.
        QAction* keep = nullptr;

        for (QAction* action : bar->findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Menu &Bar")) {
                keep = action;
            }
        }

        QVERIFY(keep != nullptr);
        keep->trigger();
        QVERIFY(bar->isVisible());
        QTest::keyClick(handle, Qt::Key_Alt);
        QTest::keyClick(handle, Qt::Key_Escape);
        QVERIFY(bar->isVisible());
    }

    void the_bundled_feather_icons_render_in_the_given_color()
    {
        for (const char* name : { "settings", "plus", "x", "sidebar", "chevron-left", "chevron-right", "search", "bookmark" }) {
            QPixmap pixmap = binguschat::ui::feather_pixmap(QString::fromLatin1(name), 14, QColor { 255, 0, 0 }, 2.0);
            QVERIFY2(!pixmap.isNull(), name);
            QCOMPARE(pixmap.width(), 28);

            QImage image = pixmap.toImage();
            bool drawn = false;

            for (int y = 0; y < image.height() && !drawn; ++y) {
                for (int x = 0; x < image.width() && !drawn; ++x) {
                    QColor pixel = image.pixelColor(x, y);
                    drawn = pixel.alpha() > 200 && pixel.red() > 200 && pixel.green() < 50;
                }
            }

            QVERIFY2(drawn, name);
        }
    }

    void a_channel_that_cannot_load_says_why_and_offers_to_try_again()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto* client = window.client();
        emit bridge.channel_messages_failed(0, origin, QStringLiteral("c1"), QStringLiteral("The guild could not be reached."));
        QCOMPARE(client->notice_text(), QStringLiteral("Could not load messages.\nThe guild could not be reached."));

        auto* again = client->findChild<QPushButton*>("notice_button");
        QVERIFY(again->isVisible());
        QCOMPARE(again->text(), QStringLiteral("Try Again"));

        // Trying again loads it from the start; once messages come, they replace the notice.
        QTest::mouseClick(again, Qt::LeftButton);
        QCOMPARE(client->notice_text(), QStringLiteral("Loading messages…"));

        emit bridge.channel_messages_changed(channel_messages(origin, { message("a", "m2", "hello", 0min) }, false));
        QVERIFY(client->notice_text().isEmpty());

        // With messages on screen, a later failure is a note above them.
        emit bridge.channel_messages_failed(0, origin, QStringLiteral("c1"), QStringLiteral("The guild could not be reached."));
        QCOMPARE(client->messages()->model()->rowCount(), 2);
        QVERIFY(client->message_status().contains(QStringLiteral("could not be reached")));
    }

    void the_composer_sends_with_mentions_and_attachments()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));
        emit bridge.channel_messages_changed(channel_messages(origin, { message("a", "m2", "hello", 0min) }, false));

        auto* client = window.client();
        auto* composer = client->composer();
        auto* editor = composer->editor();
        QVERIFY(composer->isVisible());
        QVERIFY(editor->isVisible());
        QCOMPARE(editor->placeholderText(), QStringLiteral("Message #general"));

        QSignalSpy sends { composer, &binguschat::ui::Composer::send_requested };

        // "@" and a few letters offer the members; Enter picks one, a second Enter sends.
        editor->setFocus();
        QTest::keyClicks(editor, QStringLiteral("hi @Hen"));
        QTRY_VERIFY(composer->findChild<QCompleter*>()->popup()->isVisible());
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(editor->toPlainText(), QStringLiteral("hi @Henrique "));
        QCOMPARE(sends.size(), 0);

        QTest::keyClicks(editor, QStringLiteral("there"));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 1);
        QCOMPARE(sends[0][0].toString(), QStringLiteral("hi <@m2> there"));
        QVERIFY(sends[0][1].toStringList().isEmpty());
        QVERIFY(editor->toPlainText().isEmpty());

        // The box grows with its text and scrolls only past ten lines.
        int one_line = editor->height();
        editor->setPlainText(QStringLiteral("1\n2\n3"));
        QVERIFY(editor->height() > one_line);
        QCOMPARE(editor->verticalScrollBar()->maximum(), 0);
        editor->setPlainText(QStringLiteral("1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12"));
        QVERIFY(editor->verticalScrollBar()->maximum() > 0);
        editor->clear();
        QCOMPARE(editor->height(), one_line);
        QCOMPARE(editor->verticalScrollBar()->maximum(), 0);

        // Shift+Enter is a new line; a name typed out in full is a mention too, but not inside a word.
        QTest::keyClicks(editor, QStringLiteral("@Emily look"));
        QTest::keyClick(editor, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClicks(editor, QStringLiteral("lena@Emilyx"));
        QTest::keyClick(editor, Qt::Key_Escape);
        QCOMPARE(editor->toPlainText(), QStringLiteral("@Emily look\nlena@Emilyx"));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 2);
        QCOMPARE(sends[1][0].toString(), QStringLiteral("<@m3> look\nlena@Emilyx"));

        // Blank text sends nothing.
        QTest::keyClicks(editor, QStringLiteral("   "));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 2);
        editor->clear();

        // Near the limit a counter shows; over it, nothing is sent and the status bar says why.
        auto* counter = composer->findChild<QLabel*>("counter");
        QVERIFY(!counter->isVisible());
        editor->setPlainText(QString { binguschat::ui::Composer::MAX_LENGTH + 1, u'x' });
        QVERIFY(counter->isVisible());
        QCOMPARE(counter->text(), QStringLiteral("-1"));

        QSignalSpy notices { composer, &binguschat::ui::Composer::notice };
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 2);
        QCOMPARE(notices.size(), 1);
        editor->clear();

        // Files: empty ones are refused; a file alone is a message.
        QTemporaryDir dir;
        QFile file { dir.filePath(QStringLiteral("agenda.txt")) };
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("monday\n");
        file.close();

        QFile empty { dir.filePath(QStringLiteral("empty.txt")) };
        QVERIFY(empty.open(QIODevice::WriteOnly));
        empty.close();

        composer->add_files({ file.fileName(), empty.fileName() });
        QCOMPARE(composer->files(), QStringList { file.fileName() });
        QCOMPARE(notices.size(), 2);
        QCOMPARE(composer->findChildren<QToolButton*>("attachment_chip").size(), 1);

        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 3);
        QVERIFY(sends[2][0].toString().isEmpty());
        QCOMPARE(sends[2][1].toStringList(), QStringList { file.fileName() });
        QVERIFY(composer->files().isEmpty());

        // A channel the user cannot write in says so instead.
        client->channels()->setCurrentIndex(client->channels()->model()->index(1, 0));
        QVERIFY(!editor->isVisible());
        QCOMPARE(composer->findChild<QLabel*>("composer_blocked")->text(), QStringLiteral("You do not have permission to send messages in #random."));
    }

    void the_composer_edits_the_users_messages_and_keeps_drafts_per_channel()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.resize(1000, 700);
        window.show();

        const QString origin = QStringLiteral("https://guild.example.org");
        emit bridge.restored(true, QStringLiteral("lena"), QStringLiteral("Lena"));

        // Saved by an earlier run; mentions read as names.
        emit bridge.draft_restored(origin, QStringLiteral("c1"), QStringLiteral("ask <@m3> about it"));
        emit bridge.guild_added(origin);
        emit bridge.guild_state_changed(origin, fake_state(origin));

        auto mine = message("a", "m1", "first for <@m2>", 0min);
        mine.revision = 3;
        auto later = message("c", "m1", "gone", 2min);
        later.content = std::nullopt;
        later.deleted = true;

        emit bridge.channel_messages_changed(channel_messages(origin, { mine, message("b", "m2", "reply", 1min), later }, false));

        auto* client = window.client();
        auto* composer = client->composer();
        auto* editor = composer->editor();
        QCOMPARE(editor->toPlainText(), QStringLiteral("ask @Emily about it"));
        QCOMPARE(composer->draft(), QStringLiteral("ask <@m3> about it"));

        // Up does nothing while there is text.
        editor->setFocus();
        QTest::keyClick(editor, Qt::Key_Up);
        QVERIFY(!composer->editing());

        // In an empty box, Up edits the user's last message that still exists; Escape gives the draft back.
        editor->clear();
        QTest::keyClick(editor, Qt::Key_Up);
        QVERIFY(composer->editing());
        QCOMPARE(composer->editing_id(), QStringLiteral("a"));
        QCOMPARE(editor->toPlainText(), QStringLiteral("first for @Henrique"));
        QVERIFY(composer->findChild<QWidget*>("editing_bar")->isVisible());

        QTest::keyClick(editor, Qt::Key_Escape);
        QVERIFY(!composer->editing());
        QVERIFY(editor->toPlainText().isEmpty());
        QVERIFY(!composer->findChild<QWidget*>("editing_bar")->isVisible());

        // Saving sends the edit with the revision that was edited.
        QSignalSpy edits { composer, &binguschat::ui::Composer::edit_requested };
        QTest::keyClicks(editor, QStringLiteral("half-written"));
        editor->clear();
        QTest::keyClick(editor, Qt::Key_Up);
        QTest::keyClicks(editor, QStringLiteral("!"));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(edits.size(), 1);
        QCOMPARE(edits[0][0].toString(), QStringLiteral("a"));
        QCOMPARE(edits[0][1].toString(), QStringLiteral("first for <@m2>!"));
        QCOMPARE(edits[0][2].toInt(), 3);
        QVERIFY(!composer->editing());

        // Unchanged, or emptied, nothing is sent.
        QTest::keyClick(editor, Qt::Key_Up);
        QTest::keyClick(editor, Qt::Key_Return);
        QTest::keyClick(editor, Qt::Key_Up);
        editor->clear();
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(edits.size(), 1);
        QVERIFY(composer->editing());
        QTest::keyClick(editor, Qt::Key_Escape);

        // Each channel keeps its own text; leaving one stops an edit.
        QTest::keyClicks(editor, QStringLiteral("for general"));
        composer->start_edit(QStringLiteral("a"), QStringLiteral("first"), 3);
        QVERIFY(composer->editing());
        client->channels()->setCurrentIndex(client->channels()->model()->index(1, 0));
        QVERIFY(composer->draft().isEmpty());

        client->channels()->setCurrentIndex(client->channels()->model()->index(0, 0));
        QCOMPARE(editor->toPlainText(), QStringLiteral("for general"));
        QVERIFY(!composer->editing());
    }

    void guild_icons_use_initials_and_stable_colors()
    {
        QCOMPARE(GuildRail::initials(QStringLiteral("Marcos and friends")), QStringLiteral("MA"));
        QCOMPARE(GuildRail::initials(QStringLiteral("guild.example.org")), QStringLiteral("GE"));
        QCOMPARE(GuildRail::initials(QStringLiteral("   ")), QStringLiteral("?"));
        QCOMPARE(GuildRail::color_for(QStringLiteral("a")), GuildRail::color_for(QStringLiteral("a")));
    }

    void joining_an_unreachable_guild_says_why_in_the_dialog()
    {
        Bridge bridge;
        binguschat::ui::JoinDialog dialog { bridge };
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* address = dialog.findChild<QLineEdit*>("address");
        int field_height = address->height();
        int dialog_height = dialog.height();

        auto* join = dialog.findChild<QPushButton*>("join");
        QVERIFY(!join->isEnabled());

        // Not signed in: the core refuses at once.
        QTest::keyClicks(dialog.findChild<QLineEdit*>("address"), QStringLiteral("guild.example.org"));
        QVERIFY(join->isEnabled());
        QTest::mouseClick(join, Qt::LeftButton);

        QTRY_VERIFY_WITH_TIMEOUT(!dialog.message().isEmpty(), 5000);
        QCOMPARE(dialog.message(), QStringLiteral("Sign in before joining a guild."));
        QVERIFY(join->isEnabled());
        QVERIFY(dialog.isVisible());

        // The dialog grows for the message; the fields keep their height.
        QTRY_VERIFY(dialog.height() > dialog_height);
        QCOMPARE(address->height(), field_height);
        QCOMPARE(dialog.findChild<QLabel*>("form_error")->text(), dialog.message());
    }
};

QTEST_MAIN(MainWindowTests)
#include "main_window_tests.moc"
