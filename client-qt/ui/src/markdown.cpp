// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "markdown.hpp"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <string_view>

namespace binguschat::ui::markdown {

namespace {

    // Formatting inside formatting stops here; deeper markers stay text.
    constexpr int MAX_DEPTH = 6;

    bool is_punctuation(QChar c)
    {
        return c.unicode() < 128 && c.isPrint() && !c.isLetterOrNumber() && !c.isSpace();
    }

    bool is_mention_id(QChar c)
    {
        return (c.unicode() < 128 && c.isLetterOrNumber()) || c == u'-';
    }

    bool is_emoji_name_character(QChar c)
    {
        return (c.unicode() < 128 && c.isLetterOrNumber()) || c == u'_';
    }

    bool is_emoji_id(QStringView id)
    {
        static const QRegularExpression PATTERN { QStringLiteral("^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$") };
        return PATTERN.matchView(id).hasMatch();
    }

    class InlineParser {
    public:
        InlineParser(const QString& text, const MentionName& mention_name, const EmojiName& emoji_name, int& spoilers)
            : text_ { text }
            , mention_name_ { mention_name }
            , emoji_name_ { emoji_name }
            , spoilers_ { spoilers }
        {
        }

        std::vector<Run> parse()
        {
            parse(0, text_.size(), Context { });
            return std::move(runs_);
        }

    private:
        struct Context {
            unsigned style = 0;
            QString url;
            bool masked = false;
            int spoiler = -1;
            int depth = 0;
        };

        void parse(qsizetype from, qsizetype to, const Context& context)
        {
            qsizetype i = from;

            while (i < to) {
                QChar c = text_[i];

                if (c == u'\\' && i + 1 < to && is_punctuation(text_[i + 1])) {
                    append(QStringView { text_ }.mid(i + 1, 1), context);
                    i += 2;
                } else if (c == u'`') {
                    i = code(i, to, context);
                } else if (c == u'<' && mention(i, to, context)) {
                    i = mention_end_;
                } else if (c == u'<' && custom_emoji(i, to, context)) {
                    i = mention_end_;
                } else if ((c == u'h' || c == u'H') && bare_url(i, to, context)) {
                    i = url_end_;
                } else if (c == u'[' && masked_link(i, to, context)) {
                    i = link_end_;
                } else if (c == u'*' || c == u'_' || c == u'~' || c == u'|') {
                    i = emphasis(i, to, context);
                } else {
                    qsizetype end = plain_end(i + 1, to);

                    append(QStringView { text_ }.mid(i, end - i), context);
                    i = end;
                }
            }
        }

        // The end of the text that cannot start formatting, from `from`.
        qsizetype plain_end(qsizetype from, qsizetype to) const
        {
            while (from < to && !std::u16string_view { u"\\`<hH[*_~|" }.contains(text_[from].unicode())) {
                ++from;
            }

            return from;
        }

        void append(QStringView text, const Context& context, unsigned extra = 0)
        {
            unsigned style = context.style | extra;

            if (!runs_.empty()) {
                Run& last = runs_.back();

                if (last.style == style && last.url == context.url && last.masked == context.masked && last.spoiler == context.spoiler) {
                    last.text += text;
                    return;
                }
            }

            Run run = styled(text.toString(), style);
            run.url = context.url;
            run.masked = context.masked;
            run.spoiler = context.spoiler;
            runs_.push_back(std::move(run));
        }

        qsizetype run_length(qsizetype i, qsizetype to) const
        {
            qsizetype end = i;

            while (end < to && text_[end] == text_[i]) {
                ++end;
            }

            return end - i;
        }

        // The end of the code span that opens with the backticks at `i`, or -1.
        qsizetype code_end(qsizetype i, qsizetype to) const
        {
            qsizetype ticks = run_length(i, to);
            qsizetype j = i + ticks;

            while (j < to) {
                if (text_[j] == u'`') {
                    qsizetype length = run_length(j, to);

                    if (length == ticks) {
                        return j + length;
                    }

                    j += length;
                } else {
                    ++j;
                }
            }

            return -1;
        }

        qsizetype code(qsizetype i, qsizetype to, const Context& context)
        {
            qsizetype ticks = run_length(i, to);
            qsizetype end = code_end(i, to);

            if (end < 0) {
                append(QString(ticks, u'`'), context);
                return i + ticks;
            }

            append(text_.mid(i + ticks, end - ticks - i - ticks), context, CODE);
            return end;
        }

        bool mention(qsizetype i, qsizetype to, const Context& context)
        {
            if (i + 2 >= to || text_[i + 1] != u'@') {
                return false;
            }

            qsizetype end = i + 2;

            while (end < to && is_mention_id(text_[end])) {
                ++end;
            }

            if (end >= to || text_[end] != u'>' || end - (i + 2) < 1 || end - (i + 2) > 64) {
                return false;
            }

            append(mention_name_(text_.mid(i + 2, end - i - 2)), context, MENTION);
            mention_end_ = end + 1;
            return true;
        }

