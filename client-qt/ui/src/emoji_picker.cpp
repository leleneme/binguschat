// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "emoji_picker.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"
#include "icons.hpp"
#include "style.hpp"

#include <QAbstractButton>
#include <QAbstractListModel>
#include <QAction>
#include <QApplication>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace binguschat::ui {

namespace {

    const QString FREQUENT_SETTING = QStringLiteral("emoji.frequent");
    const QString SKIN_TONE_SETTING = QStringLiteral("emoji.skin_tone");

    constexpr int COLUMNS = 10;
    constexpr int CELL = 42;
    constexpr int PICTURE = 28;
    constexpr int HEADER_HEIGHT = 30;
    constexpr int VISIBLE_ROWS = 8;

    constexpr int POPUP_WIDTH = 496;
    constexpr int POPUP_HEIGHT = 430;
    constexpr int MARGIN = 8;
    constexpr int GAP = 6;
    constexpr int TOP_ROW_HEIGHT = 28;
    constexpr int FOOTER_HEIGHT = 40;
    constexpr int CATEGORY_WIDTH = 40;
    constexpr int CATEGORY_HEIGHT = 30;
    constexpr int CATEGORY_ICON = 18;
    constexpr int HEADER_ICON = 14;
    constexpr int TONE_BUTTON = 22;
    constexpr int TONE_PICTURE = 20;

    // The tab for frequently used emoji, then one for each group.
    constexpr int FREQUENT = 0;
    constexpr int CATEGORY_COUNT = 10;

    constexpr int EMOJI_ROLE = Qt::UserRole + 1;
    constexpr int CATEGORY_ROLE = Qt::UserRole + 2;

    int category_of(emoji::Group group)
    {
        return static_cast<int>(group) + 1;
    }

    QString category_title(int category)
    {
        switch (category) {
        case FREQUENT:
            return EmojiPicker::tr("Frequently Used");
        case 1:
            return EmojiPicker::tr("Smileys & Emotion");
        case 2:
            return EmojiPicker::tr("People & Body");
        case 3:
            return EmojiPicker::tr("Animals & Nature");
        case 4:
            return EmojiPicker::tr("Food & Drink");
        case 5:
            return EmojiPicker::tr("Travel & Places");
        case 6:
            return EmojiPicker::tr("Activities");
        case 7:
            return EmojiPicker::tr("Objects");
        case 8:
            return EmojiPicker::tr("Symbols");
        default:
            return EmojiPicker::tr("Flags");
        }
    }

    const emoji::Emoji& find_emoji(const char* utf8)
    {
        return *emoji::match_at(QString::fromUtf8(utf8), 0)->emoji;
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

    void paint_highlight(QPainter& painter, const QWidget& widget, bool checked, bool hovered)
    {
        if (!checked && !hovered) {
            return;
        }

        QColor fill = widget.palette().color(checked ? QPalette::Highlight : QPalette::PlaceholderText);
        fill.setAlpha(checked ? 90 : 40);

        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF { widget.rect() }.adjusted(1, 1, -1, -1), 5, 5);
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

    struct Section {
        int category = 0;
        QString title;
        std::vector<const emoji::Emoji*> emoji;
    };

} // namespace

// One row for each section's heading and one for each emoji.
class EmojiModel : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;

