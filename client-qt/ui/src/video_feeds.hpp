// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <binguschat/core/video.hpp>

#include <QHash>
#include <QObject>
#include <QString>

#include <memory>

namespace binguschat::ui {

class Bridge;

// The newest received frame of each member's camera or screen that a tile shows. Tiles of the same
// track, in any tab, share it.
class VideoFeeds : public QObject {
    Q_OBJECT

public:
    explicit VideoFeeds(Bridge& bridge, QObject* parent = nullptr);
    ~VideoFeeds() override;

    VideoFeeds(const VideoFeeds&) = delete;
    VideoFeeds& operator=(const VideoFeeds&) = delete;
    VideoFeeds(VideoFeeds&&) = delete;
    VideoFeeds& operator=(VideoFeeds&&) = delete;

    // Counted: frames are kept while anything holds the member.
    void hold(const QString& member_id, core::VideoSource source);
    void release(const QString& member_id, core::VideoSource source);

    // Null until a frame arrives.
    [[nodiscard]] std::shared_ptr<const core::VideoFrame> frame(const QString& member_id, core::VideoSource source) const;

signals:
    void frame_arrived(const QString& member_id, binguschat::core::VideoSource source);

private:
    struct Guard;

    struct Feed {
        std::shared_ptr<core::VideoFeed> feed;
        std::shared_ptr<Guard> guard;
        std::shared_ptr<const core::VideoFrame> frame;
        int holders = 0;
    };

    using Key = std::pair<QString, core::VideoSource>;

    void take(const Key& key);
    static void close(Feed& feed);

    Bridge& bridge_;
    QHash<Key, Feed> feeds_;
};

} // namespace binguschat::ui
