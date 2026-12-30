// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_hub.hpp"

#include "voice/media_engine.hpp"

#include <algorithm>
#include <shared_mutex>
#include <utility>

namespace binguschat::core {

struct VideoInput::Impl {
    // Held shared by pushes.
    std::shared_mutex mutex;
    detail::media::MediaEngine* engine = nullptr;
};

struct VideoFeed::Impl {
    std::mutex mutex;
    std::shared_ptr<const std::function<void()>> notify;
    std::unique_ptr<VideoFrame> newest;
    bool pending = false;
};

VideoInput::VideoInput(std::shared_ptr<Impl> impl, VideoSource source)
    : impl_ { std::move(impl) }
    , source_ { source }
{
}

VideoInput::~VideoInput() = default;

bool VideoInput::push(const VideoFrameView& frame)
{
    std::shared_lock lock { impl_->mutex };
    return impl_->engine != nullptr && impl_->engine->push_frame(source_, frame);
}

VideoFrame::VideoFrame(void* handle, Release release, std::array<Plane, 3> planes, std::uint32_t width, std::uint32_t height, int rotation,
    std::int64_t timestamp_us) noexcept
    : handle_ { handle }
    , release_ { release }
    , planes_ { planes }
    , width_ { width }
    , height_ { height }
    , rotation_ { rotation }
    , timestamp_us_ { timestamp_us }
{
}

VideoFrame::~VideoFrame()
{
    release_(handle_);
}

VideoFeed::VideoFeed(std::shared_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

VideoFeed::~VideoFeed() = default;

void VideoFeed::set_notify(std::function<void()> notify)
{
    auto shared = std::make_shared<const std::function<void()>>(std::move(notify));

    std::lock_guard lock { impl_->mutex };
    impl_->notify = std::move(shared);

    // The new one has not been told of anything yet.
    impl_->pending = false;
}

std::unique_ptr<VideoFrame> VideoFeed::take()
{
    std::lock_guard lock { impl_->mutex };

    impl_->pending = false;
    return std::move(impl_->newest);
}

namespace detail {

    namespace {

        std::size_t index(VideoSource source)
        {
            return source == VideoSource::CAMERA ? 0 : 1;
        }

    } // namespace

    VideoHub::VideoHub()
        : input_impl_ { std::make_shared<VideoInput::Impl>() }
        , input_ { std::make_shared<VideoInput>(input_impl_, VideoSource::CAMERA) }
        , screen_input_ { std::make_shared<VideoInput>(input_impl_, VideoSource::SCREEN) }
    {
    }

    std::shared_ptr<VideoInput> VideoHub::camera_input() const
    {
        return input_;
    }

    std::shared_ptr<VideoInput> VideoHub::screen_input() const
    {
        return screen_input_;
    }

    void VideoHub::attach(media::MediaEngine& engine)
    {
        std::lock_guard lock { input_impl_->mutex };
        input_impl_->engine = &engine;
    }

    void VideoHub::detach()
    {
        std::lock_guard lock { input_impl_->mutex };
        input_impl_->engine = nullptr;
    }

    std::shared_ptr<VideoFeed> VideoHub::feed(const std::string& identity, VideoSource source)
    {
        std::lock_guard lock { mutex_ };

        auto& slot = feeds_[identity][index(source)];

        if (auto held = slot.lock()) {
            return held;
        }

        auto created = std::make_shared<VideoFeed>(std::make_shared<VideoFeed::Impl>());
        slot = created;
        return created;
    }

    void VideoHub::start()
    {
        stop();

        std::lock_guard lock { mutex_ };
        started_ = true;
    }

    void VideoHub::stop()
    {
        std::vector<std::pair<std::string, std::unique_ptr<VideoFrame>>> released;

        std::lock_guard lock { mutex_ };

        started_ = false;
        tracks_.clear();
        released.swap(unbound_);
    }

    VideoHub::Notify VideoHub::put(const Source& source, std::shared_ptr<VideoFeed>& feed, std::unique_ptr<VideoFrame>& frame)
    {
        auto found = feeds_.find(source.identity);

        if (found != feeds_.end()) {
            feed = found->second[index(source.source)].lock();
        }

        if (!feed) {
            return nullptr;
        }

        auto& impl = *feed->impl_;
        std::lock_guard lock { impl.mutex };

        std::swap(impl.newest, frame);

        if (impl.pending || !impl.notify) {
            return nullptr;
        }

        impl.pending = true;
        return impl.notify;
    }

    void VideoHub::bind(const std::string& track, const std::string& identity, VideoSource source)
    {
        // Declared first, so they are dropped after the lock.
        std::unique_ptr<VideoFrame> frame;
        std::shared_ptr<VideoFeed> feed;
        Notify notify;

        {
            std::lock_guard lock { mutex_ };

            if (!started_) {
                return;
            }

            Source& bound = tracks_[track];
            bound = { identity, source };

            auto held = std::ranges::find(unbound_, track, [](const auto& entry) -> const std::string& { return entry.first; });

            if (held != unbound_.end()) {
                frame = std::move(held->second);
                unbound_.erase(held);
                notify = put(bound, feed, frame);
            }
        }

        if (notify && *notify) {
            (*notify)();
        }
    }

    void VideoHub::unbind(const std::string& track)
    {
        std::unique_ptr<VideoFrame> released;

        std::lock_guard lock { mutex_ };

        tracks_.erase(track);
        auto held = std::ranges::find(unbound_, track, [](const auto& entry) -> const std::string& { return entry.first; });

        if (held != unbound_.end()) {
            released = std::move(held->second);
            unbound_.erase(held);
        }
    }

    void VideoHub::deliver(std::string_view track, std::unique_ptr<VideoFrame> frame)
    {
        // Each frame holds a buffer of a decoder's pool.
        constexpr std::size_t MAX_UNBOUND = 8;

        std::unique_ptr<VideoFrame> evicted;
        std::shared_ptr<VideoFeed> feed;
        Notify notify;

        {
            std::lock_guard lock { mutex_ };

            if (!started_) {
                return;
            }

            if (auto found = tracks_.find(track); found != tracks_.end()) {
                notify = put(found->second, feed, frame);
            } else {
                auto held = std::ranges::find(unbound_, track, [](const auto& entry) -> std::string_view { return entry.first; });

                if (held != unbound_.end()) {
                    std::swap(held->second, frame);
                } else {
                    if (unbound_.size() >= MAX_UNBOUND) {
                        evicted = std::move(unbound_.front().second);
                        unbound_.erase(unbound_.begin());
                    }

                    unbound_.emplace_back(std::string { track }, std::move(frame));
                }
            }
        }

        if (notify && *notify) {
            (*notify)();
        }
    }

} // namespace detail

} // namespace binguschat::core