    void set_sections(std::vector<Section> sections)
    {
        beginResetModel();

        sections_ = std::move(sections);
        rows_.clear();

        for (int i = 0; i < static_cast<int>(sections_.size()); ++i) {
            rows_.push_back({ i, -1 });

            for (int j = 0; j < static_cast<int>(sections_[static_cast<std::size_t>(i)].emoji.size()); ++j) {
                rows_.push_back({ i, j });
            }
        }

        endResetModel();
    }

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(rows_.size());
    }

    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid()) {
            return { };
        }

        Row row = rows_[static_cast<std::size_t>(index.row())];

        if (const emoji::Emoji* emoji = emoji_at(row)) {
            if (role == EMOJI_ROLE) {
                return QVariant::fromValue(reinterpret_cast<quintptr>(emoji));
            }

            return role == Qt::DisplayRole ? QVariant { QString::fromUtf8(emoji->name.data(), static_cast<qsizetype>(emoji->name.size())) } : QVariant { };
        }

        if (role == CATEGORY_ROLE) {
            return sections_[static_cast<std::size_t>(row.section)].category;
        }

        return role == Qt::DisplayRole ? QVariant { sections_[static_cast<std::size_t>(row.section)].title } : QVariant { };
    }

    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override
    {
        return is_heading(index.row()) ? Qt::NoItemFlags : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    [[nodiscard]] bool is_heading(int row) const
    {
        return row >= 0 && row < rowCount() && rows_[static_cast<std::size_t>(row)].position < 0;
    }

    [[nodiscard]] int section_count() const
    {
        return static_cast<int>(sections_.size());
    }

    [[nodiscard]] int section_of(int row) const
    {
        return rows_[static_cast<std::size_t>(row)].section;
    }

    [[nodiscard]] int category_of_section(int section) const
    {
        return sections_[static_cast<std::size_t>(section)].category;
    }

    [[nodiscard]] int section_for_category(int category) const
    {
        for (int i = 0; i < section_count(); ++i) {
            if (category_of_section(i) == category) {
                return i;
            }
        }

        return -1;
    }

    [[nodiscard]] int heading_row(int section) const
    {
        return first_row(section);
    }

    [[nodiscard]] int emoji_count(int section) const
    {
        return static_cast<int>(sections_[static_cast<std::size_t>(section)].emoji.size());
    }

    // The row of the emoji at `position` in a section.
    [[nodiscard]] int row_at(int section, int position) const
    {
        return first_row(section) + 1 + position;
    }

    [[nodiscard]] int position_of(int row) const
    {
        return rows_[static_cast<std::size_t>(row)].position;
    }

    [[nodiscard]] const emoji::Emoji* emoji_of(const QModelIndex& index) const
    {
        return index.isValid() ? emoji_at(rows_[static_cast<std::size_t>(index.row())]) : nullptr;
    }

private:
    struct Row {
        int section;
        int position;
    };

    [[nodiscard]] const emoji::Emoji* emoji_at(Row row) const
    {
        return row.position < 0 ? nullptr : sections_[static_cast<std::size_t>(row.section)].emoji[static_cast<std::size_t>(row.position)];
    }

    [[nodiscard]] int first_row(int section) const
    {
        int row = 0;

        for (int i = 0; i < section; ++i) {
            row += 1 + emoji_count(i);
        }

        return row;
    }

    std::vector<Section> sections_;
    std::vector<Row> rows_;
};

namespace {

    class EmojiDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            if (const auto* model = static_cast<const EmojiModel*>(index.model()); model != nullptr && model->is_heading(index.row())) {
                QColor color = option.palette.color(QPalette::PlaceholderText);
                QPixmap icon = feather_pixmap(category_icon(index.data(CATEGORY_ROLE).toInt()), HEADER_ICON, color, painter->device()->devicePixelRatioF());

                QRect area = option.rect.adjusted(8, 0, 0, -3);
                painter->drawPixmap(QRect { area.left(), area.bottom() - HEADER_ICON + 1, HEADER_ICON, HEADER_ICON }, icon);

                painter->save();

                if (option.font != heading_base_) {
                    heading_base_ = option.font;
                    heading_font_ = bold_font(scaled_font(option.font, 0.9));
                }

                painter->setFont(heading_font_);
                painter->setPen(color);
                painter->drawText(area.adjusted(HEADER_ICON + 6, 0, 0, 3), Qt::AlignLeft | Qt::AlignBottom, index.data().toString());
                painter->restore();
                return;
            }

            const auto* emoji = reinterpret_cast<const emoji::Emoji*>(index.data(EMOJI_ROLE).value<quintptr>());

            if (emoji == nullptr) {
                return;
            }

            if (option.state & QStyle::State_Selected) {
                QColor fill = option.palette.color(QPalette::Highlight);
                fill.setAlpha(90);

                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(fill);
                painter->drawRoundedRect(QRectF { option.rect }.adjusted(2, 2, -2, -2), 5, 5);
                painter->restore();
            }

            QRectF picture { 0, 0, PICTURE, PICTURE };
            picture.moveCenter(QRectF { option.rect }.center());
            emoji::draw(*painter, *emoji, picture);
        }

        [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            const auto* model = static_cast<const EmojiModel*>(index.model());
            bool heading = model != nullptr && model->is_heading(index.row());

            return heading ? QSize { COLUMNS * CELL, HEADER_HEIGHT } : QSize { CELL, CELL };
        }

    private:
        mutable QFont heading_base_;
        mutable QFont heading_font_;
    };

} // namespace

