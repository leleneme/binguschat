// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/core.hpp"

#include <deque>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace binguschat::core::detail {

// Bookkeeping for files fetched into the cache; starting the transfers and answering the requests
// is up to the caller.
class DownloadQueue {
public:
    // An origin and the name of the file in its folder.
    using AttachmentKey = std::pair<std::string, std::string>;

    struct AttachmentRequest {
        RequestId request;
        std::string attachment_id;
    };

    struct MemberAvatar {
        std::filesystem::path path;
        std::vector<RequestId> waiting;
        bool started = false;
    };

    struct StartedAvatar {
        std::string url;
        std::filesystem::path path;
    };

    // Returns whether the download has to be started: false when one is already on its way.
    [[nodiscard]] bool wait_for_attachment(const AttachmentKey& key, AttachmentRequest request);

    // The requests that were waiting for it.
    std::vector<AttachmentRequest> finish_attachment(const AttachmentKey& key);

    [[nodiscard]] bool account_avatar_running(const std::optional<std::string>& url) const;
    void start_account_avatar(std::string url);
    void finish_account_avatar();

    // Returns whether the avatar was new, so the caller should try to start downloads.
    [[nodiscard]] bool wait_for_member_avatar(const std::string& url, std::filesystem::path path, RequestId request);

    // The next queued avatar, now counted as running, unless `max_running` are already.
    [[nodiscard]] std::optional<StartedAvatar> next_member_avatar(int max_running);

    // The entry that was waiting for the avatar, if it still is known.
    std::optional<MemberAvatar> finish_member_avatar(const std::string& url);

    void forget_running();

private:
    std::map<AttachmentKey, std::vector<AttachmentRequest>> attachments_waiting_;

    std::optional<std::string> account_avatar_;

    std::map<std::string, MemberAvatar> member_avatars_;
    std::deque<std::string> member_avatar_queue_;
    int member_avatars_running_ = 0;
};

} // namespace binguschat::core::detail
