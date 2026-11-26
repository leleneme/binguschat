// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/core.hpp"

#include <deque>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace binguschat::core::detail {

// What the coordinator knows about files being fetched into the cache: attachments, the account's
// own avatar and other members' avatars. It only keeps the books; starting the transfers and
// answering the requests is up to the caller.
class DownloadQueue {
public:
    using AttachmentKey = std::pair<std::string, std::string>;

    struct MemberAvatar {
        std::filesystem::path path;
        std::vector<RequestId> waiting;
        bool started = false;
    };

    struct StartedAvatar {
        std::string url;
        std::filesystem::path path;
    };

    [[nodiscard]] bool attachment_done(const AttachmentKey& key) const;

    // Returns whether the download has to be started: false when one is already on its way.
    [[nodiscard]] bool wait_for_attachment(const AttachmentKey& key, RequestId request);

    // The requests that were waiting for it.
    std::vector<RequestId> finish_attachment(const AttachmentKey& key, bool succeeded);

    [[nodiscard]] bool account_avatar_running(const std::optional<std::string>& url) const;
    void start_account_avatar(std::string url);
    void finish_account_avatar();

    [[nodiscard]] bool member_avatar_done(const std::string& url) const;

    // Returns whether the avatar was new, so the caller should try to start downloads.
    [[nodiscard]] bool wait_for_member_avatar(const std::string& url, std::filesystem::path path, RequestId request);

    // The next queued avatar, now counted as running, unless `max_running` are already.
    [[nodiscard]] std::optional<StartedAvatar> next_member_avatar(int max_running);

    // The entry that was waiting for the avatar, if it still is known.
    std::optional<MemberAvatar> finish_member_avatar(const std::string& url, bool succeeded);

    // Drops what is in progress, keeping what was already fetched.
    void forget_running();

    void forget_finished();

private:
    std::set<AttachmentKey> attachments_done_;
    std::map<AttachmentKey, std::vector<RequestId>> attachments_waiting_;

    std::optional<std::string> account_avatar_;

    std::map<std::string, MemberAvatar> member_avatars_;
    std::set<std::string> member_avatars_done_;
    std::deque<std::string> member_avatar_queue_;
    int member_avatars_running_ = 0;
};

} // namespace binguschat::core::detail