        // <:name:id>, shown as :name: and drawn as the guild's picture when the guild has it.
        bool custom_emoji(qsizetype i, qsizetype to, const Context& context)
        {
            if (i + 2 >= to || text_[i + 1] != u':') {
                return false;
            }

            qsizetype name_end = i + 2;

            while (name_end < to && is_emoji_name_character(text_[name_end])) {
                ++name_end;
            }

            qsizetype id_end = name_end + 1 + 36;

            if (name_end - (i + 2) < 2 || name_end - (i + 2) > 32 || id_end >= to || text_[name_end] != u':' || text_[id_end] != u'>' ||
                !is_emoji_id(QStringView { text_ }.mid(name_end + 1, 36))) {
                return false;
            }

            QString id = text_.mid(name_end + 1, 36);
            QString name = emoji_name_ ? emoji_name_(id) : QString { };
            QString shown = QStringLiteral(":%1:").arg(name.isEmpty() ? text_.mid(i + 2, name_end - i - 2) : name);

            if (name.isEmpty()) {
                append(shown, context);
            } else {
                Run run = styled(shown, context.style | CUSTOM_EMOJI);
                run.url = context.url;
                run.masked = context.masked;
                run.spoiler = context.spoiler;
                run.emoji = id;
                runs_.push_back(std::move(run));
            }

            mention_end_ = id_end + 1;
            return true;
        }

        static qsizetype scheme_length(QStringView text)
        {
            if (text.startsWith(u"https://", Qt::CaseInsensitive)) {
                return 8;
            }

            return text.startsWith(u"http://", Qt::CaseInsensitive) ? 7 : 0;
        }

        bool bare_url(qsizetype i, qsizetype to, const Context& context)
        {
            qsizetype scheme = scheme_length(QStringView { text_ }.mid(i, to - i));

            if (scheme == 0 || !context.url.isEmpty() || (i > 0 && text_[i - 1].isLetterOrNumber())) {
                return false;
            }

            qsizetype end = i + scheme;

            while (end < to && !text_[end].isSpace() && text_[end] != u'<') {
                ++end;
            }

            // Punctuation after a link belongs to the sentence, as does a closing bracket nothing opened.
            while (end > i + scheme) {
                QChar last = text_[end - 1];
                QStringView url = QStringView { text_ }.mid(i, end - i);

                bool sentence = QStringView { u".,;:!?'\"*_~|" }.contains(last);
                bool unopened = (last == u')' && url.count(u')') > url.count(u'(')) || (last == u']' && url.count(u']') > url.count(u'['));

                if (!sentence && !unopened) {
                    break;
                }

                --end;
            }

            if (end == i + scheme) {
                return false;
            }

            Context linked = context;
            linked.url = text_.mid(i, end - i);
            append(linked.url, linked);
            url_end_ = end;
            return true;
        }

        bool masked_link(qsizetype i, qsizetype to, const Context& context)
        {
            if (!context.url.isEmpty()) {
                return false;
            }

            qsizetype close = i + 1;

            while (close < to && text_[close] != u']') {
                if (text_[close] == u'[') {
                    return false;
                }

                close += text_[close] == u'\\' ? 2 : 1;
            }

            if (close + 1 >= to || text_[close + 1] != u'(') {
                return false;
            }

            qsizetype end = close + 2;
            int open = 0;

            while (end < to && (text_[end] != u')' || open > 0)) {
                open += text_[end] == u'(' ? 1 : text_[end] == u')' ? -1 : 0;
                ++end;
            }

            if (end >= to) {
                return false;
            }

            QString url = text_.mid(close + 2, end - close - 2);
            qsizetype scheme = scheme_length(url);

            if (scheme == 0 || url.size() == scheme || std::ranges::any_of(url, [](QChar c) { return c.isSpace(); })) {
                return false;
            }

            Context linked = context;
            linked.url = url;
            linked.masked = QStringView { text_ }.mid(i + 1, close - i - 1) != url;
            parse(i + 1, close, linked);
            link_end_ = end + 1;
            return true;
        }

        // A marker closing the one opened before `from`, or -1. Code spans and escapes are skipped.
        qsizetype find_closer(qsizetype from, qsizetype to, QChar marker, qsizetype length) const
        {
            qsizetype j = from;

            while (j < to) {
                QChar c = text_[j];

                if (c == u'\\') {
                    j += 2;
                } else if (c == u'`') {
                    qsizetype end = code_end(j, to);
                    j = end >= 0 ? end : j + run_length(j, to);
                } else if (c != marker) {
                    ++j;
                } else {
                    qsizetype run = run_length(j, to);

                    if (qsizetype found = closer_in(j, run, from, marker, length); found >= 0) {
                        return found;
                    }

                    j += run;
                }
            }

            return -1;
        }

