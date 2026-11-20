// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/time.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

// Ranking background guilds for polling (client spec §6, poll ranking): decayed counts of activity
// and of events that concern the user, and the tier they put a guild in. Pure functions of their
// inputs and the time, so the coordinator decides when to evaluate and what to persist.
namespace binguschat::core::detail {

// From most to least often polled; the order matters, tiers compare by it.
enum class PollTier {
    WARM,
    NORMAL,
    QUIET,
    COLD,
};

[[nodiscard]] std::string_view to_string(PollTier tier) noexcept;
[[nodiscard]] std::optional<PollTier> poll_tier_from(std::string_view text) noexcept;

// A count that halves every half-life: `value` as of `updated_at`.
struct DecayedCount {
    double value = 0;
    WallTime updated_at { };
};

// Every persisted fact about polling one guild.
struct PollStats {
    // The last event applied to local state (a snapshot's cursor, for now).
    std::optional<std::string> state_cursor;

    // How far background polling has seen; may be past the state cursor.
    std::optional<std::string> poll_cursor;

    DecayedCount activity;
    DecayedCount relevance;
    std::optional<WallTime> last_viewed;
    std::optional<WallTime> last_concerning;
    PollTier tier = PollTier::WARM;
};

inline constexpr std::chrono::milliseconds ACTIVITY_HALF_LIFE = std::chrono::hours { 24 };
inline constexpr std::chrono::milliseconds RELEVANCE_HALF_LIFE = std::chrono::days { 3 };

// The count's value at `now` (never above its stored value, even if the clock went back).
[[nodiscard]] double decayed(const DecayedCount& count, WallTime now, std::chrono::milliseconds half_life) noexcept;

// Decays the count to `now`, then adds `events`.
void observe(DecayedCount& count, double events, WallTime now, std::chrono::milliseconds half_life) noexcept;

// About how many events per `unit` the count stands for at `now`: value · ln 2 / half-life.
[[nodiscard]] double rate(const DecayedCount& count, WallTime now, std::chrono::milliseconds half_life,
    std::chrono::milliseconds unit) noexcept;

// The tier the statistics call for at `now`: the first row of the spec's table that matches.
[[nodiscard]] PollTier target_tier(const PollStats& stats, WallTime now) noexcept;

// The tier after an evaluation: warm at once when something concerned the user, any hotter tier at
// once, and at most one tier colder than `current` otherwise.
[[nodiscard]] PollTier next_tier(PollTier current, PollTier target, bool concerning) noexcept;

// The time from one poll's answer to the next poll, before jitter and the retention cap.
[[nodiscard]] std::chrono::milliseconds poll_pause(PollTier tier) noexcept;

// How long the guild may hold a poll open when nothing happened.
[[nodiscard]] std::chrono::seconds long_poll_wait(PollTier tier) noexcept;

} // namespace binguschat::core::detail
