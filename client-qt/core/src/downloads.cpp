// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "downloads.hpp"

namespace binguschat::core::detail {

bool DownloadQueue::attachment_done(const AttachmentKey& key) const
{
    return attachments_done_.contains(key);
}

bool DownloadQueue::wait_for_attachment(const AttachmentKey& key, RequestId request)
{
    auto [waiting, first] = attachments_waiting_.try_emplace(key);
    waiting->second.push_back(request);

    return first;
}

std::vector<RequestId> DownloadQueue::finish_attachment(const AttachmentKey& key, bool succeeded)
{
    auto waiting = attachments_waiting_.extract(key);

    if (succeeded) {
        attachments_done_.insert(key);
    }

    if (waiting.empty()) {
        return { };
    }

    return std::move(waiting.mapped());
}

bool DownloadQueue::account_avatar_running(const std::optional<std::string>& url) const
{
    return account_avatar_ == url;
}

void DownloadQueue::start_account_avatar(std::string url)
{
    account_avatar_ = std::move(url);
}

void DownloadQueue::finish_account_avatar()
{
    account_avatar_.reset();
}

bool DownloadQueue::member_avatar_done(const std::string& url) const
{
    return member_avatars_done_.contains(url);
}

bool DownloadQueue::wait_for_member_avatar(const std::string& url, std::filesystem::path path, RequestId request)
{
    auto [found, added] = member_avatars_.try_emplace(url);
    found->second.path = std::move(path);
    found->second.waiting.push_back(request);

    if (added) {
        member_avatar_queue_.push_back(url);
    }

    return added;
}

std::optional<DownloadQueue::StartedAvatar> DownloadQueue::next_member_avatar(int max_running)
{
    while (member_avatars_running_ < max_running && !member_avatar_queue_.empty()) {
        std::string url = std::move(member_avatar_queue_.front());
        member_avatar_queue_.pop_front();

        auto found = member_avatars_.find(url);

        if (found == member_avatars_.end() || found->second.started) {
            continue;
        }

        found->second.started = true;
        ++member_avatars_running_;

        return StartedAvatar { .url = std::move(url), .path = found->second.path };
    }

    return std::nullopt;
}

std::optional<DownloadQueue::MemberAvatar> DownloadQueue::finish_member_avatar(const std::string& url, bool succeeded)
{
    --member_avatars_running_;
    auto done = member_avatars_.extract(url);

    if (succeeded) {
        member_avatars_done_.insert(url);
    }

    if (done.empty()) {
        return std::nullopt;
    }

    return std::move(done.mapped());
}

void DownloadQueue::forget_running()
{
    account_avatar_.reset();
    attachments_waiting_.clear();
    member_avatars_.clear();
    member_avatar_queue_ = { };
    member_avatars_running_ = 0;
}

void DownloadQueue::forget_finished()
{
    attachments_done_.clear();
    member_avatars_done_.clear();
}

} // namespace binguschat::core::detail
