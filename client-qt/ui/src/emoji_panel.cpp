// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "emoji_panel.hpp"

#include "emoji.hpp"
#include "emoji_markup.hpp"
#include "emoji_preferences.hpp"
#include "quick.hpp"

#include <QGuiApplication>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWidget>
#include <QScreen>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <array>
#include <string>

namespace binguschat::ui {

namespace {

    // The tab for frequently used emoji, then one for each group.
    constexpr int FREQUENT = 0;
    constexpr int CATEGORY_COUNT = 10;

    int category_of(emoji::Group group)
    {
        return static_cast<int>(group) + 1;
    }

    QString category_title(int category)
    {
        switch (category) {
        case FREQUENT:
            return EmojiChooser::tr("Frequently Used");
        case 1:
            return EmojiChooser::tr("Smileys & Emotion");
        case 2:
            return EmojiChooser::tr("People & Body");
        case 3:
            return EmojiChooser::tr("Animals & Nature");
        case 4:
            return EmojiChooser::tr("Food & Drink");
        case 5:
            return EmojiChooser::tr("Travel & Places");
        case 6:
            return EmojiChooser::tr("Activities");
        case 7:
            return EmojiChooser::tr("Objects");
        case 8:
            return EmojiChooser::tr("Symbols");
        default:
            return EmojiChooser::tr("Flags");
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

        return category < 0 ? QStringLiteral("search") : QString::fromLatin1(ICONS[static_cast<std::size_t>(category)]);
    }

    // The emoji a skin tone variant belongs to.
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

} // namespace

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
    const emoji::Emoji* emoji = emoji_at(current_);
    return emoji ? EmojiMarkup::source(emoji::text(*emoji)) : QString { };
}

// With a shortcode, the shortcode and the name under it; else the name alone.
QString EmojiChooser::current_title() const
{
    const emoji::Emoji* emoji = emoji_at(current_);

    if (emoji == nullptr) {
        return tr("Pick an emoji");
    }

    std::span<const std::string_view> codes = emoji::shortcodes(base_of(*emoji));
    return codes.empty() ? name_of(*emoji) : QStringLiteral(":%1:").arg(QString::fromUtf8(codes.front().data(), static_cast<qsizetype>(codes.front().size())));
}

QString EmojiChooser::current_detail() const
{
    const emoji::Emoji* emoji = emoji_at(current_);
    return emoji && !emoji::shortcodes(base_of(*emoji)).empty() ? name_of(*emoji) : QString { };
}

int EmojiChooser::tone() const noexcept
{
    return EmojiPreferences::instance().skin_tone();
}

QVariantList EmojiChooser::tones() const
{
    static const std::array<const char*, 6> NAMES {
        QT_TR_NOOP("Default skin tone"),
        QT_TR_NOOP("Light skin tone"),
        QT_TR_NOOP("Medium-light skin tone"),
        QT_TR_NOOP("Medium skin tone"),
        QT_TR_NOOP("Medium-dark skin tone"),
        QT_TR_NOOP("Dark skin tone"),
    };

    QVariantList list;

    for (int tone = 0; tone <= 5; ++tone) {
        list.push_back(QVariantMap { { QStringLiteral("source"), EmojiMarkup::source(emoji::text(emoji::with_skin_tone(raised_hand(), tone))) },
            { QStringLiteral("title"), tr(NAMES[static_cast<std::size_t>(tone)]) } });
    }

    return list;
}

void EmojiChooser::reset()
{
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

    if (query.isEmpty()) {
        if (!preferences.frequent().empty()) {
            sections_.push_back({ FREQUENT, category_title(FREQUENT), preferences.frequent() });
        }

        for (int category = 1; category < CATEGORY_COUNT; ++category) {
            Section section { category, category_title(category), { } };

            for (const emoji::Emoji* emoji : group_emoji(static_cast<emoji::Group>(category - 1))) {
                section.emoji.push_back(&emoji::with_skin_tone(*emoji, preferences.skin_tone()));
            }

            sections_.push_back(std::move(section));
        }
    } else {
        std::string utf8 = query.toStdString();
        QString word_query = QLatin1Char(' ') + query;
        std::vector<std::pair<int, const emoji::Emoji*>> found;

        for (const emoji::Emoji& emoji : emoji::EMOJI) {
            if (emoji.skin_tone) {
                continue;
            }

            if (int fit = rank(emoji, query, word_query, utf8); fit >= 0) {
                found.emplace_back(fit, &emoji);
            }
        }

        std::ranges::stable_sort(found, { }, &std::pair<int, const emoji::Emoji*>::first);

        Section section { -1, found.empty() ? tr("No emoji found") : tr("Search Results"), { } };

        for (const auto& [fit, emoji] : found) {
            section.emoji.push_back(&emoji::with_skin_tone(*emoji, preferences.skin_tone()));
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
                const emoji::Emoji* emoji = section.emoji[i];
                cells.push_back(QVariantMap { { QStringLiteral("index"), static_cast<int>(emoji_.size()) },
                    { QStringLiteral("source"), EmojiMarkup::source(emoji::text(*emoji)) }, { QStringLiteral("name"), name_of(*emoji) } });
                emoji_.push_back(emoji);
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

const emoji::Emoji* EmojiChooser::emoji_at(int index) const
{
    return index >= 0 && index < static_cast<int>(emoji_.size()) ? emoji_[static_cast<std::size_t>(index)] : nullptr;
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
    if (emoji_at(index) != nullptr) {
        set_current(index);
    }
}

void EmojiChooser::pick(int index, bool keep_open)
{
    const emoji::Emoji* emoji = emoji_at(index);

    if (emoji == nullptr) {
        return;
    }

    EmojiPreferences::instance().used(*emoji);
    emit chosen(emoji::text(*emoji), keep_open);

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
    if (emoji_at(current_) == nullptr) {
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

EmojiPanel::EmojiPanel(QWidget* parent)
    : QWidget { parent, Qt::Popup }
    , chooser_ { new EmojiChooser { this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    setObjectName("emoji_panel");
    setAttribute(Qt::WA_TranslucentBackground);

    quick_->setResizeMode(QQuickWidget::SizeViewToRootObject);
    quick_->setClearColor(Qt::transparent);
    quick_->setInitialProperties({ { QStringLiteral("chooser"), QVariant::fromValue(chooser_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("EmojiPanel"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    setFocusProxy(quick_);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    if (QQuickItem* root = quick_->rootObject()) {
        setFixedSize(qCeil(root->implicitWidth()), qCeil(root->implicitHeight()));
    }

    connect(chooser_, &EmojiChooser::chosen, this, &EmojiPanel::chosen);
    connect(chooser_, &EmojiChooser::close_requested, this, &QWidget::hide);
}

// The view goes before the chooser it shows.
EmojiPanel::~EmojiPanel()
{
    delete quick_;
}

void EmojiPanel::open_at(const QPoint& corner)
{
    chooser_->reset();

    QScreen* screen = QGuiApplication::screenAt(corner);
    QRect area = screen != nullptr ? screen->availableGeometry() : QRect { };
    QPoint top_left { corner.x(), corner.y() - height() };

    if (!area.isNull()) {
        top_left.setX(std::clamp(top_left.x(), area.left(), std::max(area.left(), area.right() - width() + 1)));
        top_left.setY(std::clamp(top_left.y(), area.top(), std::max(area.top(), area.bottom() - height() + 1)));
    }

    move(top_left);
    show();
}

void EmojiPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    quick_->setFocus();
    emit chooser_->opened();
}

} // namespace binguschat::ui
