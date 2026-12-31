// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "emoji_panel.hpp"

#include "avatar.hpp"
#include "emoji.hpp"
#include "emoji_markup.hpp"
#include "emoji_preferences.hpp"
#include "guild_rail.hpp"
#include "quick.hpp"

#include <QGuiApplication>
#include <QUrl>

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace binguschat::ui {

namespace {

    // The tab for frequently used emoji, then one for each group.
    constexpr int FREQUENT = 0;
    constexpr int CATEGORY_COUNT = 10;

    // The guild's custom emoji, a section ahead of the others.
    constexpr int CUSTOM = 100;

    int category_of(emoji::Group group)
    {
        return static_cast<int>(group) + 1;
    }

    QString category_title(int category)
    {
        switch (category) {
        case FREQUENT:
            return qtTrId("emoji.frequently_used");
        case 1:
            return qtTrId("emoji.smileys_emotion");
        case 2:
            return qtTrId("emoji.people_body");
        case 3:
            return qtTrId("emoji.animals_nature");
        case 4:
            return qtTrId("emoji.food_drink");
        case 5:
            return qtTrId("emoji.travel_places");
        case 6:
            return qtTrId("emoji.activities");
        case 7:
            return qtTrId("emoji.objects");
        case 8:
            return qtTrId("emoji.symbols");
        default:
            return qtTrId("emoji.flags");
        }
    }

    const emoji::Emoji& raised_hand()
    {
        return *emoji::match_at(QStringLiteral("\u270B"), 0)->emoji;
    }

    QString category_icon(int category)
    {
        static const std::array<const char*, CATEGORY_COUNT> ICONS {
            "clock",
            "smile",
            "user",
            "feather",
            "coffee",
            "map",
            "award",
            "package",
            "heart",
            "flag",
        };

        if (category < 0) {
            return QStringLiteral("search");
        }

        if (category >= CATEGORY_COUNT) {
            return { };
        }

        return QString::fromLatin1(ICONS[static_cast<std::size_t>(category)]);
    }

    const emoji::Emoji& base_of(const emoji::Emoji& emoji)
    {
        const emoji::Emoji* base = &emoji;

        while (base->skin_tone && base != emoji::EMOJI.data()) {
            --base;
        }

        return *base;
    }

    // Every emoji that is not a skin tone variant, by group.
    const std::vector<const emoji::Emoji*>& group_emoji(emoji::Group group)
    {
        static const auto GROUPS = [] {
            std::array<std::vector<const emoji::Emoji*>, CATEGORY_COUNT> groups;

            for (const emoji::Emoji& emoji : emoji::EMOJI) {
                if (!emoji.skin_tone) {
                    groups[static_cast<std::size_t>(category_of(emoji.group))].push_back(&emoji);
                }
            }

            return groups;
        }();

        return GROUPS[static_cast<std::size_t>(category_of(group))];
    }

    const std::vector<QString>& lower_names()
    {
        static const auto NAMES = [] {
            std::vector<QString> names;
            names.reserve(emoji::EMOJI.size());

            for (const emoji::Emoji& emoji : emoji::EMOJI) {
                names.push_back(QString::fromUtf8(emoji.name.data(), static_cast<qsizetype>(emoji.name.size())).toLower());
            }

            return names;
        }();

        return NAMES;
    }

    // How well a query fits an emoji: lower is better, -1 for not at all.
    int rank(const emoji::Emoji& emoji, const QString& query, const QString& word_query, std::string_view query_utf8)
    {
        int best = -1;

        auto offer = [&](int value) {
            if (best < 0 || value < best) {
                best = value;
            }
        };

        for (std::string_view code : emoji::shortcodes(emoji)) {
            if (code == query_utf8) {
                offer(0);
            } else if (code.starts_with(query_utf8)) {
                offer(1);
            } else if (code.find(query_utf8) != std::string_view::npos) {
                offer(4);
            }
        }

        const QString& name = lower_names()[static_cast<std::size_t>(&emoji - emoji::EMOJI.data())];

        if (name.startsWith(query)) {
            offer(2);
        } else if (name.contains(word_query)) {
            offer(3);
        } else if (name.contains(query)) {
            offer(5);
        }

        return best;
    }

    QString name_of(const emoji::Emoji& emoji)
    {
        return QString::fromUtf8(emoji.name.data(), static_cast<qsizetype>(emoji.name.size()));
    }

    // How well a query fits a custom emoji's name: lower is better, -1 for not at all.
    int custom_rank(const core::Emoji& emoji, const QString& query)
    {
        QString name = QString::fromStdString(emoji.name).toLower();

        if (name == query) {
            return 0;
        }

        if (name.startsWith(query)) {
            return 1;
        }

        return name.contains(query) ? 4 : -1;
    }

} // namespace

CustomEmojis CustomEmojis::of(const GuildStatePtr& state, AvatarStore* avatars)
{
    if (!state || state->emojis.empty()) {
        return { };
    }

    QString origin = QString::fromStdString(state->origin);
    QString name = QString::fromStdString(state->name);
    QString hash = state->icon_hash ? QString::fromStdString(*state->icon_hash) : QString { };
    QString file = avatars != nullptr && !hash.isEmpty() ? avatars->guild_file(origin, hash) : QString { };

    return { .origin = origin,
        .guild_name = name,
        .initials = GuildRailModel::initials(name),
        .color = GuildRailModel::color_for(QString::fromStdString(state->guild_id)),
        .picture = file.isEmpty() ? QString { } : avatar_url(file, name, origin),
        .emojis = state->emojis,
        .avatars = avatars };
}

void EmojiLines::set_lines(std::vector<Line> lines)
{
    beginResetModel();
    lines_ = std::move(lines);
    endResetModel();
}

int EmojiLines::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(lines_.size());
}

