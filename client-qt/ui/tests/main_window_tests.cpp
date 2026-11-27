// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"
#include "client_page.hpp"
#include "composer.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "login_page.hpp"
#include "main_window.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "settings_dialog.hpp"
#include "style.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QCompleter>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QTimer>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>

using binguschat::ui::Bridge;
using binguschat::ui::ClientPage;
using binguschat::ui::LoginPage;
using binguschat::ui::GuildRail;
using binguschat::ui::MainWindow;
using binguschat::ui::MessageRow;

namespace {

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
    }

    void signing_in_shows_the_client_page_and_follows_the_account()
    {
        Bridge bridge;
        MainWindow window { bridge };
        window.show();
        wait_for_core(bridge);

        QVERIFY(window.showing_login());
        QVERIFY(window.account_text().isEmpty());

        emit bridge.account_changed(account("marcos", "Old name"));
        emit bridge.signed_in(1, QStringLiteral("marcos"), QStringLiteral("Old name"));
        QVERIFY(!window.showing_login());
        QCOMPARE(window.account_text(), QStringLiteral("Old name (@marcos)"));

        emit bridge.account_changed(account("marcos", "New name"));
        QCOMPARE(window.account_text(), QStringLiteral("New name (@marcos)"));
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

        emit bridge.guild_state_changed(origin, fake_state(origin));

        QVERIFY(!rail->model()->index(0, 0).data(GuildRail::UNAVAILABLE).toBool());

        // Channels in order, the first selected.
        auto* channels = client->channels();
        QCOMPARE(channels->model()->rowCount(), 2);
        QCOMPARE(channels->model()->index(0, 0).data().toString(), QStringLiteral("general"));
        QCOMPARE(client->current_channel(), QStringLiteral("c1"));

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
        QVERIFY(view->isVisible());
        QCOMPARE(rows.size(), 6);

        QCOMPARE(rows[0].kind, MessageRow::Kind::OLDER);

        // Mentions read as names; the user's own mention marks the message.
        QCOMPARE(rows[1].author, QStringLiteral("Henrique"));
        QCOMPARE(rows[1].text, QStringLiteral("hi @Lena and @Unknown member"));
        QVERIFY(rows[1].mentions_me && rows[1].group_start && rows[1].day_start);

        // The same author a minute later continues the group.
        QVERIFY(!rows[2].group_start && !rows[2].mentions_me);

        // A new day starts a new group.
        QVERIFY(rows[3].day_start && rows[3].group_start);
        QCOMPARE(rows[3].text, QStringLiteral("tomorrow"));
        QVERIFY(rows[3].edited_at.isValid());
        QCOMPARE(rows[3].attachments.size(), 1);
        QVERIFY(rows[4].deleted && rows[4].text.isEmpty() && !rows[4].group_start);

        QCOMPARE(rows[5].kind, MessageRow::Kind::PENDING);
        QVERIFY(rows[5].own && rows[5].failed);

        view->selectionModel()->select(view->model()->index(3, 0), QItemSelectionModel::ClearAndSelect);

        // The guild's own messages replace the saved ones; a new message only adds its row.
        QSignalSpy inserted { view->model(), &QAbstractItemModel::rowsInserted };
        QSignalSpy removed { view->model(), &QAbstractItemModel::rowsRemoved };

        auto live = channel_messages(origin, { first, message("b", "m2", "second", 1min), edited, deleted, message("e", "m1", "new", 24h + 3min) }, true);
        live->pending = snapshot->pending;
        emit bridge.channel_messages_changed(live);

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
        QCOMPARE(rows[1].text, QStringLiteral("first ever"));
        QCOMPARE(removed.count(), 1);
        QCOMPARE(inserted.count(), 1);

        // Another channel starts empty, until its messages come.
        client->channels()->setCurrentIndex(client->channels()->model()->index(1, 0));
        QCOMPARE(view->model()->rowCount(), 0);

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

    void reply_quotes_are_short_flat_and_not_nested()
    {
        using binguschat::ui::reply_quote;

        QCOMPARE(reply_quote(QStringLiteral("m1"), QStringLiteral("> old\nhello\n```\ncode\n```\nbye"), { }),
            QStringLiteral("> <@m1> hello\n> code\n> bye\n"));
        QCOMPARE(reply_quote(QStringLiteral("m1"), QStringLiteral("a\nb\nc\nd"), { }), QStringLiteral("> <@m1> a\n> b\n> c…\n"));
        QCOMPARE(reply_quote(QStringLiteral("m1"), { }, { QStringLiteral("photo.png"), QStringLiteral("a.txt") }),
            QStringLiteral("> <@m1> photo.png, a.txt\n"));
        QVERIFY(reply_quote(QStringLiteral("m1"), QString(500, u'x'), { }).endsWith(QStringLiteral("…\n")));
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
        QVERIFY(editor->isVisible());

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

        QSignalSpy notices { composer, &binguschat::ui::Composer::notice };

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
        QCOMPARE(notices.size(), 1);

        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(sends.size(), 3);
        QVERIFY(sends[2][0].toString().isEmpty());
        QCOMPARE(sends[2][1].toStringList(), QStringList { file.fileName() });
        QVERIFY(composer->files().isEmpty());

        // A channel the user cannot write in has no editor.
        client->channels()->setCurrentIndex(client->channels()->model()->index(1, 0));
        QVERIFY(!editor->isVisible());
    }
};

QTEST_MAIN(MainWindowTests)
#include "main_window_tests.moc"
