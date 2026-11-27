// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "search_query.hpp"

#include "message_model.hpp"

#include <QCoreApplication>
#include <QRegularExpression>

#include <utility>

namespace binguschat::ui {

namespace {

    // Whitespace-separated words; spaces inside double quotes do not separate.
    QStringList tokens(const QString& input)
    {
        QStringList words;
        QString current;
        bool quoted = false;

        for (QChar c : input) {
            if (c == u'"') {
                quoted = !quoted;
            }

            if (c.isSpace() && !quoted) {
                if (!current.isEmpty()) {
                    words.push_back(std::exchange(current, QString { }));
                }

                continue;
            }

            current += c;
        }

        if (!current.isEmpty()) {
            words.push_back(current);
        }

        return words;
    }

    QString unquoted(QString value)
    {
        value.remove(u'"');
        return value.trimmed();
    }

    QString tr(const char* text)
    {
        return QCoreApplication::translate("SearchQuery", text);
    }

    bool same(const QString& a, const QString& b)
    {
        return a.compare(b, Qt::CaseInsensitive) == 0;
    }

    void add_once(QStringList& list, const QString& id, const QString& error)
    {
        if (error.isEmpty() && !list.contains(id)) {
            list.push_back(id);
        }
    }

    // One member by username, else by name as shown; empty (with `error` set) when none or several match.
    QString find_member(const core::GuildState* state, QString name, QString& error)
    {
        if (name.startsWith(u'@')) {
            name.remove(0, 1);
        }

        auto matching = [&](auto&& matches) {
            QStringList ids;

            if (state != nullptr) {
                for (const auto& member : state->members) {
                    if (matches(member)) {
                        ids.push_back(QString::fromStdString(member.id));
                    }
                }
            }

            return ids;
        };

        QStringList ids = matching([&](const core::Member& member) { return member.username && same(QString::fromStdString(*member.username), name); });

        if (ids.isEmpty()) {
            ids = matching([&](const core::Member& member) { return same(member_name(member), name); });
        }

        if (ids.isEmpty()) {
            error = tr("No member is named %1.").arg(name);
            return { };
        }

        if (ids.size() > 1) {
            error = tr("More than one member is named %1.").arg(name);
            return { };
        }

        return ids.front();
    }

    QString find_channel(const core::GuildState* state, QString name, QString& error)
    {
        if (name.startsWith(u'#')) {
            name.remove(0, 1);
        }

        if (state != nullptr) {
            for (const auto& channel : state->channels) {
                if (same(QString::fromStdString(channel.name), name)) {
                    return QString::fromStdString(channel.id);
                }
            }
        }

        error = tr("No channel is named %1.").arg(name);
        return { };
    }

} // namespace

bool SearchQuery::empty() const
{
    return text.isEmpty() && author_ids.isEmpty() && channel_ids.isEmpty() && mentions.isEmpty() && !has;
}

SearchQuery parse_search(const QString& input, const core::GuildState* state)
{
    static const QRegularExpression FILTER { QStringLiteral("^(from|in|has|mentions):(.*)$"), QRegularExpression::CaseInsensitiveOption };

    SearchQuery query;
    QStringList words;

    for (const QString& token : tokens(input)) {
        auto match = FILTER.match(token);

        if (!match.hasMatch()) {
            words.push_back(token);
            continue;
        }

        QString key = match.captured(1).toLower();
        QString value = unquoted(match.captured(2));
        QString error;

        if (value.isEmpty()) {
            query.error = tr("%1: needs a value.").arg(key);
            return query;
        }

        if (key == QStringLiteral("from")) {
            QString id = find_member(state, value, error);
            add_once(query.author_ids, id, error);
        } else if (key == QStringLiteral("mentions")) {
            QString id = find_member(state, value, error);
            add_once(query.mentions, id, error);
        } else if (key == QStringLiteral("in")) {
            QString id = find_channel(state, value, error);
            add_once(query.channel_ids, id, error);
        } else if (same(value, QStringLiteral("image"))) {
            query.has = core::SearchHas::IMAGE;
        } else if (same(value, QStringLiteral("file")) || same(value, QStringLiteral("attachment"))) {
            query.has = core::SearchHas::ATTACHMENT;
        } else {
            error = tr("has: takes image or file.");
        }

        if (!error.isEmpty()) {
            query.error = error;
            return query;
        }
    }

    query.text = words.join(u' ');
    return query;
}

QStringList search_terms(const QString& text)
{
    QStringList terms;

    for (QString word : tokens(text)) {
        if (word.startsWith(u'-') || word == QStringLiteral("OR")) {
            continue;
        }

        word = unquoted(word);

        if (word.isEmpty()) {
            continue;
        }

        terms.push_back(word);
    }

    return terms;
}

} // namespace binguschat::ui
