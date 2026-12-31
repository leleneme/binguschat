// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "storage/storage.hpp"

#include "binguschat/core/overloaded.hpp"
#include "cache.hpp"

#include <filesystem>
#include <format>
#include <utility>

namespace binguschat::core::storage {

Storage::Storage(Store store, std::shared_ptr<detail::Outbox> outbox, std::optional<std::filesystem::path> cache_directory, std::shared_ptr<detail::DebugLog> debug)
    : store_ { std::move(store) }
    , outbox_ { std::move(outbox) }
    , cache_directory_ { std::move(cache_directory) }
    , debug_ { std::move(debug) }
{
}

void Storage::handle(StorageMessage&& message)
{
    auto saved = std::visit(Overloaded {
                                [this](SaveIdSession& save) { return store_.save_id_session(save.session); },
                                [this](SaveGuild& save) { return store_.save_guild(save.guild); },
                                [this](SavePollStats& save) { return store_.save_poll_stats(save.origin, save.stats); },
                                [this](SaveGuildState& save) { return store_.save_guild_state(*save.state); },
                                [this](SavePending& save) { return store_.save_pending(save.message); },
                                [this](RemovePending& remove) { return store_.remove_pending(remove.client_message_id); },
                                [this](SaveDraftMessage& save) { return store_.save_draft(save.draft); },
                                [this](CacheMessages& cache) -> DbResult<void> {
                                    auto cached = store_.cache_messages(cache.origin, cache.messages);

                                    if (!cached) {
                                        return std::unexpected { std::move(cached.error()) };
                                    }

                                    // Files are best effort: whatever cannot be removed now is only a cache.
                                    if (cache_directory_) {
                                        for (const auto& id : *cached) {
                                            std::error_code ignored;
                                            std::filesystem::remove(detail::attachment_path(*cache_directory_, cache.origin, id), ignored);
                                            std::filesystem::remove(detail::thumbnail_path(*cache_directory_, cache.origin, id), ignored);
                                        }
                                    }

                                    return { };
                                },
                                [this](LoadCachedChannel& load) -> DbResult<void> {
                                    auto cached = store_.cached_messages(load.origin, load.channel_id, load.limit);

                                    if (!cached) {
                                        return std::unexpected { std::move(cached.error()) };
                                    }

                                    load.reply(CachedChannel { std::move(cached->first), cached->second });
                                    return { };
                                },
                                [this](ClearIdSession&) { return store_.clear_id_session(); },
                                [this](ForgetAccount& forget) {
                                    auto forgotten = store_.forget_account();

                                    // Files are best effort: whatever cannot be removed now is only a cache.
                                    if (forget.cache_directory) {
                                        std::error_code ignored;
                                        std::filesystem::remove_all(*forget.cache_directory / "attachments", ignored);
                                        std::filesystem::remove_all(*forget.cache_directory / "avatars", ignored);
                                        std::filesystem::remove_all(*forget.cache_directory / "pasted", ignored);
                                    }

                                    return forgotten;
                                },
                                [this](RemoveGuild& remove) {
                                    if (cache_directory_) {
                                        std::error_code ignored;
                                        std::filesystem::remove_all(detail::attachment_folder(*cache_directory_, remove.origin), ignored);
                                    }

                                    return store_.remove_guild(remove.origin);
                                },
                                [this](SweepCache& sweep) -> DbResult<void> {
                                    sweep_cache(sweep);
                                    return { };
                                },
                                [this](CleanCache&) -> DbResult<void> {
                                    clean_cache();
                                    return { };
                                },
                                [this](SaveSetting& save) { return store_.save_setting(save.key, save.value); },
                                [this](SaveMemberVolume& save) { return store_.save_member_volume(save.volume); },
                            },
        message);

    if (!saved) {
        outbox_->push(StorageFailed { std::format("could not save: {}", saved.error().message) });
    }
}

void Storage::sweep_cache(const SweepCache& sweep)
{
    if (!cache_directory_) {
        return;
    }

    report(detail::sweep_cache(*cache_directory_, sweep.keep, std::filesystem::file_time_type::clock::now()));
}

void Storage::clean_cache()
{
    if (cache_directory_) {
        report(detail::clean_cache_leftovers(*cache_directory_, std::filesystem::file_time_type::clock::now()));
    }
}

void Storage::report(const detail::SweepResult& removed)
{
    if (removed.files == 0 || !debug_ || !debug_->recording()) {
        return;
    }

    debug_->add(DebugEntry { .id = 0,
        .at = { },
        .channel = DebugChannel::CORE,
        .direction = DebugDirection::SENT,
        .kind = "Cache",
        .summary = std::format("removed {} cached files, {} bytes", removed.files, removed.bytes),
        .answers = std::nullopt,
        .metadata = { },
        .raw = { } });
}

void Storage::on_unhandled(StorageMessage&& message)
{
    // Writes still count at shutdown; nobody is left to read for.
    if (!std::holds_alternative<LoadCachedChannel>(message)) {
        handle(std::move(message));
    }
}

} // namespace binguschat::core::storage