// A button that shows one emoji.
class PictureButton : public QAbstractButton {
public:
    PictureButton(const emoji::Emoji& emoji, int side, QWidget* parent)
        : QAbstractButton { parent }
        , emoji_ { &emoji }
        , side_ { side }
    {
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
    }

    void set_emoji(const emoji::Emoji& emoji)
    {
        emoji_ = &emoji;
        update();
    }

    [[nodiscard]] QSize sizeHint() const override
    {
        return { side_ + 10, side_ + 10 };
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter { this };
        painter.setRenderHint(QPainter::Antialiasing);

        paint_highlight(painter, *this, isChecked(), underMouse());
        painter.setOpacity(isEnabled() ? 1.0 : 0.4);

        QRectF picture { 0, 0, static_cast<qreal>(side_), static_cast<qreal>(side_) };
        picture.moveCenter(QRectF { rect() }.center());
        emoji::draw(painter, *emoji_, picture);
    }

private:
    const emoji::Emoji* emoji_;
    int side_;
};

// A button in the column of categories, showing a Feather icon.
class CategoryButton : public QAbstractButton {
public:
    CategoryButton(const QString& icon, QWidget* parent)
        : QAbstractButton { parent }
        , icon_ { icon }
    {
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(CATEGORY_WIDTH, CATEGORY_HEIGHT);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter { this };
        painter.setRenderHint(QPainter::Antialiasing);

        paint_highlight(painter, *this, isChecked(), underMouse());

        QColor color = palette().color(isChecked() || underMouse() ? QPalette::ButtonText : QPalette::PlaceholderText);
        QRect area { 0, 0, CATEGORY_ICON, CATEGORY_ICON };
        area.moveCenter(rect().center());

        painter.drawPixmap(area, feather_pixmap(icon_, CATEGORY_ICON, color, devicePixelRatioF()));
    }

private:
    QString icon_;
};

// A label that cuts its text short to the width it is given, and never asks for more.
class ElidedLabel : public QLabel {
public:
    explicit ElidedLabel(QWidget* parent)
        : QLabel { parent }
    {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    }

    void set_full_text(const QString& text)
    {
        full_ = text;
        elide();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QLabel::resizeEvent(event);
        elide();
    }

private:
    void elide()
    {
        setText(fontMetrics().elidedText(full_, Qt::ElideRight, width()));
    }

    QString full_;
};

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