QVariant EmojiLines::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return { };
    }

    const Line& line = lines_[static_cast<std::size_t>(index.row())];

    switch (role) {
    case HEADING:
        return line.heading;
    case TITLE:
        return line.title;
    case ICON:
        return line.icon;
    case CELLS:
        return line.cells;
    default:
        return { };
    }
}

QHash<int, QByteArray> EmojiLines::roleNames() const
{
    return { { HEADING, "heading" }, { TITLE, "title" }, { ICON, "icon" }, { CELLS, "cells" } };
}

EmojiChooser::EmojiChooser(QObject* parent)
    : QObject { parent }
    , lines_ { new EmojiLines { this } }
{
    rebuild();
}

EmojiLines* EmojiChooser::lines() const noexcept
{
    return lines_;
}

int EmojiChooser::columns() noexcept
{
    return COLUMNS;
}

QString EmojiChooser::query() const
{
    return query_;
}

void EmojiChooser::set_query(const QString& query)
{
    if (query != query_) {
        query_ = query;
        emit query_changed();
        rebuild();
    }
}

QVariantList EmojiChooser::categories() const
{
    QVariantList list;
    bool frequent = !EmojiPreferences::instance().frequent().empty();

    if (!custom_.emojis.empty()) {
        list.push_back(QVariantMap { { QStringLiteral("category"), CUSTOM }, { QStringLiteral("icon"), QString { } },
            { QStringLiteral("title"), custom_.guild_name }, { QStringLiteral("custom"), true }, { QStringLiteral("initials"), custom_.initials },
            { QStringLiteral("color"), custom_.color }, { QStringLiteral("picture"), custom_.picture } });
    }

    for (int category = frequent ? FREQUENT : FREQUENT + 1; category < CATEGORY_COUNT; ++category) {
        list.push_back(QVariantMap { { QStringLiteral("category"), category }, { QStringLiteral("icon"), category_icon(category) },
            { QStringLiteral("title"), category_title(category) } });
    }

    return list;
}

