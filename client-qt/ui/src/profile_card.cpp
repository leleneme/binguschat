// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "profile_card.hpp"
#include "style.hpp"

#include "avatar.hpp"
#include "emoji_image.hpp"
#include "guild_settings_common.hpp"
#include "message_model.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int CARD_WIDTH = 300;
    constexpr int AVATAR_SIDE = 72;
    constexpr int MARGIN = 16;
    constexpr int CHIP_GAP = 6;

    QLabel* text_label(const QString& text, QWidget* parent, const QFont& font, QPalette::ColorRole role = QPalette::WindowText)
    {
        auto* label = new QLabel { parent };
        label->setFont(font);
        emoji::set_label_text(label, text);
        label->setForegroundRole(role);
        label->setWordWrap(true);
        return label;
    }

    // A role as a small rounded box: its color dot, then its name.
    class RoleChip : public QWidget {
    public:
        RoleChip(const core::Role& role, QWidget* parent)
            : QWidget { parent }
            , name_ { role_label(role) }
            , color_ { role.color }
        {
            setFont(scaled_font(font(), 0.85));
        }

        [[nodiscard]] QSize sizeHint() const override
        {
            QFontMetricsF metrics { font() };
            return { PADDING * 2 + DOT + 6 + static_cast<int>(std::ceil(emoji::text_width(metrics, name_))), static_cast<int>(std::ceil(metrics.height())) + 8 };
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter { this };
            painter.setRenderHint(QPainter::Antialiasing);

            QRectF box = QRectF { rect() }.adjusted(0.5, 0.5, -0.5, -0.5);
            painter.setPen(palette().color(QPalette::Mid));
            painter.setBrush(palette().color(QPalette::AlternateBase));
            painter.drawRoundedRect(box, height() / 2.0, height() / 2.0);

            QRectF dot { static_cast<double>(PADDING), (height() - DOT) / 2.0, static_cast<double>(DOT), static_cast<double>(DOT) };

            if (color_ == 0) {
                painter.setBrush(Qt::NoBrush);
                painter.setPen(palette().color(QPalette::PlaceholderText));
            } else {
                painter.setBrush(QColor::fromRgb(static_cast<QRgb>(color_)));
                painter.setPen(Qt::NoPen);
            }

            painter.drawEllipse(dot);

            painter.setPen(palette().color(QPalette::WindowText));

            QFontMetricsF metrics { font() };
            emoji::draw_text(painter, QPointF { PADDING + DOT + 6.0, (height() - metrics.height()) / 2 + metrics.ascent() }, name_);
        }

    private:
        static constexpr int PADDING = 8;
        static constexpr int DOT = 10;

        QString name_;
        int color_ = 0;
    };

    // Lays widgets out left to right, starting a new row when one does not fit.
    class FlowLayout : public QLayout {
    public:
        using QLayout::QLayout;

        ~FlowLayout() override
        {
            qDeleteAll(items_);
        }

        void addItem(QLayoutItem* item) override
        {
            items_.push_back(item);
        }

        [[nodiscard]] int count() const override
        {
            return static_cast<int>(items_.size());
        }

        [[nodiscard]] QLayoutItem* itemAt(int index) const override
        {
            return index >= 0 && index < count() ? items_[static_cast<std::size_t>(index)] : nullptr;
        }

        QLayoutItem* takeAt(int index) override
        {
            if (index < 0 || index >= count()) {
                return nullptr;
            }

            QLayoutItem* item = items_[static_cast<std::size_t>(index)];
            items_.erase(items_.begin() + index);
            return item;
        }

        [[nodiscard]] bool hasHeightForWidth() const override
        {
            return true;
        }

        [[nodiscard]] int heightForWidth(int width) const override
        {
            return place(QRect { 0, 0, width, 0 }, false);
        }

        void setGeometry(const QRect& rect) override
        {
            QLayout::setGeometry(rect);
            place(rect, true);
        }

        [[nodiscard]] QSize sizeHint() const override
        {
            return minimumSize();
        }

        [[nodiscard]] QSize minimumSize() const override
        {
            QSize size;

            for (const QLayoutItem* item : items_) {
                size = size.expandedTo(item->minimumSize());
            }

            return size;
        }

    private:
        int place(QRect rect, bool apply) const
        {
            int x = rect.left();
            int y = rect.top();
            int row = 0;

            for (QLayoutItem* item : items_) {
                QSize size = item->sizeHint();

                if (x > rect.left() && x + size.width() > rect.right() + 1) {
                    x = rect.left();
                    y += row + CHIP_GAP;
                    row = 0;
                }

                if (apply) {
                    item->setGeometry(QRect { QPoint { x, y }, size });
                }

                x += size.width() + CHIP_GAP;
                row = std::max(row, size.height());
            }

            return y + row - rect.top();
        }

        std::vector<QLayoutItem*> items_;
    };

} // namespace

