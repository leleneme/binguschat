// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace binguschat::core::detail {

enum class LiveOutcome {
    IDLE,
    RELOAD,
    CHANGED,
};

// A list per guild that is loaded in full, then kept current by socket frames. Frames that arrive
// while a load runs wait for it, and a reason to load again while one runs asks for another load.
// Lists are shared with whoever was told about them, and copied only when changed while shared.
template <class State, class Frame>
class LiveList {
public:
    // False when a load is already running: it will start another once it ends.
    bool begin(const std::string& origin)
    {
        if (loading_.insert(origin).second) {
            return true;
        }

        reload_.insert(origin);
        return false;
    }

    // True when the frame was kept for the running load.
    bool buffer(const std::string& origin, Frame&& frame)
    {
        if (!loading_.contains(origin)) {
            return false;
        }

        buffered_[origin].push_back(std::move(frame));
        return true;
    }

    // Ends a load. `loaded` is empty when it failed. `live` is false once nothing keeps the list current.
    template <class Apply>
    LiveOutcome finish(const std::string& origin, bool live, std::optional<State>&& loaded, Apply&& apply)
    {
        loading_.erase(origin);

        if (!live) {
            buffered_.erase(origin);
            reload_.erase(origin);
            return LiveOutcome::IDLE;
        }

        if (reload_.erase(origin) > 0) {
            buffered_.erase(origin);
            return LiveOutcome::RELOAD;
        }

        auto buffered = buffered_.extract(origin);

        if (!loaded && !buffered) {
            return LiveOutcome::IDLE;
        }

        if (loaded) {
            lists_[origin] = std::make_shared<State>(std::move(*loaded));
        }

        if (buffered) {
            State& current = edit(origin);

            for (const auto& frame : buffered.mapped()) {
                apply(current, frame);
            }
        }

        return LiveOutcome::CHANGED;
    }

    State& edit(const std::string& origin)
    {
        auto& list = lists_[origin];

        if (!list) {
            list = std::make_shared<State>();
        } else if (list.use_count() > 1) {
            list = std::make_shared<State>(*list);
        }

        return *list;
    }

    std::shared_ptr<const State> view(const std::string& origin)
    {
        auto& list = lists_[origin];

        if (!list) {
            list = std::make_shared<State>();
        }

        return list;
    }

    // Forgets the guild's list. Returns it, or null if there was none.
    std::shared_ptr<const State> drop(const std::string& origin)
    {
        std::shared_ptr<const State> previous;

        if (auto found = lists_.find(origin); found != lists_.end()) {
            previous = std::move(found->second);
            lists_.erase(found);
        }

        buffered_.erase(origin);
        loading_.erase(origin);
        reload_.erase(origin);
        return previous;
    }

    void clear()
    {
        lists_.clear();
        buffered_.clear();
        loading_.clear();
        reload_.clear();
    }

private:
    std::unordered_map<std::string, std::shared_ptr<State>> lists_;
    std::unordered_map<std::string, std::vector<Frame>> buffered_;
    std::unordered_set<std::string> loading_;
    std::unordered_set<std::string> reload_;
};

} // namespace binguschat::core::detail