int EmojiChooser::category() const noexcept
{
    return category_;
}

int EmojiChooser::current() const noexcept
{
    return current_;
}

QString EmojiChooser::current_source() const
{
    const Item* item = item_at(current_);

    if (item == nullptr) {
        return { };
    }

    if (item->custom >= 0) {
        return picture_of(QString::fromStdString(custom_.emojis[static_cast<std::size_t>(item->custom)].hash), pictures_);
    }

    return EmojiMarkup::source(emoji::text(*item->emoji));
}

bool EmojiChooser::current_animated() const
{
    const Item* item = item_at(current_);
    return item != nullptr && item->custom >= 0 && custom_.emojis[static_cast<std::size_t>(item->custom)].animated;
}

// With a shortcode, the shortcode and the name under it; else the name alone.
QString EmojiChooser::current_title() const
{
    const Item* item = item_at(current_);

    if (item == nullptr) {
        return qtTrId("emoji.pick_emoji");
    }

    if (item->custom >= 0) {
        return QStringLiteral(":%1:").arg(QString::fromStdString(custom_.emojis[static_cast<std::size_t>(item->custom)].name));
    }

    const emoji::Emoji* emoji = item->emoji;

    std::span<const std::string_view> codes = emoji::shortcodes(base_of(*emoji));
    return codes.empty() ? name_of(*emoji) : QStringLiteral(":%1:").arg(QString::fromUtf8(codes.front().data(), static_cast<qsizetype>(codes.front().size())));
}

QString EmojiChooser::current_detail() const
{
    const Item* item = item_at(current_);

    if (item != nullptr && item->custom >= 0) {
        return custom_.guild_name;
    }

    const emoji::Emoji* emoji = item != nullptr ? item->emoji : nullptr;
    return emoji && !emoji::shortcodes(base_of(*emoji)).empty() ? name_of(*emoji) : QString { };
}

int EmojiChooser::tone() const noexcept
{
    return EmojiPreferences::instance().skin_tone();
}

QVariantList EmojiChooser::tones() const
{
    static const std::array<const char*, 6> NAMES {
        QT_TRID_NOOP("emoji.default_skin_tone"),
        QT_TRID_NOOP("emoji.light_skin_tone"),
        QT_TRID_NOOP("emoji.medium_light_skin_tone"),
        QT_TRID_NOOP("emoji.medium_skin_tone"),
        QT_TRID_NOOP("emoji.medium_dark_skin_tone"),
        QT_TRID_NOOP("emoji.dark_skin_tone"),
    };

    QVariantList list;

    for (int tone = 0; tone <= 5; ++tone) {
        list.push_back(QVariantMap { { QStringLiteral("source"), EmojiMarkup::source(emoji::text(emoji::with_skin_tone(raised_hand(), tone))) },
            { QStringLiteral("title"), qtTrId(NAMES[static_cast<std::size_t>(tone)]) } });
    }

    return list;
}

int EmojiChooser::pictures() const noexcept
{
    return pictures_;
}

QString EmojiChooser::picture_of(const QString& hash, int) const
{
    QString file = custom_.avatars != nullptr ? custom_.avatars->emoji_file(custom_.origin, hash) : QString { };
    return file.isEmpty() ? QString { } : QUrl::fromLocalFile(file).toString();
}

void EmojiChooser::reset(CustomEmojis custom)
{
    if (custom_.avatars != custom.avatars) {
        if (custom_.avatars != nullptr) {
            disconnect(custom_.avatars, &AvatarStore::emoji_changed, this, nullptr);
        }

        if (custom.avatars != nullptr) {
            connect(custom.avatars, &AvatarStore::emoji_changed, this, [this] {
                ++pictures_;
                emit pictures_changed();
            });
        }
    }

    custom_ = std::move(custom);

    if (!query_.isEmpty()) {
        query_.clear();
        emit query_changed();
    }

    rebuild();
    emit opened();
}

