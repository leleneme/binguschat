// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "video_tile.hpp"

namespace binguschat::ui {

VideoTile::VideoTile(QWidget* parent)
    : QRhiWidget { nullptr }
{
    // QRhiWidget asks for composition through QRhi only once its constructor returns, so a tile
    // parented while constructed would leave an already created window drawing without it.
    setParent(parent);
}

VideoTile::~VideoTile() = default;

void VideoTile::show_frame(std::shared_ptr<const core::VideoFrame> frame)
{
    renderer_.set_frame(std::move(frame));
    update();
}

void VideoTile::show_frame(const QVideoFrame& frame)
{
    renderer_.set_frame(frame);
    update();
}

void VideoTile::set_mirrored(bool mirrored)
{
    renderer_.set_mirrored(mirrored);
    update();
}

void VideoTile::set_background(const QColor& color)
{
    background_ = color;
    update();
}

void VideoTile::initialize(QRhiCommandBuffer*)
{
    renderer_.initialize(rhi(), renderTarget()->renderPassDescriptor());
}

void VideoTile::render(QRhiCommandBuffer* buffer)
{
    renderer_.render(buffer, renderTarget(), background_);
}

void VideoTile::releaseResources()
{
    renderer_.release();
}

} // namespace binguschat::ui
