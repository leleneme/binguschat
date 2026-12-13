// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "emoji_animator.hpp"

#include "avatar.hpp"

#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QQuickItem>
#include <QQuickPaintedItem>
#include <QQuickWindow>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

namespace {

    // Files nobody shows any more are dropped once this many are held.
    constexpr qsizetype MAX_CLIPS = 64;

    // An emoji is at most 128 px wide, so this holds hundreds of frames; a longer one shows its first.
    constexpr qsizetype MAX_BYTES = 32 * 1024 * 1024;

    // Delays this short are read as the usual default, as browsers do.
    constexpr int SHORTEST_DELAY = 10;
    constexpr int DEFAULT_DELAY = 100;

    constexpr int IDLE_MS = 250;

    qint64 size_key(int pixels, qreal ratio)
    {
        return (static_cast<qint64>(pixels) << 32) | static_cast<qint64>(std::lround(ratio * 100));
    }

    // Whether the part of the item is on screen: the item and every item above it is shown, and the
    // part is inside every one of them that clips.
    bool on_screen(QQuickPaintedItem* item, const QRectF& area)
    {
        QQuickWindow* window = item->window();

        if (window == nullptr || !window->isVisible() || window->visibility() == QWindow::Minimized) {
            return false;
        }

        QRectF part = area.isNull() ? item->boundingRect() : area;

        for (QQuickItem* above = item; above != nullptr; above = above->parentItem()) {
            if (!above->isVisible() || above->opacity() <= 0) {
                return false;
            }

            if (above->clip() && !item->mapRectToItem(above, part).intersects(above->boundingRect())) {
                return false;
            }
        }

        return true;
    }

} // namespace

struct EmojiAnimator::Clip {
    struct Viewer {
        quint64 epoch = 0;
        QRectF area;
    };

    explicit Clip(EmojiAnimator* owner)
        : timer { owner }
    {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
    }

    // Empty when the file is not animated or cannot be decoded.
    std::vector<QImage> frames;
    std::vector<int> delays;
    int current = 0;

    QHash<qint64, std::vector<QPixmap>> sized;
    QHash<QQuickPaintedItem*, Viewer> viewers;
    QTimer timer;

    // Nobody could see it at its last frame.
    bool idle = false;
};

EmojiAnimator& EmojiAnimator::instance()
{
    static EmojiAnimator animator;
    return animator;
}

EmojiAnimator::EmojiAnimator()
{
    idle_.setInterval(IDLE_MS);
    connect(&idle_, &QTimer::timeout, this, &EmojiAnimator::look_again);

    if (qGuiApp != nullptr) {
        active_ = QGuiApplication::applicationState() == Qt::ApplicationActive;
        connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) { set_active(state == Qt::ApplicationActive); });
    }
}

EmojiAnimator::~EmojiAnimator() = default;

EmojiAnimator::Clip& EmojiAnimator::clip_of(const QString& file)
{
    if (auto found = clips_.find(file); found != clips_.end()) {
        return *found->second;
    }

    auto clip = std::make_unique<Clip>(this);
    Clip& made = *clip;

    connect(&made.timer, &QTimer::timeout, this, [this, &made] { tick(made); });

    QImageReader reader { file };

    if (reader.supportsAnimation() && reader.imageCount() > 1) {
        qsizetype bytes = 0;

        while (reader.canRead()) {
            int delay = reader.nextImageDelay();
            QImage image = reader.read();

            bytes += image.sizeInBytes();

            if (image.isNull() || bytes > MAX_BYTES) {
                made.frames.clear();
                made.delays.clear();
                break;
            }

            image.convertTo(QImage::Format_ARGB32_Premultiplied);
            made.frames.push_back(std::move(image));
            made.delays.push_back(delay <= SHORTEST_DELAY ? DEFAULT_DELAY : delay);
        }

        if (made.frames.size() < 2) {
            made.frames.clear();
            made.delays.clear();
        }
    }

    if (static_cast<qsizetype>(clips_.size()) >= MAX_CLIPS) {
        evict(&made);
    }

    clips_.emplace(file, std::move(clip));
    return made;
}

quint64& EmojiAnimator::epoch_of(QQuickPaintedItem* viewer)
{
    if (auto found = epochs_.find(viewer); found != epochs_.end()) {
        return *found;
    }

    connect(viewer, &QObject::destroyed, this, [this, viewer] { forget(viewer); });
    return epochs_[viewer];
}