int EmojiChooser::line_of_category(int category)
{
    set_query({ });

    auto found = std::ranges::find(sections_, category, &Section::category);
    return found == sections_.end() ? -1 : found->heading_line;
}

void EmojiChooser::top_line_changed(int line)
{
    int category = query_.trimmed().isEmpty() && line >= 0 && line < static_cast<int>(line_categories_.size())
        ? line_categories_[static_cast<std::size_t>(line)]
        : -1;

    if (category != category_) {
        category_ = category;
        emit changed();
    }
}

void EmojiChooser::rebuild()
{
    EmojiPreferences& preferences = EmojiPreferences::instance();
    QString query = query_.trimmed().toLower();

    if (query.startsWith(u':')) {
        query.remove(0, 1);
    }

    if (query.endsWith(u':')) {
        query.chop(1);
    }

    sections_.clear();

    auto standard = [](const std::vector<const emoji::Emoji*>& emoji) {
        std::vector<Item> items;
        items.reserve(emoji.size());

        for (const emoji::Emoji* entry : emoji) {
            items.push_back({ entry, -1 });
        }

        return items;
    };

    if (query.isEmpty()) {
        if (!custom_.emojis.empty()) {
            Section section { CUSTOM, custom_.guild_name, { } };

            for (std::size_t i = 0; i < custom_.emojis.size(); ++i) {
                section.emoji.push_back({ nullptr, static_cast<int>(i) });
            }

            sections_.push_back(std::move(section));
        }

        if (!preferences.frequent().empty()) {
            sections_.push_back({ FREQUENT, category_title(FREQUENT), standard(preferences.frequent()) });
        }

        for (int category = 1; category < CATEGORY_COUNT; ++category) {
            Section section { category, category_title(category), { } };

            for (const emoji::Emoji* emoji : group_emoji(static_cast<emoji::Group>(category - 1))) {
                section.emoji.push_back({ &emoji::with_skin_tone(*emoji, preferences.skin_tone()), -1 });
            }

            sections_.push_back(std::move(section));
        }
    } else {
        std::string utf8 = query.toStdString();
        QString word_query = QLatin1Char(' ') + query;
        std::vector<std::pair<int, Item>> found;

        for (std::size_t i = 0; i < custom_.emojis.size(); ++i) {
            if (int fit = custom_rank(custom_.emojis[i], query); fit >= 0) {
                found.emplace_back(fit, Item { nullptr, static_cast<int>(i) });
            }
        }

        for (const emoji::Emoji& emoji : emoji::EMOJI) {
            if (emoji.skin_tone) {
                continue;
            }

            if (int fit = rank(emoji, query, word_query, utf8); fit >= 0) {
                found.emplace_back(fit, Item { &emoji, -1 });
            }
        }

        std::ranges::stable_sort(found, { }, &std::pair<int, Item>::first);

        Section section { -1, found.empty() ? qtTrId("emoji.no_emoji_found") : qtTrId("emoji.search_results"), { } };

        for (const auto& [fit, item] : found) {
            section.emoji.push_back(item.custom >= 0 ? item : Item { &emoji::with_skin_tone(*item.emoji, preferences.skin_tone()), -1 });
        }

        sections_.push_back(std::move(section));
    }

    std::vector<EmojiLines::Line> lines;
    emoji_.clear();
    line_categories_.clear();

    for (Section& section : sections_) {
        section.first = static_cast<int>(emoji_.size());
        section.heading_line = static_cast<int>(lines.size());
        lines.push_back({ true, section.title, category_icon(section.category), { } });
        line_categories_.push_back(section.category);

        for (std::size_t start = 0; start < section.emoji.size(); start += COLUMNS) {
            QVariantList cells;

            for (std::size_t i = start; i < std::min(section.emoji.size(), start + COLUMNS); ++i) {
                const Item& item = section.emoji[i];

                if (item.custom >= 0) {
                    const core::Emoji& custom = custom_.emojis[static_cast<std::size_t>(item.custom)];
                    cells.push_back(QVariantMap { { QStringLiteral("index"), static_cast<int>(emoji_.size()) }, { QStringLiteral("source"), QString { } },
                        { QStringLiteral("custom"), true }, { QStringLiteral("hash"), QString::fromStdString(custom.hash) },
                        { QStringLiteral("name"), QString::fromStdString(custom.name) }, { QStringLiteral("animated"), custom.animated } });
                } else {
                    cells.push_back(QVariantMap { { QStringLiteral("index"), static_cast<int>(emoji_.size()) },
                        { QStringLiteral("source"), EmojiMarkup::source(emoji::text(*item.emoji)) }, { QStringLiteral("custom"), false },
                        { QStringLiteral("hash"), QString { } }, { QStringLiteral("name"), name_of(*item.emoji) }, { QStringLiteral("animated"), false } });
                }

                emoji_.push_back(item);
            }

            lines.push_back({ false, { }, { }, std::move(cells) });
            line_categories_.push_back(section.category);
        }
    }

    lines_->set_lines(std::move(lines));

    // A search puts its best match in focus, for Enter.
    set_current(!query.isEmpty() && !emoji_.empty() ? 0 : -1);

    category_ = query.isEmpty() && !sections_.empty() ? sections_.front().category : -1;
    emit changed();
    emit rebuilt();
}

