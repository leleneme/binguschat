// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QtQmlIntegration>

namespace binguschat::ui {

class ComposeBox;

// Draws Twemoji over the emoji in a text edit's document, which it makes draw them in no colour of
// their own, and the pictures of the box's custom emoji where the document holds them. Placed over
// the text, where the edit draws its document.
class TwemojiOverlay : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuickTextDocument* document READ document WRITE set_document NOTIFY document_changed)
    Q_PROPERTY(binguschat::ui::ComposeBox* box READ box WRITE set_box NOTIFY box_changed)
    Q_PROPERTY(QFont font READ font WRITE set_font NOTIFY appearance_changed)
    Q_PROPERTY(int selection_start READ selection_start WRITE set_selection_start NOTIFY appearance_changed)
    Q_PROPERTY(int selection_end READ selection_end WRITE set_selection_end NOTIFY appearance_changed)

    // What is under the text, bottom first, so a colour glyph can be painted over; and the selection's.
    Q_PROPERTY(QColor ground READ ground WRITE set_ground NOTIFY appearance_changed)
    Q_PROPERTY(QColor field READ field WRITE set_field NOTIFY appearance_changed)
    Q_PROPERTY(QColor selection_color READ selection_color WRITE set_selection_color NOTIFY appearance_changed)

public:
    explicit TwemojiOverlay(QQuickItem* parent = nullptr);

    [[nodiscard]] QQuickTextDocument* document() const;
    void set_document(QQuickTextDocument* document);
    [[nodiscard]] ComposeBox* box() const { return box_; }
    void set_box(ComposeBox* box);
    [[nodiscard]] QFont font() const { return font_; }
    void set_font(const QFont& font);
    [[nodiscard]] int selection_start() const noexcept { return selection_start_; }
    void set_selection_start(int position);
    [[nodiscard]] int selection_end() const noexcept { return selection_end_; }
    void set_selection_end(int position);
    [[nodiscard]] QColor ground() const { return ground_; }
    void set_ground(const QColor& color);
    [[nodiscard]] QColor field() const { return field_; }
    void set_field(const QColor& color);
    [[nodiscard]] QColor selection_color() const { return selection_color_; }
    void set_selection_color(const QColor& color);

    void paint(QPainter* painter) override;

signals:
    void document_changed();
    void box_changed();
    void appearance_changed();

private:
    void paint_custom(QPainter* painter, const QTextBlock& block, const QRectF& area, const QFontMetricsF& text_metrics);

    QPointer<QQuickTextDocument> document_;
    QPointer<ComposeBox> box_;
    QFont font_;
    int selection_start_ = 0;
    int selection_end_ = 0;
    QColor ground_;
    QColor field_;
    QColor selection_color_;
};

} // namespace binguschat::ui
