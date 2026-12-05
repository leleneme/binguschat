// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_feeds.hpp"

#include "bridge.hpp"

#include <mutex>

namespace binguschat::ui {

// Lets an engine thread reach the feeds only while they exist.
struct VideoFeeds::Guard {
    std::mutex mutex;
    VideoFeeds* owner = nullptr;
};

VideoFeeds::VideoFeeds(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
}

VideoFeeds::~VideoFeeds()
{
    for (Feed& feed : feeds_) {
        close(feed);
    }
}

void VideoFeeds::hold(const QString& member_id)
{
    Feed& feed = feeds_[member_id];

    if (feed.holders++ > 0) {
        return;
    }

    feed.feed = bridge_.video_feed(member_id, core::VideoSource::CAMERA);
    feed.guard = std::make_shared<Guard>();
    feed.guard->owner = this;

    feed.feed->set_notify([guard = feed.guard, member_id] {
        std::scoped_lock lock { guard->mutex };

        if (guard->owner != nullptr) {
            QMetaObject::invokeMethod(guard->owner, [owner = guard->owner, member_id] { owner->take(member_id); }, Qt::QueuedConnection);
        }
    });
}

void VideoFeeds::release(const QString& member_id)
{
    auto feed = feeds_.find(member_id);

    if (feed == feeds_.end() || --feed->holders > 0) {
        return;
    }

    close(*feed);
    feeds_.erase(feed);
}

std::shared_ptr<const core::VideoFrame> VideoFeeds::frame(const QString& member_id) const
{
    auto feed = feeds_.constFind(member_id);
    return feed == feeds_.constEnd() ? nullptr : feed->frame;
}

void VideoFeeds::take(const QString& member_id)
{
    auto feed = feeds_.find(member_id);

    if (feed == feeds_.end()) {
        return;
    }

    std::unique_ptr<core::VideoFrame> frame = feed->feed->take();

    if (frame) {
        feed->frame = std::move(frame);
        emit frame_arrived(member_id);
    }
}

void VideoFeeds::close(Feed& feed)
{
    {
        std::scoped_lock lock { feed.guard->mutex };
        feed.guard->owner = nullptr;
    }

    feed.feed->set_notify({ });
}

} // namespace binguschat::ui