EmojiPicker::EmojiPicker(QWidget* parent)
    : QFrame { parent, Qt::Popup }
{
    setObjectName("emoji_picker");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setFixedSize(POPUP_WIDTH, POPUP_HEIGHT);

    search_ = new QLineEdit { this };
    search_->setObjectName("search");
    search_->setPlaceholderText(tr("Search emoji"));
    search_->setClearButtonEnabled(true);
    search_->setFixedHeight(TOP_ROW_HEIGHT);
    search_->installEventFilter(this);
    setFocusProxy(search_);

    search_icon_ = search_->addAction(QIcon { }, QLineEdit::LeadingPosition);
    update_search_icon();

    const emoji::Emoji& hand = find_emoji("\xE2\x9C\x8B");

    tone_button_ = new PictureButton { hand, TONE_PICTURE, this };
    tone_button_->setCheckable(false);
    tone_button_->setFixedSize(TOP_ROW_HEIGHT, TOP_ROW_HEIGHT);
    tone_button_->setToolTip(tr("Skin tone"));
    connect(tone_button_, &QAbstractButton::clicked, this, &EmojiPicker::open_tone_chooser);

    auto* top_row = new QHBoxLayout;
    top_row->setSpacing(GAP);
    top_row->addWidget(search_, 1);
    top_row->addWidget(tone_button_);

    auto* category_column = new QVBoxLayout;
    category_column->setSpacing(2);

    for (int category = 0; category < CATEGORY_COUNT; ++category) {
        auto* button = new CategoryButton { category_icon(category), this };
        button->setToolTip(category_title(category));

        connect(button, &QAbstractButton::clicked, this, [this, category] { scroll_to_section(category); });
        category_column->addWidget(button);
        categories_.push_back(button);
    }

    category_column->addStretch();

    model_ = new EmojiModel { this };

    view_ = new QListView { this };
    view_->setObjectName("emoji_grid");
    view_->setModel(model_);
    view_->setItemDelegate(new EmojiDelegate { view_ });
    view_->setViewMode(QListView::IconMode);
    view_->setMovement(QListView::Static);
    view_->setResizeMode(QListView::Adjust);
    view_->setSpacing(0);
    view_->setUniformItemSizes(false);
    view_->setSelectionMode(QAbstractItemView::SingleSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    view_->setFocusPolicy(Qt::NoFocus);
    view_->setFrameShape(QFrame::NoFrame);
    view_->setMouseTracking(true);

    // Pointing at a cell half out of view leaves the list where it is; the keys scroll on their own.
    view_->setAutoScroll(false);
    view_->setBackgroundRole(QPalette::Window);
    view_->viewport()->setBackgroundRole(QPalette::Window);
    view_->verticalScrollBar()->setSingleStep(CELL / 2);

    // The scroll bar sits beside the columns; a width short of it would wrap them early.
    view_->verticalScrollBar()->ensurePolished();
    view_->setFixedWidth(COLUMNS * CELL + std::max(view_->verticalScrollBar()->sizeHint().width(), 12));

    auto* middle = new QHBoxLayout;
    middle->setSpacing(MARGIN);
    middle->addLayout(category_column);
    middle->addWidget(view_, 1);

    preview_ = new QLabel { this };
    preview_->setFixedSize(PICTURE + 4, PICTURE + 4);

    shortcode_ = new ElidedLabel { this };
    shortcode_->setFont(bold_font(shortcode_->font()));

    name_ = new ElidedLabel { this };
    name_->setForegroundRole(QPalette::PlaceholderText);

    auto* text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(0);
    text->addWidget(shortcode_);
    text->addWidget(name_);

    auto* footer = new QWidget { this };
    footer->setFixedHeight(FOOTER_HEIGHT);

    auto* footer_layout = new QHBoxLayout { footer };
    footer_layout->setContentsMargins(4, 0, 4, 0);
    footer_layout->setSpacing(GAP);
    footer_layout->addWidget(preview_);
    footer_layout->addLayout(text, 1);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(GAP);
    layout->addLayout(top_row);
    layout->addLayout(middle, 1);
    layout->addWidget(footer);

    build_tone_chooser();

    connect(search_, &QLineEdit::textChanged, this, &EmojiPicker::rebuild);
    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged, this, &EmojiPicker::update_section);

    connect(view_, &QListView::entered, this, [this](const QModelIndex& index) {
        if (model_->emoji_of(index) != nullptr) {
            view_->setCurrentIndex(index);
        }
    });

    connect(view_, &QListView::clicked, this, &EmojiPicker::pick);
    connect(view_->selectionModel(), &QItemSelectionModel::currentChanged, this, &EmojiPicker::show_current);

    rebuild();
}

void EmojiPicker::build_tone_chooser()
{
    static const std::array<const char*, 6> TONE_TOOLTIPS {
        QT_TR_NOOP("Default skin tone"),
        QT_TR_NOOP("Light skin tone"),
        QT_TR_NOOP("Medium-light skin tone"),
        QT_TR_NOOP("Medium skin tone"),
        QT_TR_NOOP("Medium-dark skin tone"),
        QT_TR_NOOP("Dark skin tone"),
    };

    tone_chooser_ = new QFrame { this, Qt::Popup };
    tone_chooser_->setObjectName("emoji_picker");
    tone_chooser_->setFrameShape(QFrame::StyledPanel);
    tone_chooser_->setAutoFillBackground(true);

    auto* row = new QHBoxLayout { tone_chooser_ };
    row->setContentsMargins(4, 4, 4, 4);
    row->setSpacing(2);

    const emoji::Emoji& hand = find_emoji("\xE2\x9C\x8B");

    for (int tone = 0; tone <= 5; ++tone) {
        auto* button = new PictureButton { emoji::with_skin_tone(hand, tone), PICTURE, tone_chooser_ };
        button->setToolTip(tr(TONE_TOOLTIPS[static_cast<std::size_t>(tone)]));

        connect(button, &QAbstractButton::clicked, this, [this, tone] {
            tone_chooser_->hide();
            EmojiPreferences::instance().set_skin_tone(tone);

            // The same rows, with other pictures: stay where they are.
            int top = view_->indexAt(QPoint { CELL / 2, 4 }).row();
            rebuild();

            if (top >= 0 && top < model_->rowCount()) {
                view_->scrollTo(model_->index(top, 0), QAbstractItemView::PositionAtTop);
            }

            search_->setFocus();
        });

        row->addWidget(button);
        tones_.push_back(button);
    }
}

