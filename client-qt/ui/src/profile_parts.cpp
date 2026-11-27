// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "profile_parts.hpp"
#include "style.hpp"

#include "emoji_image.hpp"
#include "guild_settings_common.hpp"

#include <QFontMetricsF>
#include <QLabel>
#include <QLayout>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    constexpr int CHIP_GAP = 6;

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
            QSize size;

            for (const QLayoutItem* item : items_) {
                size = QSize { size.width() + item->sizeHint().width() + CHIP_GAP, std::max(size.height(), item->sizeHint().height()) };
            }

            return size;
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

QLabel* profile_label(const QString& text, QWidget* parent, const QFont& font, QPalette::ColorRole role)
{
    auto* label = new QLabel { parent };
    label->setFont(font);
    emoji::set_label_text(label, text);
    label->setForegroundRole(role);
    label->setWordWrap(true);
    return label;
}

QWidget* role_chips(const std::vector<const core::Role*>& roles, QWidget* parent)
{
    auto* chips = new QWidget { parent };
    auto* flow = new FlowLayout { chips };
    flow->setContentsMargins(0, 0, 0, 0);

    for (const core::Role* role : roles) {
        flow->addWidget(new RoleChip { *role, chips });
    }

    return chips;
}

} // namespace binguschat::ui
