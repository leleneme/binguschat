// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "poll_ranking.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;
    using std::chrono::days;
    using std::chrono::hours;
    using std::chrono::milliseconds;
    using std::chrono::minutes;
    using std::chrono::seconds;

    // Warm: something concerned the user, or the user looked, this recently.
    constexpr milliseconds WARM_WINDOW = hours { 24 };

    // Normal: viewed this recently, or this much going on.
    constexpr milliseconds NORMAL_VIEW_WINDOW = days { 7 };
    constexpr double NORMAL_RELEVANCE_PER_DAY = 1;
    constexpr double NORMAL_ACTIVITY_PER_HOUR = 20;

    // Quiet: at least this much activity.
    constexpr double QUIET_ACTIVITY_PER_HOUR = 1;

    bool within(const std::optional<WallTime>& time, WallTime now, milliseconds window)
    {
        return time && now - *time < window;
    }

} // namespace

std::string_view to_string(PollTier tier) noexcept
{
    switch (tier) {
    case PollTier::WARM:
        return "warm";
    case PollTier::NORMAL:
        return "normal";
    case PollTier::QUIET:
        return "quiet";
    case PollTier::COLD:
        return "cold";
    }

    return "warm";
}

std::optional<PollTier> poll_tier_from(std::string_view text) noexcept
{
    for (PollTier tier : { PollTier::WARM, PollTier::NORMAL, PollTier::QUIET, PollTier::COLD }) {
        if (to_string(tier) == text) {
            return tier;
        }
    }

    return std::nullopt;
}

double decayed(const DecayedCount& count, WallTime now, milliseconds half_life) noexcept
{
    // A clock that went back must not make counts grow.
    auto elapsed = std::max(now - count.updated_at, milliseconds { 0 });
    double halvings = std::chrono::duration<double>(elapsed) / std::chrono::duration<double>(half_life);

    return count.value * std::exp2(-halvings);
}

void observe(DecayedCount& count, double events, WallTime now, milliseconds half_life) noexcept
{
    count.value = decayed(count, now, half_life) + events;
    count.updated_at = std::max(now, count.updated_at);
}

double rate(const DecayedCount& count, WallTime now, milliseconds half_life, milliseconds unit) noexcept
{
    return decayed(count, now, half_life) * std::numbers::ln2 * (std::chrono::duration<double>(unit) / std::chrono::duration<double>(half_life));
}

PollTier target_tier(const PollStats& stats, WallTime now) noexcept
{
    if (within(stats.last_concerning, now, WARM_WINDOW) || within(stats.last_viewed, now, WARM_WINDOW)) {
        return PollTier::WARM;
    }

    double activity_per_hour = rate(stats.activity, now, ACTIVITY_HALF_LIFE, hours { 1 });

    if (rate(stats.relevance, now, RELEVANCE_HALF_LIFE, days { 1 }) >= NORMAL_RELEVANCE_PER_DAY
        || within(stats.last_viewed, now, NORMAL_VIEW_WINDOW) || activity_per_hour >= NORMAL_ACTIVITY_PER_HOUR) {
        return PollTier::NORMAL;
    }

    if (activity_per_hour >= QUIET_ACTIVITY_PER_HOUR) {
        return PollTier::QUIET;
    }

    return PollTier::COLD;
}

PollTier next_tier(PollTier current, PollTier target, bool concerning) noexcept
{
    if (concerning) {
        return PollTier::WARM;
    }

    if (target <= current) {
        return target;
    }

    return static_cast<PollTier>(static_cast<int>(current) + 1);
}

milliseconds poll_pause(PollTier tier) noexcept
{
    switch (tier) {
    case PollTier::WARM:
        return seconds { 5 };
    case PollTier::NORMAL:
        return minutes { 2 };
    case PollTier::QUIET:
        return minutes { 10 };
    case PollTier::COLD:
        return minutes { 60 };
    }

    return minutes { 60 };
}

seconds long_poll_wait(PollTier tier) noexcept
{
    return tier == PollTier::WARM ? seconds { 25 } : seconds { 0 };
}

} // namespace binguschat::core::detail