void EmojiPicker::open_tone_chooser()
{
    tone_chooser_->adjustSize();

    QPoint corner = tone_button_->mapToGlobal(QPoint { tone_button_->width() - tone_chooser_->width(), tone_button_->height() + 2 });
    tone_chooser_->move(corner);
    tone_chooser_->show();
}

void EmojiPicker::update_search_icon()
{
    search_icon_->setIcon(feather_icon(QStringLiteral("search"), 14, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));
}

void EmojiPicker::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::PaletteChange && search_icon_ != nullptr) {
        update_search_icon();
    }

    QFrame::changeEvent(event);
}

void EmojiPicker::open_at(const QPoint& corner)
{
    search_->clear();
    rebuild();
    show_current();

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

bool EmojiPicker::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != search_ || event->type() != QEvent::KeyPress) {
        return QFrame::eventFilter(watched, event);
    }

    auto key = static_cast<QKeyEvent*>(event)->key();

    switch (key) {
    case Qt::Key_Escape:
        hide();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        pick(view_->currentIndex());
        return true;
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        move_current(key);
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
        // With text in the box, these move its cursor.
        if (search_->text().isEmpty()) {
            move_current(key);
            return true;
        }

        break;
    default:
        break;
    }

    return QFrame::eventFilter(watched, event);
}

void EmojiPicker::showEvent(QShowEvent* event)
{
    QFrame::showEvent(event);
    search_->setFocus();
    update_section();
}

void EmojiPicker::rebuild()
{
    EmojiPreferences& preferences = EmojiPreferences::instance();
    QString query = search_->text().trimmed().toLower();

    if (query.startsWith(u':')) {
        query.remove(0, 1);
    }

    if (query.endsWith(u':')) {
        query.chop(1);
    }

    std::vector<Section> sections;

    if (query.isEmpty()) {
        if (!preferences.frequent().empty()) {
            sections.push_back({ FREQUENT, category_title(FREQUENT), preferences.frequent() });
        }

        for (int category = 1; category < CATEGORY_COUNT; ++category) {
            Section section { category, category_title(category), { } };

            for (const emoji::Emoji* emoji : group_emoji(static_cast<emoji::Group>(category - 1))) {
                section.emoji.push_back(&emoji::with_skin_tone(*emoji, preferences.skin_tone()));
            }

            sections.push_back(std::move(section));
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

        std::ranges::stable_sort(found, {}, &std::pair<int, const emoji::Emoji*>::first);

        Section section { -1, found.empty() ? tr("No emoji found") : tr("Search Results"), { } };

        for (const auto& [fit, emoji] : found) {
            section.emoji.push_back(&emoji::with_skin_tone(*emoji, preferences.skin_tone()));
        }

        sections.push_back(std::move(section));
    }

    model_->set_sections(std::move(sections));

    categories_[FREQUENT]->setVisible(!preferences.frequent().empty());

    for (int tone = 0; tone <= 5; ++tone) {
        tones_[static_cast<std::size_t>(tone)]->setChecked(tone == preferences.skin_tone());
    }

    tone_button_->set_emoji(emoji::with_skin_tone(find_emoji("\xE2\x9C\x8B"), preferences.skin_tone()));

    view_->verticalScrollBar()->setValue(0);

    if (!query.isEmpty()) {
        if (model_->section_count() > 0 && model_->emoji_count(0) > 0) {
            view_->setCurrentIndex(model_->index(model_->row_at(0, 0), 0));
        }
    } else {
        view_->clearSelection();
        view_->setCurrentIndex({ });
    }

    update_section();
}

void EmojiPicker::scroll_to_section(int category)
{
    if (!search_->text().isEmpty()) {
        search_->clear();
    }

    int section = model_->section_for_category(category);

    if (section >= 0) {
        view_->scrollTo(model_->index(model_->heading_row(section), 0), QAbstractItemView::PositionAtTop);
    }

    update_section();
}

void EmojiPicker::update_section()
{
    int shown = -1;

    if (search_->text().trimmed().isEmpty() && model_->rowCount() > 0) {
        QModelIndex top = view_->indexAt(QPoint { CELL / 2, 4 });

        if (top.isValid()) {
            shown = model_->category_of_section(model_->section_of(top.row()));
        }
    }

    for (int category = 0; category < CATEGORY_COUNT; ++category) {
        categories_[static_cast<std::size_t>(category)]->setChecked(category == shown);
    }
}

void EmojiPicker::show_current()
{
    const emoji::Emoji* emoji = model_->emoji_of(view_->currentIndex());

    if (emoji == nullptr) {
        preview_->clear();
        shortcode_->set_full_text(tr("Pick an emoji"));
        name_->set_full_text({ });
        return;
    }

    preview_->setPixmap(emoji::image(*emoji, PICTURE, devicePixelRatioF()));

    QString name = QString::fromUtf8(emoji->name.data(), static_cast<qsizetype>(emoji->name.size()));
    std::span<const std::string_view> codes = emoji::shortcodes(base_of(*emoji));

    // Without a shortcode, the name takes its place.
    if (codes.empty()) {
        shortcode_->set_full_text(name);
        name_->set_full_text({ });
        return;
    }

    shortcode_->set_full_text(QStringLiteral(":%1:").arg(QString::fromUtf8(codes.front().data(), static_cast<qsizetype>(codes.front().size()))));
    name_->set_full_text(name);
}

void EmojiPicker::pick(const QModelIndex& index)
{
    const emoji::Emoji* emoji = model_->emoji_of(index);

    if (emoji == nullptr) {
        return;
    }

    bool keep_open = QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier);

    EmojiPreferences::instance().used(*emoji);
    emit chosen(emoji::text(*emoji), keep_open);

    if (!keep_open) {
        hide();
    }
}

