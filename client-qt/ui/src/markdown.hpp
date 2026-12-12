// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QRegularExpression>
#include <QString>

#include <functional>
#include <vector>

namespace binguschat::ui::markdown {

enum Style : unsigned {
    BOLD = 1,
    ITALIC = 2,
    UNDERLINE = 4,
    STRIKE = 8,
    CODE = 16,
    SPOILER = 32,
    MENTION = 64,
    EDITED = 128,

    // A custom emoji the guild has; the run's text is its name between colons.
    CUSTOM_EMOJI = 256,
};

struct Run {
    QString text;
    unsigned style = 0;

    // Set for links: http(s) only. `masked` when the shown text is not the URL itself.
    QString url;
    bool masked = false;

    // Runs of one spoiler share a number, unique in the document; -1 outside spoilers.
    int spoiler = -1;

    // For CUSTOM_EMOJI runs: the emoji's ID.
    QString emoji;

    bool operator==(const Run&) const = default;
};

[[nodiscard]] inline Run styled(QString text, unsigned style)
{
    Run run;
    run.text = std::move(text);
    run.style = style;
    return run;
}

struct Block {
    enum class Kind {
        PARAGRAPH,
        // `level` is 1 to 3.
        HEADING,
        SUBTEXT,
        // `level` is the nesting (0 or 1); `number` is 0 for bullets.
        LIST_ITEM,
        // One run holding the code as is.
        CODE,
    };

    Kind kind = Kind::PARAGRAPH;
    int level = 0;
    int number = 0;
    bool quote = false;
    std::vector<Run> runs;

    bool operator==(const Block&) const = default;
};

using Document = std::vector<Block>;

// The name to show for the member ID in a mention (<@id>).
using MentionName = std::function<QString(const QString& id)>;

// The current name of the guild's custom emoji with this ID (<:name:id>); empty when it has none.
// Unknown emoji are shown as :name:, plain text.
using EmojiName = std::function<QString(const QString& id)>;

[[nodiscard]] Document parse(const QString& content, const MentionName& mention_name, const EmojiName& emoji_name = { });

// The document as people read it: no markup, list markers kept.
[[nodiscard]] QString plain_text(const Document& document);

// Makes what `pattern` matches bold, outside code.
void mark_matches(Document& document, const QRegularExpression& pattern);

// Ends the last text block with `label` in the muted style, or adds a block for it.
void mark_edited(Document& document, const QString& label);

} // namespace binguschat::ui::markdown
