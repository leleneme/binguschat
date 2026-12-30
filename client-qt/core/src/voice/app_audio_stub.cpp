// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "voice/app_audio.hpp"

namespace binguschat::core::detail::media {

struct AppAudio::Impl { };

std::unique_ptr<AppAudio> AppAudio::create(Sinks)
{
    return nullptr;
}

AppAudio::AppAudio(std::unique_ptr<Impl> impl)
    : impl_ { std::move(impl) }
{
}

AppAudio::~AppAudio() = default;

void AppAudio::watch(bool) { }

void AppAudio::capture(std::optional<ScreenAudio>) { }

} // namespace binguschat::core::detail::media