void EmojiAnimator::forget(QQuickPaintedItem* viewer)
{
    epochs_.remove(viewer);

    for (auto& [file, clip] : clips_) {
        clip->viewers.remove(viewer);
    }
}

void EmojiAnimator::evict(const Clip* keep)
{
    QList<QString> unused;

    for (const auto& [file, held] : clips_) {
        const Clip& clip = *held;
        bool seen = false;

        for (auto viewer = clip.viewers.cbegin(); viewer != clip.viewers.cend(); ++viewer) {
            seen = seen || viewer->epoch == epochs_.value(viewer.key());
        }

        if (&clip != keep && !seen) {
            unused.push_back(file);
        }
    }

    for (const QString& file : unused) {
        clips_.erase(file);
    }
}

void EmojiAnimator::begin_paint(QQuickPaintedItem* viewer)
{
    ++epoch_of(viewer);
}

QPixmap EmojiAnimator::frame(const QString& file, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area)
{
    if (viewer == nullptr || size <= 0) {
        return { };
    }

    Clip& clip = clip_of(file);

    if (clip.frames.empty()) {
        return { };
    }

    quint64 epoch = epoch_of(viewer);
    Clip::Viewer& entry = clip.viewers[viewer];

    if (entry.epoch != epoch) {
        entry = { epoch, area };
    } else {
        entry.area |= area;
    }

    if (active_ && !clip.timer.isActive() && !clip.idle) {
        clip.timer.start(clip.delays[static_cast<std::size_t>(clip.current)]);
    }

    int pixels = std::max(1, static_cast<int>(std::lround(size * ratio)));
    std::vector<QPixmap>& pictures = clip.sized[size_key(pixels, ratio)];

    if (pictures.empty()) {
        pictures.resize(clip.frames.size());
    }

    QPixmap& picture = pictures[static_cast<std::size_t>(clip.current)];

    if (picture.isNull()) {
        picture = emoji_square(clip.frames[static_cast<std::size_t>(clip.current)], pixels, ratio);
    }

    return picture;
}

std::vector<std::pair<QQuickPaintedItem*, QRectF>> EmojiAnimator::visible_in(Clip& clip)
{
    std::vector<std::pair<QQuickPaintedItem*, QRectF>> shown;

    for (auto it = clip.viewers.begin(); it != clip.viewers.end();) {
        if (it->epoch != epochs_.value(it.key())) {
            it = clip.viewers.erase(it);
            continue;
        }

        if (on_screen(it.key(), it->area)) {
            shown.emplace_back(it.key(), it->area);
        }

        ++it;
    }

    return shown;
}

void EmojiAnimator::update_all(const std::vector<std::pair<QQuickPaintedItem*, QRectF>>& viewers)
{
    for (const auto& [item, area] : viewers) {
        if (area.isNull()) {
            item->update();
        } else {
            item->update(area.toAlignedRect().adjusted(-1, -1, 1, 1));
        }
    }
}

void EmojiAnimator::tick(Clip& clip)
{
    auto shown = visible_in(clip);

    if (clip.viewers.isEmpty()) {
        clip.idle = false;
        return;
    }

    if (shown.empty()) {
        clip.idle = true;
        idle_.start();
        return;
    }

    clip.idle = false;
    clip.current = (clip.current + 1) % static_cast<int>(clip.frames.size());
    update_all(shown);
    clip.timer.start(clip.delays[static_cast<std::size_t>(clip.current)]);
}

void EmojiAnimator::look_again()
{
    bool waiting = false;

    for (auto& [file, clip] : clips_) {
        if (!clip->idle) {
            continue;
        }

        auto shown = visible_in(*clip);

        if (shown.empty()) {
            clip->idle = !clip->viewers.isEmpty();
            waiting = waiting || clip->idle;
            continue;
        }

        clip->idle = false;
        update_all(shown);
        clip->timer.start(clip->delays[static_cast<std::size_t>(clip->current)]);
    }

    if (!waiting) {
        idle_.stop();
    }
}

void EmojiAnimator::set_active(bool active)
{
    if (active == active_) {
        return;
    }

    active_ = active;

    if (!active) {
        idle_.stop();

        for (auto& [file, clip] : clips_) {
            clip->timer.stop();
        }

        return;
    }

    for (auto& [file, clip] : clips_) {
        if (!clip->viewers.isEmpty()) {
            clip->idle = false;
            clip->timer.start(1);
        }
    }
}

} // namespace binguschat::ui
