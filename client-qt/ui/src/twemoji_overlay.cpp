// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "twemoji_overlay.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

#include <cmath>

namespace binguschat::ui {

namespace {

    class EmojiHider : public QSyntaxHighlighter {
    public:
        explicit EmojiHider(QTextDocument* document)
            : QSyntaxHighlighter { document }
        {
            setObjectName(QStringLiteral("emoji_hider"));
        }

    protected:
        void highlightBlock(const QString& text) override
        {
            QTextCharFormat hidden;
            hidden.setForeground(Qt::transparent);

            for (const emoji::Match& match : emoji::find_all(text)) {
                setFormat(static_cast<int>(match.start), static_cast<int>(match.length), hidden);
            }
        }
    };

} // namespace

TwemojiOverlay::TwemojiOverlay(QQuickItem* parent)
    : QQuickPaintedItem { parent }
{
    connect(this, &TwemojiOverlay::appearance_changed, this, [this] { update(); });
}

QQuickTextDocument* TwemojiOverlay::document() const
{
    return document_;
}

void TwemojiOverlay::set_document(QQuickTextDocument* document)
{
    if (document == document_) {
        return;
    }

    if (document_ != nullptr && document_->textDocument() != nullptr) {
        document_->textDocument()->disconnect(this);
        document_->textDocument()->documentLayout()->disconnect(this);
    }

    document_ = document;

    if (document_ != nullptr && document_->textDocument() != nullptr) {
        QTextDocument* text = document_->textDocument();

        if (text->findChild<QSyntaxHighlighter*>(QStringLiteral("emoji_hider")) == nullptr) {
            new EmojiHider { text };
        }

        connect(text, &QTextDocument::contentsChanged, this, [this] { update(); });
        connect(text->documentLayout(), &QAbstractTextDocumentLayout::update, this, [this] { update(); });
    }

    emit document_changed();
    update();
}

void TwemojiOverlay::set_font(const QFont& font)
{
    if (font != font_) {
        font_ = font;
        emit appearance_changed();
    }
}

void TwemojiOverlay::set_selection_start(int position)
{
    if (position != selection_start_) {
        selection_start_ = position;
        emit appearance_changed();
    }
}

void TwemojiOverlay::set_selection_end(int position)
{
    if (position != selection_end_) {
        selection_end_ = position;
        emit appearance_changed();
    }
}

void TwemojiOverlay::set_ground(const QColor& color)
{
    if (color != ground_) {
        ground_ = color;
        emit appearance_changed();
    }
}

void TwemojiOverlay::set_field(const QColor& color)
{
    if (color != field_) {
        field_ = color;
        emit appearance_changed();
    }
}

void TwemojiOverlay::set_selection_color(const QColor& color)
{
    if (color != selection_color_) {
        selection_color_ = color;
        emit appearance_changed();
    }
}

void TwemojiOverlay::paint(QPainter* painter)
{
    QTextDocument* text = document_ != nullptr ? document_->textDocument() : nullptr;

    if (text == nullptr) {
        return;
    }

    painter->setRenderHint(QPainter::Antialiasing);

    QFontMetricsF text_metrics { font_ };
    QAbstractTextDocumentLayout* layout = text->documentLayout();

    for (QTextBlock block = text->firstBlock(); block.isValid(); block = block.next()) {
        QTextLayout* lines = block.layout();

        if (lines == nullptr || !block.isVisible()) {
            continue;
        }

        QRectF area = layout->blockBoundingRect(block);

        for (const emoji::Match& match : emoji::find_all(block.text())) {
            auto start = static_cast<int>(match.start);
            auto end = static_cast<int>(match.start + match.length);
            QTextLine line = lines->lineForTextPosition(start);

            if (!line.isValid() || lines->lineForTextPosition(end - 1).lineNumber() != line.lineNumber()) {
                continue;
            }

            qreal left = line.cursorToX(start);
            qreal advance = line.cursorToX(end) - left;

            // Where the text's own box sits on this line, wherever its baseline went: a line of only
            // emoji takes the emoji font's metrics, which may be smaller than the text's.
            qreal box_top = line.y() + std::max(line.ascent(), text_metrics.ascent()) - text_metrics.ascent();
            qreal box_height = text_metrics.height();
            qreal size = std::floor(std::min(advance, box_height));

            // Colour glyphs keep their colours whatever the text's, so they are covered; the inset
            // keeps a cursor just before it.
            int position = block.position() + start;
            bool selected = selection_end_ > selection_start_ && position >= selection_start_ && position < selection_end_;
            QRectF cell { area.left() + left + 1, area.top() + line.y(), advance - 1, std::max(line.height(), box_top - line.y() + box_height) };

            if (selected) {
                painter->fillRect(cell, selection_color_);
            } else {
                painter->fillRect(cell, ground_);
                painter->fillRect(cell, field_);
            }

            QRectF target { area.left() + left + (advance - size) / 2, area.top() + box_top + (box_height - size) / 2, size, size };
            emoji::draw(*painter, *match.emoji, target);
        }
    }
}

} // namespace binguschat::ui