ProfileCard::ProfileCard(const GuildStatePtr& state, const QString& member_id, AvatarStore& avatars, const QString& own_picture, QWidget* parent)
    : QFrame { parent, Qt::Popup | Qt::FramelessWindowHint }
    , own_picture_ { own_picture }
    , avatars_ { avatars }
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Window);
    setFixedWidth(CARD_WIDTH);

    const core::Member* member = state ? find_member(*state, member_id.toStdString()) : nullptr;

    if (member == nullptr) {
        return;
    }

    name_ = member_name(*member);
    user_id_ = QString::fromStdString(member->subject);
    issuer_ = QString::fromStdString(member->issuer);
    avatar_url_ = member->avatar ? QString::fromStdString(*member->avatar) : QString { };
    key_ = member_id;

    QFont base = font();
    QFont small = scaled_font(base, 0.85);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN);
    layout->setSpacing(4);

    avatar_ = new AvatarWidget { AVATAR_SIDE, this };
    layout->addWidget(avatar_, 0, Qt::AlignLeft);
    layout->addSpacing(4);

    layout->addWidget(text_label(name_, this, scaled_font(bold_font(base), 1.35)));

    QStringList identity;

    if (member->username && !member->username->empty()) {
        identity << QStringLiteral("@") + QString::fromStdString(*member->username);
    }

    if (member->is_owner) {
        identity << tr("owner");
    }

    if (!identity.isEmpty()) {
        layout->addWidget(text_label(identity.join(QStringLiteral(" · ")), this, base, QPalette::PlaceholderText));
    }

    QString host = QUrl { issuer_ }.host();
    layout->addWidget(text_label(host.isEmpty() ? issuer_ : host, this, small, QPalette::PlaceholderText));

    if (member->bio && !member->bio->empty()) {
        layout->addSpacing(8);
        layout->addWidget(text_label(tr("About Me").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(text_label(QString::fromStdString(*member->bio), this, base));
    }

    std::vector<const core::Role*> roles;

    for (const core::Role& role : state->roles) {
        if (!role.is_everyone && std::ranges::contains(member->role_ids, role.id)) {
            roles.push_back(&role);
        }
    }

    if (!roles.empty()) {
        layout->addSpacing(8);
        layout->addWidget(text_label(tr("Roles").toUpper(), this, bold_font(small), QPalette::PlaceholderText));

        auto* chips = new QWidget { this };
        auto* flow = new FlowLayout { chips };
        flow->setContentsMargins(0, 0, 0, 0);

        for (const core::Role* role : roles) {
            flow->addWidget(new RoleChip { *role, chips });
        }

        layout->addWidget(chips);
    }

    if (member->joined_at) {
        auto joined = QDateTime::fromMSecsSinceEpoch(member->joined_at->time_since_epoch().count());

        layout->addSpacing(8);
        layout->addWidget(text_label(tr("Member since").toUpper(), this, bold_font(small), QPalette::PlaceholderText));
        layout->addWidget(text_label(QLocale { }.toString(joined.date(), QLocale::ShortFormat), this, base));
    }

    layout->addSpacing(8);

    auto* copy = new QPushButton { tr("Copy User ID"), this };
    copy->setFlat(true);
    copy->setCursor(Qt::PointingHandCursor);
    copy->setFocusPolicy(Qt::NoFocus);
    connect(copy, &QPushButton::clicked, this, [this] {
        QGuiApplication::clipboard()->setText(user_id_);
        close();
    });
    layout->addWidget(copy, 0, Qt::AlignLeft);

    connect(&avatars_, &AvatarStore::changed, this, [this](const QString& url) {
        if (url == avatar_url_) {
            refresh_avatar();
        }
    });

    refresh_avatar();
}

const QString& ProfileCard::user_id() const noexcept
{
    return user_id_;
}

void ProfileCard::refresh_avatar()
{
    if (avatar_ == nullptr) {
        return;
    }

    QString file = !own_picture_.isEmpty() ? own_picture_ : avatars_.file(issuer_, avatar_url_);
    avatar_->set_avatar(file, name_, key_);
}

void ProfileCard::popup(QPoint anchor, bool left)
{
    adjustSize();

    constexpr int GAP = 6;
    QPoint corner { left ? anchor.x() - width() - GAP : anchor.x() + GAP, anchor.y() };

    if (const QScreen* screen = QGuiApplication::screenAt(anchor)) {
        QRect available = screen->availableGeometry();
        corner.setX(std::clamp(corner.x(), available.left(), std::max(available.left(), available.right() - width() + 1)));
        corner.setY(std::clamp(corner.y(), available.top(), std::max(available.top(), available.bottom() - height() + 1)));
    }

    move(corner);
    show();
}

} // namespace binguschat::ui
