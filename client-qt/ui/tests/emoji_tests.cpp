// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "emoji.hpp"
#include "emoji_shortcode.hpp"

#include <QTest>

using namespace binguschat::ui::emoji;

namespace {

// The matched pieces of `text`, in order.
QStringList matched(const QString& text)
{
    QStringList pieces;

    for (const Match& match : find_all(text)) {
        pieces.push_back(text.mid(match.start, match.length));
    }

    return pieces;
}

} // namespace

class EmojiTests : public QObject {
    Q_OBJECT

private slots:
    void finds_emoji_among_text()
    {
        QCOMPARE(matched(QString::fromUtf8("a😔b🎉")), (QStringList { QString::fromUtf8("😔"), QString::fromUtf8("🎉") }));
        QVERIFY(matched(QStringLiteral("plain text 1 # *")).isEmpty());
    }

    void takes_the_longest_sequence()
    {
        QString family = QString::fromUtf8("👨‍👩‍👧‍👦");
        QCOMPARE(matched(family + family), (QStringList { family, family }));

        QString heart = QString::fromUtf8("❤️‍🔥");
        QCOMPARE(matched(heart), (QStringList { heart }));
    }

    void variation_selectors_are_optional_inside_sequences_only()
    {
        QString heart_fire = QString::fromUtf8("❤‍🔥");
        QCOMPARE(matched(heart_fire), (QStringList { heart_fire }));

        QCOMPARE(matched(QString::fromUtf8("❤️")).size(), 1);
        QVERIFY(matched(QString::fromUtf8("❤ © ™")).isEmpty());
        QCOMPARE(matched(QString::fromUtf8("©️")).size(), 1);
    }

    void skin_tones_flags_and_keycaps()
    {
        QString wave = QString::fromUtf8("👋🏽");
        QCOMPARE(matched(wave), (QStringList { wave }));

        QString flag = QString::fromUtf8("🇧🇷");
        QCOMPARE(matched(flag + flag), (QStringList { flag, flag }));

        QString keycap = QString::fromUtf8("1️⃣");
        QCOMPARE(matched(keycap), (QStringList { keycap }));
        QCOMPARE(matched(QString::fromUtf8("1⃣")).size(), 1);
    }

    void unpaired_flag_letters_and_lone_selectors_are_not_emoji()
    {
        QVERIFY(matched(QString::fromUtf8("🇧")).isEmpty());
        QVERIFY(matched(QString::fromUtf8("️")).isEmpty());
    }

    void counts_emoji_only_text()
    {
        QCOMPARE(count_if_only_emoji(QString::fromUtf8("😔 🎉")), 2);
        QCOMPARE(count_if_only_emoji(QString::fromUtf8("😔a")), 0);
        QCOMPARE(count_if_only_emoji(QStringLiteral("  ")), 0);
    }

    void looks_up_shortcodes()
    {
        const Emoji* pensive = find_shortcode(QStringLiteral("pensive"));
        QVERIFY(pensive);
        QCOMPARE(pensive->sequence, std::string_view { "\xF0\x9F\x98\x94" });

        QCOMPARE(find_shortcode(QStringLiteral("thumbsup")), find_shortcode(QStringLiteral("+1")));
        QVERIFY(!find_shortcode(QStringLiteral("not_an_emoji")));

        QVERIFY(shortcodes_starting_with(QStringLiteral("pens")).size() >= 1);
        QVERIFY(shortcodes_starting_with(QStringLiteral("zzz_")).empty());
    }

    void applies_a_skin_tone_to_every_person()
    {
        const Emoji& wave = *find_shortcode(QStringLiteral("wave"));
        QCOMPARE(text(with_skin_tone(wave, 3)), QString::fromUtf8("👋🏽"));
        QCOMPARE(&with_skin_tone(wave, 0), &wave);

        const Emoji& handshake = *find_shortcode(QStringLiteral("handshake"));
        QCOMPARE(text(with_skin_tone(handshake, 5)), QString::fromUtf8("🤝🏿"));

        const Emoji& pensive = *find_shortcode(QStringLiteral("pensive"));
        QCOMPARE(&with_skin_tone(pensive, 2), &pensive);
    }

    void completes_a_shortcode_after_two_characters()
    {
        auto typed = typed_shortcode(QStringLiteral("hello :pe"));
        QVERIFY(typed);
        QCOMPARE(typed->start, 6);
        QCOMPARE(typed->name, QStringLiteral("pe"));
        QVERIFY(!typed->closed);

        QVERIFY(!typed_shortcode(QStringLiteral("hello :p")));
        QVERIFY(!typed_shortcode(QStringLiteral("hello :")));
        QVERIFY(typed_shortcode(QStringLiteral(":PEN"))->name == QStringLiteral("pen"));
        QVERIFY(typed_shortcode(QStringLiteral("(:pen")));
    }

    void converts_a_closed_known_shortcode_only()
    {
        auto typed = typed_shortcode(QStringLiteral("a :pensive:"));
        QVERIFY(typed);
        QVERIFY(typed->closed);
        QCOMPARE(typed->name, QStringLiteral("pensive"));
        QCOMPARE(typed->start, 2);

        QVERIFY(typed_shortcode(QStringLiteral(":+1:"))->closed);
        QVERIFY(!typed_shortcode(QStringLiteral(":not_an_emoji:")));
    }

    void leaves_times_words_and_urls_alone()
    {
        QVERIFY(!typed_shortcode(QStringLiteral("at 12:30")));
        QVERIFY(!typed_shortcode(QStringLiteral("note:pen")));
        QVERIFY(!typed_shortcode(QStringLiteral("http://host:8080")));
        QVERIFY(!typed_shortcode(QStringLiteral("see https://example.com/:pensive:")));
        QVERIFY(!typed_shortcode(QStringLiteral("::pen")));
    }

    void leaves_code_alone()
    {
        QVERIFY(!typed_shortcode(QStringLiteral("`:pen")));
        QVERIFY(!typed_shortcode(QStringLiteral("a `b` and `:pensive:")));
        QVERIFY(typed_shortcode(QStringLiteral("`b` :pen")));

        QVERIFY(!typed_shortcode(QStringLiteral("```\nx\n:pen")));
        QVERIFY(!typed_shortcode(QStringLiteral("```c\n:pensive:")));
        QVERIFY(typed_shortcode(QStringLiteral("```\nx\n```\n:pen")));

        // Inline code ends with its line.
        QVERIFY(typed_shortcode(QStringLiteral("`open\n:pen")));
    }
};

QTEST_GUILESS_MAIN(EmojiTests)

#include "emoji_tests.moc"