        // Where in the run of `run` markers at `j` a closing marker of `length` starts, or -1.
        qsizetype closer_in(qsizetype j, qsizetype run, qsizetype from, QChar marker, qsizetype length) const
        {
            if (marker == u'~' || marker == u'|') {
                return run >= 2 && j > from ? j : -1;
            }

            // A pair inside is another formatting's.
            if (run < length || (length == 1 && run == 2)) {
                return -1;
            }

            qsizetype at = j + run - length;

            if (at <= from || text_[at - 1].isSpace()) {
                return -1;
            }

            if (marker == u'_' && at + length < text_.size() && text_[at + length].isLetterOrNumber()) {
                return -1;
            }

            return at;
        }

        // Formatting opened at `i`; returns where parsing goes on.
        qsizetype emphasis(qsizetype i, qsizetype to, const Context& context)
        {
            QChar marker = text_[i];
            qsizetype run = run_length(i, to);
            qsizetype length = marker == u'~' || marker == u'|' ? (run >= 2 ? 2 : 0) : std::min<qsizetype>(run, 3);

            bool opens = length > 0 && context.depth < MAX_DEPTH;

            if (opens && (marker == u'*' || marker == u'_')) {
                opens = i + length < to && !text_[i + length].isSpace();
            }

            if (opens && marker == u'_') {
                opens = i == 0 || !text_[i - 1].isLetterOrNumber();
            }

            qsizetype close = opens ? find_closer(i + length, to, marker, length) : -1;

            if (close < 0) {
                append(QString(run, marker), context);
                return i + run;
            }

            Context inner = context;
            ++inner.depth;

            if (marker == u'*') {
                inner.style |= length == 1 ? ITALIC : length == 2 ? BOLD : (BOLD | ITALIC);
            } else if (marker == u'_') {
                inner.style |= length == 1 ? ITALIC : length == 2 ? UNDERLINE : (UNDERLINE | ITALIC);
            } else if (marker == u'~') {
                inner.style |= STRIKE;
            } else {
                inner.style |= SPOILER;
                inner.spoiler = context.spoiler >= 0 ? context.spoiler : spoilers_++;
            }

            parse(i + length, close, inner);
            return close + length;
        }

        const QString& text_;
        const MentionName& mention_name_;
        const EmojiName& emoji_name_;
        int& spoilers_;
        std::vector<Run> runs_;

        // Where parsing goes on after a mention, a bare URL or a masked link.
        qsizetype mention_end_ = 0;
        qsizetype url_end_ = 0;
        qsizetype link_end_ = 0;
    };

    class BlockParser {
    public:
        BlockParser(const MentionName& mention_name, const EmojiName& emoji_name)
            : mention_name_ { mention_name }
            , emoji_name_ { emoji_name }
        {
        }

        Document parse(const QString& content)
        {
            QStringList lines = content.split(u'\n');

            for (QString& line : lines) {
                if (line.endsWith(u'\r')) {
                    line.chop(1);
                }
            }

            bool rest = false;

            for (qsizetype i = 0; i < lines.size(); ++i) {
                QString line = lines[i];
                bool single = false;

                if (!rest && line.startsWith(u">>> ")) {
                    flush();
                    rest = true;
                    line.remove(0, 4);
                } else if (!rest && line.startsWith(u"> ")) {
                    flush();
                    single = true;
                    line.remove(0, 2);
                }

                bool quote = rest || single;

                if (!single && code_block(lines, i, line, quote)) {
                    continue;
                }

                if (special(line, quote)) {
                    continue;
                }

                if (single) {
                    add({ .kind = Block::Kind::PARAGRAPH, .quote = true, .runs = inline_runs(line) });
                    continue;
                }

                if (paragraph_.isEmpty()) {
                    paragraph_quote_ = quote;
                }

                paragraph_.push_back(line);
            }

            flush();
            return std::move(document_);
        }

    private:
        std::vector<Run> inline_runs(const QString& text)
        {
            return InlineParser { text, mention_name_, emoji_name_, spoilers_ }.parse();
        }

        void add(Block block)
        {
            flush();
            document_.push_back(std::move(block));
        }

        void flush()
        {
            if (paragraph_.isEmpty()) {
                return;
            }

            QString text = paragraph_.join(u'\n');
            paragraph_.clear();
            document_.push_back({ .kind = Block::Kind::PARAGRAPH, .quote = paragraph_quote_, .runs = inline_runs(text) });
        }

