// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "emoji_data.hpp"

#include <QHash>
#include <QObject>
#include <QString>

#include <vector>

namespace binguschat::ui {

// What the emoji panel remembers: the emoji used most, and the skin tone chosen. Shared by every
// panel; the window saves its changes as settings and restores them when they arrive.
class EmojiPreferences : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t MAX_RECENT = 24;

    [[nodiscard]] static EmojiPreferences& instance();

    // 0 is the default yellow; 1 to 5 are light to dark.
    [[nodiscard]] int skin_tone() const noexcept;
    void set_skin_tone(int tone);

    // Most used first.
    [[nodiscard]] const std::vector<const emoji::Emoji*>& frequent() const noexcept;
    void used(const emoji::Emoji& emoji);

    void restore(const QHash<QString, QString>& settings);

signals:
    void setting_changed(const QString& key, const QString& value);

private:
    EmojiPreferences() = default;

    std::vector<const emoji::Emoji*> frequent_;
    std::vector<int> counts_;
    int skin_tone_ = 0;
};

} // namespace binguschat::ui