const EmojiChooser::Item* EmojiChooser::item_at(int index) const
{
    return index >= 0 && index < static_cast<int>(emoji_.size()) ? &emoji_[static_cast<std::size_t>(index)] : nullptr;
}

int EmojiChooser::section_of(int index) const
{
    int found = 0;

    for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
        if (sections_[static_cast<std::size_t>(i)].first <= index) {
            found = i;
        }
    }

    return found;
}

int EmojiChooser::line_of(int index) const
{
    const Section& section = sections_[static_cast<std::size_t>(section_of(index))];
    return section.heading_line + 1 + (index - section.first) / COLUMNS;
}

void EmojiChooser::set_current(int index)
{
    if (index != current_) {
        current_ = index;
        emit current_changed();
    }
}

void EmojiChooser::point_at(int index)
{
    if (item_at(index) != nullptr) {
        set_current(index);
    }
}

void EmojiChooser::pick(int index, bool keep_open)
{
    const Item* item = item_at(index);

    if (item == nullptr) {
        return;
    }

    if (item->custom >= 0) {
        const core::Emoji& custom = custom_.emojis[static_cast<std::size_t>(item->custom)];
        emit chosen(QStringLiteral("<:%1:%2>").arg(QString::fromStdString(custom.name), QString::fromStdString(custom.id)), keep_open);
    } else {
        EmojiPreferences::instance().used(*item->emoji);
        emit chosen(emoji::text(*item->emoji), keep_open);
    }

    if (!keep_open) {
        emit close_requested();
    }
}

void EmojiChooser::pick_current(bool keep_open)
{
    pick(current_, keep_open);
}

void EmojiChooser::choose_tone(int tone)
{
    EmojiPreferences::instance().set_skin_tone(tone);
    rebuild();
}