        // A fenced block, when one closes later; `i` moves to its last line.
        bool code_block(const QStringList& lines, qsizetype& i, const QString& line, bool quote)
        {
            static const QRegularExpression LANGUAGE { QStringLiteral("^[\\w+#.-]+$") };

            if (!line.startsWith(u"```") || line.indexOf(u"```", 3) >= 0) {
                return false;
            }

            QString first = line.mid(3).trimmed();
            QStringList body;

            if (!first.isEmpty() && !LANGUAGE.match(first).hasMatch()) {
                body.push_back(first);
            }

            for (qsizetype j = i + 1; j < lines.size(); ++j) {
                qsizetype fence = lines[j].indexOf(u"```");

                if (fence < 0) {
                    body.push_back(lines[j]);
                    continue;
                }

                if (fence > 0) {
                    body.push_back(lines[j].left(fence));
                }

                add({ .kind = Block::Kind::CODE, .quote = quote, .runs = { styled(body.join(u'\n'), CODE) } });
                i = j;
                return true;
            }

            return false;
        }

        // Headings, subtext and list items: a block of their own.
        bool special(const QString& line, bool quote)
        {
            static const QRegularExpression ITEM { QStringLiteral("^( *)([-*]|\\d{1,9}\\.) +(\\S.*)$") };

            for (int level = 3; level >= 1; --level) {
                QString prefix = QString(level, u'#') + u' ';

                if (line.startsWith(prefix) && !line.mid(level + 1).trimmed().isEmpty()) {
                    add({ .kind = Block::Kind::HEADING, .level = level, .quote = quote, .runs = inline_runs(line.mid(level + 1)) });
                    return true;
                }
            }

            if (line.startsWith(u"-# ") && !line.mid(3).trimmed().isEmpty()) {
                add({ .kind = Block::Kind::SUBTEXT, .quote = quote, .runs = inline_runs(line.mid(3)) });
                return true;
            }

            QRegularExpressionMatch item = ITEM.match(line);

            if (!item.hasMatch()) {
                return false;
            }

            QString marker = item.captured(2);
            int number = marker.size() > 1 || marker[0].isDigit() ? marker.chopped(1).toInt() : 0;
            add({ .kind = Block::Kind::LIST_ITEM,
                .level = item.captured(1).size() >= 2 ? 1 : 0,
                .number = number,
                .quote = quote,
                .runs = inline_runs(item.captured(3)) });
            return true;
        }

        const MentionName& mention_name_;
        const EmojiName& emoji_name_;
        Document document_;
        QStringList paragraph_;
        bool paragraph_quote_ = false;
        int spoilers_ = 0;
    };

} // namespace

Document parse(const QString& content, const MentionName& mention_name, const EmojiName& emoji_name)
{
    return BlockParser { mention_name, emoji_name }.parse(content);
}

QString plain_text(const Document& document)
{
    QStringList blocks;

    for (const Block& block : document) {
        QString text;

        if (block.kind == Block::Kind::LIST_ITEM) {
            text = QString(block.level * 2, u' ') + (block.number > 0 ? QString::number(block.number) + QStringLiteral(". ") : QStringLiteral("- "));
        }

        for (const Run& run : block.runs) {
            text += run.text;
        }

        blocks.push_back(text);
    }

    return blocks.join(u'\n');
}

void mark_matches(Document& document, const QRegularExpression& pattern)
{
    if (pattern.pattern().isEmpty()) {
        return;
    }

    for (Block& block : document) {
        if (block.kind == Block::Kind::CODE) {
            continue;
        }

        std::vector<Run> runs;

        for (Run& run : block.runs) {
            if ((run.style & (CODE | CUSTOM_EMOJI)) != 0) {
                runs.push_back(std::move(run));
                continue;
            }

            qsizetype from = 0;

            for (const QRegularExpressionMatch& match : pattern.globalMatch(run.text)) {
                if (match.capturedLength() == 0) {
                    continue;
                }

                if (match.capturedStart() > from) {
                    Run before = run;
                    before.text = run.text.mid(from, match.capturedStart() - from);
                    runs.push_back(std::move(before));
                }

                Run found = run;
                found.text = match.captured();
                found.style |= BOLD;
                runs.push_back(std::move(found));
                from = match.capturedEnd();
            }

            if (from == 0) {
                runs.push_back(std::move(run));
            } else if (from < run.text.size()) {
                run.text = run.text.mid(from);
                runs.push_back(std::move(run));
            }
        }

        block.runs = std::move(runs);
    }
}

void mark_edited(Document& document, const QString& label)
{
    if (document.empty() || document.back().kind == Block::Kind::CODE) {
        document.push_back({ });
    }

    document.back().runs.push_back(styled(label, EDITED));
}

} // namespace binguschat::ui::markdown
