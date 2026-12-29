// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_hub.hpp"

#include <utility>

namespace binguschat::core {

struct VideoInput::Impl { };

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

// No video is sent yet, so no frame is taken.
bool VideoInput::push(const VideoFrameView&)
{
    static_cast<void>(source_);
    return false;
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

    void VideoHub::deliver(std::string_view identity, VideoSource source, std::unique_ptr<VideoFrame> frame)
    {
        std::shared_ptr<VideoFeed> target;

        {
            std::lock_guard lock { mutex_ };

            if (auto found = feeds_.find(identity); found != feeds_.end()) {
                target = found->second[index(source)].lock();
            }
        }

        if (!target) {
            return;
        }

        auto& impl = *target->impl_;
        std::shared_ptr<const std::function<void()>> notify;
        std::unique_ptr<VideoFrame> replaced;

        {
            std::lock_guard lock { impl.mutex };

            replaced = std::exchange(impl.newest, std::move(frame));

            if (!impl.pending && impl.notify) {
                impl.pending = true;
                notify = impl.notify;
            }
        }

        if (notify && *notify) {
            (*notify)();
        }
    }

} // namespace detail

} // namespace binguschat::core