QVariantMap EmojiChooser::move(int key)
{
    auto reveal = [this](int index) {
        const Section& section = sections_[static_cast<std::size_t>(section_of(index))];

        // On a section's first row, its heading comes into view with it.
        bool first_row = index - section.first < COLUMNS;
        return QVariantMap { { QStringLiteral("heading"), first_row ? section.heading_line : -1 }, { QStringLiteral("row"), line_of(index) } };
    };

    if (emoji_.empty()) {
        return { };
    }

    // Nothing in focus yet: the first emoji.
    if (item_at(current_) == nullptr) {
        set_current(0);
        return reveal(0);
    }

    int count = static_cast<int>(sections_.size());
    int section = section_of(current_);
    int position = current_ - sections_[static_cast<std::size_t>(section)].first;
    int column = position % COLUMNS;

    auto size_of = [this](int target) { return static_cast<int>(sections_[static_cast<std::size_t>(target)].emoji.size()); };

    // The emoji in `wanted_column` of a section's last or first row, or the nearest one it has.
    auto in_section = [&](int target, int wanted_column, bool from_end) {
        int size = size_of(target);

        if (from_end) {
            int last_row_start = ((size - 1) / COLUMNS) * COLUMNS;
            return std::min(last_row_start + wanted_column, size - 1);
        }

        return std::min(wanted_column, size - 1);
    };

    int target_section = section;
    int target = position;

    switch (key) {
    case Qt::Key_Left:
        if (position > 0) {
            target = position - 1;
        } else if (int previous = section - 1; previous >= 0 && size_of(previous) > 0) {
            target_section = previous;
            target = size_of(previous) - 1;
        }

        break;
    case Qt::Key_Right:
        if (position + 1 < size_of(section)) {
            target = position + 1;
        } else if (int next = section + 1; next < count && size_of(next) > 0) {
            target_section = next;
            target = 0;
        }

        break;
    case Qt::Key_Up:
    case Qt::Key_PageUp:
        for (int i = 0; i < (key == Qt::Key_PageUp ? PAGE_ROWS : 1); ++i) {
            if (target >= COLUMNS) {
                target -= COLUMNS;
            } else if (int previous = target_section - 1; previous >= 0 && size_of(previous) > 0) {
                target_section = previous;
                target = in_section(previous, column, true);
            } else {
                break;
            }
        }

        break;
    case Qt::Key_Down:
    case Qt::Key_PageDown:
        for (int i = 0; i < (key == Qt::Key_PageDown ? PAGE_ROWS : 1); ++i) {
            int size = size_of(target_section);

            if (target + COLUMNS < size) {
                target += COLUMNS;
            } else if (target / COLUMNS < (size - 1) / COLUMNS) {
                target = size - 1;
            } else if (int next = target_section + 1; next < count && size_of(next) > 0) {
                target_section = next;
                target = in_section(next, column, false);
            } else {
                break;
            }
        }

        break;
    default:
        break;
    }

    int index = sections_[static_cast<std::size_t>(target_section)].first + target;
    set_current(index);
    return reveal(index);
}

EmojiPicker::EmojiPicker(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , chooser_ { new EmojiChooser { this } }
    , gifs_ { new GifChooser { bridge, this } }
{
    connect(chooser_, &EmojiChooser::chosen, this, [this](const QString& text, bool keep_open) {
        if (receiver_ != nullptr && chosen_) {
            chosen_(text, keep_open);
        }
    });

    connect(chooser_, &EmojiChooser::close_requested, this, [this] { set_shown(false); });

    connect(gifs_, &GifChooser::chosen, this, [this](const GifInfo& gif) {
        set_shown(false);

        if (receiver_ != nullptr && gif_chosen_) {
            gif_chosen_(gif);
        }
    });
}

void EmojiPicker::open(QPointF corner, bool from_right, QObject* receiver, CustomEmojis custom, Chosen chosen, GifChosen gif_chosen, bool at_gifs)
{
    chooser_->reset(std::move(custom));
    corner_ = corner;
    from_right_ = from_right;
    receiver_ = receiver;
    chosen_ = std::move(chosen);
    gif_chosen_ = std::move(gif_chosen);
    at_gifs_ = at_gifs;
    shown_ = true;
    emit shown_changed();
}

void EmojiPicker::set_shown(bool shown)
{
    if (shown != shown_) {
        shown_ = shown;
        emit shown_changed();
    }
}

} // namespace binguschat::ui