void EmojiPicker::move_current(int key)
{
    QModelIndex current = view_->currentIndex();
    int sections = model_->section_count();

    if (sections == 0) {
        return;
    }

    // Nothing chosen yet: the first emoji.
    if (!model_->emoji_of(current)) {
        for (int section = 0; section < sections; ++section) {
            if (model_->emoji_count(section) > 0) {
                current = model_->index(model_->row_at(section, 0), 0);
                break;
            }
        }

        if (!model_->emoji_of(current)) {
            return;
        }

        view_->setCurrentIndex(current);
        view_->scrollTo(current);
        return;
    }

    int section = model_->section_of(current.row());
    int position = model_->position_of(current.row());
    int count = model_->emoji_count(section);
    int column = position % COLUMNS;

    // The emoji in `wanted_column` of a section's last or first row, or the nearest one it has.
    auto in_section = [&](int target, int wanted_column, bool from_end) {
        int size = model_->emoji_count(target);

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
        } else if (int previous = section - 1; previous >= 0 && model_->emoji_count(previous) > 0) {
            target_section = previous;
            target = model_->emoji_count(previous) - 1;
        }

        break;
    case Qt::Key_Right:
        if (position + 1 < count) {
            target = position + 1;
        } else if (int next = section + 1; next < sections && model_->emoji_count(next) > 0) {
            target_section = next;
            target = 0;
        }

        break;
    case Qt::Key_Up:
    case Qt::Key_PageUp: {
        int rows = key == Qt::Key_PageUp ? VISIBLE_ROWS - 1 : 1;

        for (int i = 0; i < rows; ++i) {
            if (target >= COLUMNS) {
                target -= COLUMNS;
            } else if (int previous = target_section - 1; previous >= 0 && model_->emoji_count(previous) > 0) {
                target_section = previous;
                target = in_section(previous, column, true);
            } else {
                break;
            }
        }

        break;
    }
    case Qt::Key_Down:
    case Qt::Key_PageDown: {
        int rows = key == Qt::Key_PageDown ? VISIBLE_ROWS - 1 : 1;

        for (int i = 0; i < rows; ++i) {
            int size = model_->emoji_count(target_section);

            if (target + COLUMNS < size) {
                target += COLUMNS;
            } else if (target / COLUMNS < (size - 1) / COLUMNS) {
                target = size - 1;
            } else if (int next = target_section + 1; next < sections && model_->emoji_count(next) > 0) {
                target_section = next;
                target = in_section(next, column, false);
            } else {
                break;
            }
        }

        break;
    }
    default:
        break;
    }

    QModelIndex index = model_->index(model_->row_at(target_section, target), 0);
    view_->setCurrentIndex(index);

    // On a section's first row, its heading comes into view with it.
    if (target < COLUMNS) {
        view_->scrollTo(model_->index(model_->heading_row(target_section), 0), QAbstractItemView::EnsureVisible);
    }

    view_->scrollTo(index, QAbstractItemView::EnsureVisible);
}

} // namespace binguschat::ui
