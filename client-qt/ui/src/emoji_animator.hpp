// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QRectF>
#include <QString>
#include <QTimer>

#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

class QQuickPaintedItem;

namespace binguschat::ui {

// The frames of animated custom emoji files. Each file is decoded once, one timer moves it on, and
// every place that shows it shares both; frames are scaled once per size they are drawn at.
//
// Items that paint an emoji say so by asking for its frame (`viewer`, and the part of it the emoji
// covers). Only the items that are visible are updated when the frame changes, and only where the
// emoji is; a file nobody can see stays on its frame and costs a rare look. Everything stops while the
// application is not the active one.
class EmojiAnimator : public QObject {
    Q_OBJECT

public:
    static EmojiAnimator& instance();

    // Starts what `viewer` asks for in this paint: emoji it showed before and does not now are let go.
    void begin_paint(QQuickPaintedItem* viewer);

    // The frame of an animated file showing now, `size` pixels for a screen with `ratio` device pixels
    // per pixel, in `viewer`'s `area`. Null for a file that is not animated or cannot be decoded, or
    // without a viewer; the caller then draws the first frame.
    [[nodiscard]] QPixmap frame(const QString& file, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area);

private:
    struct Clip;

    EmojiAnimator();
    ~EmojiAnimator() override;

    [[nodiscard]] Clip& clip_of(const QString& file);
    [[nodiscard]] quint64& epoch_of(QQuickPaintedItem* viewer);
    void forget(QQuickPaintedItem* viewer);
    void evict(const Clip* keep);
    void tick(Clip& clip);
    void look_again();
    void set_active(bool active);
    [[nodiscard]] std::vector<std::pair<QQuickPaintedItem*, QRectF>> visible_in(Clip& clip);
    void update_all(const std::vector<std::pair<QQuickPaintedItem*, QRectF>>& viewers);

    bool active_ = false;
    std::unordered_map<QString, std::unique_ptr<Clip>> clips_;
    QHash<QQuickPaintedItem*, quint64> epochs_;

    // Looks at the files nobody could see, to start them again once somebody can.
    QTimer idle_;
};

} // namespace binguschat::ui
