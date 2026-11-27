// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "markdown.hpp"

#include <QTest>

using namespace binguschat::ui::markdown;

namespace {

Document parsed(const QString& content)
{
    return parse(content, [](const QString& id) { return id == QStringLiteral("m1") ? QStringLiteral("@Lena") : QStringLiteral("@Unknown"); });
}

// The runs of the first block as "text:style" pairs.
QStringList runs_of(const QString& content)
{
    QStringList runs;

    for (const Run& run : parsed(content).at(0).runs) {
        runs.push_back(run.text + u':' + QString::number(run.style));
    }

    return runs;
}

} // namespace

class MarkdownTests : public QObject {
    Q_OBJECT

private slots:
    void plain_text_is_one_paragraph_as_written()
    {
        Document document = parsed(QStringLiteral("hello\n\nworld *"));
        QCOMPARE(document.size(), 1U);
        QCOMPARE(plain_text(document), QStringLiteral("hello\n\nworld *"));
    }

    void inline_styles()
    {
        QCOMPARE(runs_of(QStringLiteral("a **b** *c* _d_ __e__ ~~f~~ ***g***")),
            (QStringList { "a :0", "b:1", " :0", "c:2", " :0", "d:2", " :0", "e:4", " :0", "f:8", " :0", "g:3" }));
        QCOMPARE(runs_of(QStringLiteral("**a *b* c**")), (QStringList { "a :1", "b:3", " c:1" }));
    }

    void unmatched_and_intraword_markers_stay_text()
    {
        QCOMPARE(runs_of(QStringLiteral("2 * 3 and **x")), (QStringList { "2 * 3 and **x:0" }));
        QCOMPARE(runs_of(QStringLiteral("snake_case_name")), (QStringList { "snake_case_name:0" }));
    }

    void code_stops_formatting()
    {
        QCOMPARE(runs_of(QStringLiteral("`**a**` **b**")), (QStringList { "**a**:16", " :0", "b:1" }));
        QCOMPARE(runs_of(QStringLiteral("**a `b**` c")), (QStringList { "**a :0", "b**:16", " c:0" }));
    }

    void escapes()
    {
        QCOMPARE(runs_of(QStringLiteral("\\*a\\* \\\\")), (QStringList { "*a* \\:0" }));
    }

    void links()
    {
        Document document = parsed(QStringLiteral("see https://example.com/a_b. and [docs](https://example.org) [x](ftp://nope)"));
        const auto& runs = document.at(0).runs;

        QCOMPARE(runs.at(1).url, QStringLiteral("https://example.com/a_b"));
        QVERIFY(!runs.at(1).masked);
        QCOMPARE(runs.at(2).text, QStringLiteral(". and "));
        QCOMPARE(runs.at(3).text, QStringLiteral("docs"));
        QCOMPARE(runs.at(3).url, QStringLiteral("https://example.org"));
        QVERIFY(runs.at(3).masked);
        QCOMPARE(runs.at(4).text, QStringLiteral(" [x](ftp://nope)"));
        QVERIFY(runs.at(4).url.isEmpty());
    }

    void spoilers_are_numbered()
    {
        Document document = parsed(QStringLiteral("||a|| b ||c **d**||"));
        const auto& runs = document.at(0).runs;

        QCOMPARE(runs.at(0).spoiler, 0);
        QCOMPARE(runs.at(1).spoiler, -1);
        QCOMPARE(runs.at(2).spoiler, 1);
        QCOMPARE(runs.at(3).spoiler, 1);
    }

    void mentions_work_inside_formatting()
    {
        Document document = parsed(QStringLiteral("**hi <@m1>**"));
        QCOMPARE(plain_text(document), QStringLiteral("hi @Lena"));
        QCOMPARE(document.at(0).runs.at(1).style, BOLD | MENTION);
    }

    void blocks()
    {
        Document document = parsed(QStringLiteral("# One\n## Two\n### Three\n-# small\nplain\n- a\n  * b\n1. c"));
        QCOMPARE(document.size(), 8U);
        QCOMPARE(document[0].level, 1);
        QCOMPARE(document[2].level, 3);
        QVERIFY(document[3].kind == Block::Kind::SUBTEXT);
        QVERIFY(document[4].kind == Block::Kind::PARAGRAPH);
        QCOMPARE(document[6].level, 1);
        QCOMPARE(document[7].number, 1);
        QCOMPARE(plain_text(document), QStringLiteral("One\nTwo\nThree\nsmall\nplain\n- a\n  - b\n1. c"));
    }

    void quotes()
    {
        Document document = parsed(QStringLiteral("> a\nb\n>>> c\nd"));
        QCOMPARE(document.size(), 3U);
        QVERIFY(document[0].quote && !document[1].quote);
        QVERIFY(document[2].quote && document[2].runs.at(0).text == QStringLiteral("c\nd"));
    }

    void fenced_code_is_not_formatted()
    {
        Document document = parsed(QStringLiteral("```cpp\n**a**\nb\n```\nafter"));
        QCOMPARE(document.size(), 2U);
        QVERIFY(document[0].kind == Block::Kind::CODE);
        QCOMPARE(document[0].runs.at(0).text, QStringLiteral("**a**\nb"));

        // Without a closing fence it is text.
        QCOMPARE(parsed(QStringLiteral("```x\ny")).at(0).kind, Block::Kind::PARAGRAPH);
    }
};

QTEST_APPLESS_MAIN(MarkdownTests)

#include "markdown_tests.moc"
