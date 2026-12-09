// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "emoji_preferences.hpp"

#include "emoji.hpp"

#include <QStringList>

#include <algorithm>

namespace binguschat::ui {

namespace {

    const QString FREQUENT_SETTING = QStringLiteral("emoji.frequent");
    const QString SKIN_TONE_SETTING = QStringLiteral("emoji.skin_tone");

} // namespace

EmojiPreferences& EmojiPreferences::instance()
{
    static EmojiPreferences preferences;
    return preferences;
}

int EmojiPreferences::skin_tone() const noexcept
{
    return skin_tone_;
}

void EmojiPreferences::set_skin_tone(int tone)
{
    tone = std::clamp(tone, 0, 5);

    if (tone != skin_tone_) {
        skin_tone_ = tone;
        emit setting_changed(SKIN_TONE_SETTING, QString::number(tone));
    }
}

const std::vector<const emoji::Emoji*>& EmojiPreferences::frequent() const noexcept
{
    return frequent_;
}

void EmojiPreferences::used(const emoji::Emoji& emoji)
{
    int count = 1;

    if (auto found = std::ranges::find(frequent_, &emoji); found != frequent_.end()) {
        auto index = found - frequent_.begin();
        count = counts_[static_cast<std::size_t>(index)] + 1;

        frequent_.erase(found);
        counts_.erase(counts_.begin() + index);
    } else if (frequent_.size() >= MAX_RECENT) {
        frequent_.pop_back();
        counts_.pop_back();
    }

    // Ahead of the emoji used as often, which were used before.
    auto place = std::ranges::find_if(counts_, [&](int other) { return other <= count; }) - counts_.begin();
    frequent_.insert(frequent_.begin() + place, &emoji);
    counts_.insert(counts_.begin() + place, count);

    QStringList tokens;

    for (std::size_t i = 0; i < frequent_.size(); ++i) {
        tokens.push_back(emoji::text(*frequent_[i]) + QLatin1Char('=') + QString::number(counts_[i]));
    }

    emit setting_changed(FREQUENT_SETTING, tokens.join(QLatin1Char(' ')));
}

void EmojiPreferences::restore(const QHash<QString, QString>& settings)
{
    skin_tone_ = std::clamp(settings.value(SKIN_TONE_SETTING).toInt(), 0, 5);

    frequent_.clear();
    counts_.clear();

    for (const QString& token : settings.value(FREQUENT_SETTING).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        qsizetype equals = token.lastIndexOf(u'=');
        int count = equals > 0 ? token.mid(equals + 1).toInt() : 0;
        QString text = token.left(equals);

        std::optional<emoji::Match> match = emoji::match_at(text, 0);

        if (count <= 0 || !match || match->length != text.size() || std::ranges::contains(frequent_, match->emoji)) {
            continue;
        }

        if (frequent_.size() < MAX_RECENT) {
            frequent_.push_back(match->emoji);
            counts_.push_back(count);
        }
    }
}

} // namespace binguschat::ui
