// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "backoff.hpp"
#include "cache.hpp"
#include "net/json.hpp"
#include "net/timestamp.hpp"
#include "validation.hpp"

#include <algorithm>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <ranges>
#include <set>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;
    using std::chrono::milliseconds;

    constexpr int HISTORY_PAGE = 50;

    // An open channel keeps at most this many messages; older ones are dropped and paged in again.
    constexpr std::size_t MAX_WINDOW = 1000;

    // Files per message, as the guild allows.
    constexpr std::size_t MAX_ATTACHMENTS = 10;

    // UTF-8 bytes of one emoji; the guild allows 32 UTF-16 code units.
    constexpr std::size_t MAX_EMOJI_BYTES = 128;

    // UTF-8 bytes of a message kind; the guild allows 32 UTF-16 code units.
    constexpr std::size_t MAX_KIND_BYTES = 128;

    // Link previews: how many a message shows, and the bytes of their URLs and texts, somewhat more than
    // guilds send.
    constexpr std::size_t MAX_EMBEDS = 10;
    constexpr std::size_t MAX_EMBED_URL_BYTES = 4096;
    constexpr std::size_t MAX_EMBED_TEXT_BYTES = 8192;
    constexpr int MAX_EMBED_SIDE = 20'000;

    // Automatic attempts at a message before it is left for the user to retry.
    constexpr int MAX_SEND_ATTEMPTS = 5;

    // Retries wait 2, 4, 8 ... seconds.
    constexpr milliseconds SEND_RETRY_MIN = 2s;
    constexpr Backoff SEND_BACKOFF { SEND_RETRY_MIN, SEND_RETRY_MIN * 1024, 10 };

    // How long to wait after slowmode or a rate limit that did not say.
    constexpr milliseconds SLOW_DOWN_WAIT = 5s;

    enum class SendFailure {
        // Slowmode, a rate limit or another protocol version: wait as long as asked, and it is not held
        // against the message.
        SLOW_DOWN,
        // The network, a busy guild, a broken answer: try again later.
        TRANSIENT,
        // The guild refused this message (permissions, validation, no session): only the user can
        // decide what to do.
        REFUSED,
    };

    SendFailure classify(const Failure& failure)
    {
        if (failure.kind == FailureKind::SERVER) {
            if (failure.code == "slowmode" || failure.code == "rate_limited" || failure.code == "upload_rate_limited"
                || is_outdated(failure)) {
                return SendFailure::SLOW_DOWN;
            }

            // unexpected_response: an error without the guild's envelope, such as a proxy's 502.
            // Too many pending uploads clears as they are sent or expire.
            if (failure.code == "service_busy" || failure.code == "unexpected_response" || failure.code == "identity_revalidation_required"
                || failure.code == "too_many_pending_attachments") {
                return SendFailure::TRANSIENT;
            }

            return SendFailure::REFUSED;
        }

        if (failure.kind == FailureKind::NOT_SIGNED_IN || failure.kind == FailureKind::INVALID_INPUT) {
            return SendFailure::REFUSED;
        }

        return SendFailure::TRANSIENT;
    }

    Failure invalid(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = std::move(message) };
    }

    using MessagePtr = std::shared_ptr<const Message>;

    bool by_cursor(const MessagePtr& a, const MessagePtr& b)
    {
        return cursor_after(b->cursor, a->cursor);
    }

    std::vector<MessagePtr> shared(std::vector<Message>&& messages)
    {
        std::vector<MessagePtr> shown;
        shown.reserve(messages.size());

        for (auto& message : messages) {
            shown.push_back(std::make_shared<const Message>(std::move(message)));
        }

        return shown;
    }

    // False when nothing changed.
    bool toggle_reaction(Message& message, const std::string& emoji, bool add)
    {
        auto& reactions = message.reactions;
        auto found = std::ranges::find(reactions, emoji, &Reaction::emoji);

        if ((found != reactions.end() && found->me) == add) {
            return false;
        }

        if (add && found == reactions.end()) {
            reactions.push_back(Reaction { .emoji = emoji, .count = 1, .me = true });
        } else if (add) {
            ++found->count;
            found->me = true;
        } else if (found->count <= 1) {
            reactions.erase(found);
        } else {
            --found->count;
            found->me = false;
        }

        return true;
    }

    std::optional<std::vector<Reaction>> to_reactions(std::vector<net::guild_api::ReactionData>&& data)
    {
        std::vector<Reaction> reactions;
        reactions.reserve(data.size());

        for (auto& reaction : data) {
            if (reaction.emoji.empty() || reaction.emoji.size() > MAX_EMOJI_BYTES || reaction.count < 1
                || std::ranges::contains(reactions, reaction.emoji, &Reaction::emoji)) {
                return std::nullopt;
            }

            reactions.push_back(Reaction { .emoji = std::move(reaction.emoji), .count = reaction.count, .me = reaction.me });
        }

        return reactions;
    }

    // Broken previews are left out: the message is fine without them.
    std::vector<Embed> to_embeds(std::vector<net::guild_api::EmbedData>&& data)
    {
        auto web = [](std::string_view url) {
            return url.size() <= MAX_EMBED_URL_BYTES && (url.starts_with("https://") || url.starts_with("http://"));
        };

        auto media = [](std::string_view url) { return url.size() <= MAX_EMBED_URL_BYTES && url.starts_with("https://"); };
        auto fits = [](const std::optional<std::string>& text) { return !text || text->size() <= MAX_EMBED_TEXT_BYTES; };
        auto side = [](std::optional<int> value) { return value && *value > 0 && *value <= MAX_EMBED_SIDE; };

        std::vector<Embed> embeds;

        for (auto& item : data) {
            if (embeds.size() == MAX_EMBEDS) {
                break;
            }

            if (!web(item.url) || item.site_name.size() > MAX_EMBED_TEXT_BYTES || !fits(item.title) || !fits(item.description)) {
                continue;
            }

            Embed embed {
                .url = std::move(item.url),
                .site_name = std::move(item.site_name),
                .title = std::move(item.title),
                .description = std::move(item.description),
                .image_url = { },
                .image_width = { },
                .image_height = { },
                .video_url = { },
                .published_at = { },
            };

            if (item.image && media(item.image->url)) {
                embed.image_url = std::move(item.image->url);

                if (side(item.image->width) && side(item.image->height)) {
                    embed.image_width = item.image->width;
                    embed.image_height = item.image->height;
                }
            }

            if (item.video && media(item.video->url)) {
                embed.video_url = std::move(item.video->url);
            }

            if (item.published_at) {
                if (auto time = net::parse_timestamp(*item.published_at)) {
                    embed.published_at = *time;
                }
            }

            embeds.push_back(std::move(embed));
        }

        return embeds;
    }

    // Takes this member's own `me` from what it had: the guild's copy describes another member.
    void keep_own_reactions(const std::vector<Reaction>& had, std::vector<Reaction>& reactions)
    {
        for (auto& reaction : reactions) {
            auto found = std::ranges::find(had, reaction.emoji, &Reaction::emoji);
            reaction.me = found != had.end() && found->me;
        }
    }

    Message* find_in(std::vector<Message>& messages, std::string_view id)
    {
        auto found = std::ranges::find(messages, id, &Message::id);
        return found == messages.end() ? nullptr : &*found;
    }

} // namespace

std::expected<Message, Failure> to_message(net::guild_api::MessageData&& data)
{
    auto broken = [](std::string_view what) {
        return std::unexpected { Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = std::format("a message has {}", what) } };
    };

    if (!is_uuid(data.id) || !is_uuid(data.channel_id) || !is_uuid(data.author_member_id) || !is_uuid(data.client_message_id)
        || !std::ranges::all_of(data.mentions, is_uuid)
        || (data.reply_to && (!is_uuid(data.reply_to->id) || !is_uuid(data.reply_to->author_member_id) || !is_cursor(data.reply_to->cursor)))) {
        return broken("a malformed ID");
    }

    if (!is_cursor(data.cursor) || data.revision < 1) {
        return broken("a malformed cursor or revision");
    }

    if (data.kind && (data.kind->empty() || data.kind->size() > MAX_KIND_BYTES)) {
        return broken("a malformed kind");
    }

    auto created_at = net::parse_timestamp(data.created_at);
    std::optional<WallTime> edited_at;

    if (data.edited_at) {
        edited_at = net::parse_timestamp(*data.edited_at);
    }

    if (!created_at || (data.edited_at && !edited_at)) {
        return broken("a malformed time");
    }

    Message message {
        .id = std::move(data.id),
        .channel_id = std::move(data.channel_id),
        .author_member_id = std::move(data.author_member_id),
        .client_message_id = std::move(data.client_message_id),
        .content = std::move(data.content),
        .revision = data.revision,
        .cursor = std::move(data.cursor),
        .created_at = *created_at,
        .edited_at = edited_at,
        .deleted = data.deleted,
        .attachments = { },
        .mentions = std::move(data.mentions),
        .reply_to = std::nullopt,
        .reactions = { },
        .pinned = data.pinned.value_or(false),
        .kind = std::move(data.kind).value_or(std::string { MESSAGE_KIND_DEFAULT }),
        .embeds = data.embeds ? to_embeds(std::move(*data.embeds)) : std::vector<Embed> { },
    };

    if (data.reactions) {
        auto reactions = to_reactions(std::move(*data.reactions));

        if (!reactions) {
            return broken("malformed reactions");
        }

        message.reactions = std::move(*reactions);
    }

    if (data.reply_to) {
        message.reply_to = ReplyPreview {
            .id = std::move(data.reply_to->id),
            .cursor = std::move(data.reply_to->cursor),
            .author_member_id = std::move(data.reply_to->author_member_id),
            .excerpt = std::move(data.reply_to->excerpt),
            .deleted = data.reply_to->deleted,
        };
    }

    for (auto& attachment : data.attachments) {
        if (!is_uuid(attachment.id)) {
            return broken("an attachment with a malformed ID");
        }

        message.attachments.push_back(Attachment {
            .id = std::move(attachment.id),
            .filename = std::move(attachment.filename),
            .size = attachment.size,
            .url = std::move(attachment.url),
            .width = attachment.width,
            .height = attachment.height,
            .content_type = std::move(attachment.content_type),
            .hash = std::move(attachment.hash),
            .thumbnail_hash = std::move(attachment.thumbnail_hash),
        });
    }

    return message;
}

std::optional<Message> parse_message(const std::string& json)
{
    auto data = net::parse_json<net::guild_api::MessageData>(json);

    if (!data) {
        return std::nullopt;
    }

    auto message = to_message(std::move(*data));
    return message ? std::optional { std::move(*message) } : std::nullopt;
}

void Coordinator::handle_open_channel(OpenChannel&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id)) {
        outbox_->push(ChannelMessagesFailed { command.request, command.origin, command.channel_id, command.view,
            Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "no_guild_session", .message = "no session with this guild, or no such channel" } });
        return;
    }

    ViewKey key { command.origin, command.channel_id, command.view };
    auto [found, opened] = windows_.try_emplace(key);
    found->second.data.origin = command.origin;
    found->second.data.channel_id = command.channel_id;
    found->second.data.view = command.view;

    // A channel opened now shows what the cache has while the guild is asked.
    if (opened) {
        auto self = *self_;
        std::string origin = command.origin;
        std::string channel_id = command.channel_id;
        std::uint64_t view = command.view;

        static_cast<void>(storage_.send(storage::LoadCachedChannel {
            .origin = origin,
            .channel_id = channel_id,
            .limit = HISTORY_PAGE,
            .reply = [self, origin, channel_id, view](storage::CachedChannel cached) {
                static_cast<void>(self.reply(CachedChannelLoaded { origin, channel_id, view, std::move(cached) }));
            },
        }));
    }

    load_history(key, HistoryFlow::Kind::LATEST, command.request);
}

void Coordinator::handle_cached_channel(CachedChannelLoaded&& loaded)
{
    ViewKey key { loaded.origin, loaded.channel_id, loaded.view };
    auto found = windows_.find(key);

    // Closed, or the guild answered first: it knows better.
    if (found == windows_.end() || found->second.fetched || !found->second.data.messages.empty() || loaded.cached.messages.empty()) {
        return;
    }

    ChannelMessages& data = found->second.data;
    data.messages = shared(std::move(loaded.cached.messages));
    data.has_older = true;
    data.cached = true;
    publish_window(key);
}

void Coordinator::handle_close_channel(CloseChannel&& command)
{
    windows_.erase(ViewKey { command.origin, command.channel_id, command.view });
}

void Coordinator::handle_load_older(LoadOlderMessages&& command)
{
    ViewKey key { command.origin, command.channel_id, command.view };
    auto found = windows_.find(key);

    if (found == windows_.end()) {
        outbox_->push(ChannelMessagesFailed { command.request, command.origin, command.channel_id, command.view, invalid("the channel is not open") });
        return;
    }

    // Nothing older, or a load already running: the current window is the answer.
    if (!found->second.data.has_older || found->second.loading) {
        publish_window(key);
        return;
    }

    load_history(key, HistoryFlow::Kind::OLDER, command.request);
}

void Coordinator::handle_load_newer(LoadNewerMessages&& command)
{
    ViewKey key { command.origin, command.channel_id, command.view };
    auto found = windows_.find(key);

    if (found == windows_.end()) {
        outbox_->push(ChannelMessagesFailed { command.request, command.origin, command.channel_id, command.view, invalid("the channel is not open") });
        return;
    }

    if (!found->second.data.has_newer || found->second.loading) {
        publish_window(key);
        return;
    }

    load_history(key, HistoryFlow::Kind::NEWER, command.request);
}

void Coordinator::handle_load_around(LoadMessagesAround&& command)
{
    ViewKey key { command.origin, command.channel_id, command.view };
    auto found = windows_.find(key);

    if (found == windows_.end()) {
        outbox_->push(ChannelMessagesFailed { command.request, command.origin, command.channel_id, command.view, invalid("the channel is not open") });
        return;
    }

    // The page ends at the message itself, which asks for the cursor after it.
    auto cursor = parse_cursor(command.cursor);

    if (!cursor || *cursor == std::numeric_limits<std::int64_t>::max()) {
        outbox_->push(ChannelMessagesFailed { command.request, command.origin, command.channel_id, command.view, invalid("not a valid cursor") });
        return;
    }

    Window& window = found->second;
    ++window.generation;
    window.latest = false;
    window.later.clear();
    window.reload = false;

    load_history(key, HistoryFlow::Kind::AROUND, command.request, *cursor + 1);
}

void Coordinator::load_history(const ViewKey& key, HistoryFlow::Kind kind, RequestId reply_to, std::optional<std::int64_t> around)
{
    Window& window = windows_.at(key);
    std::optional<std::string> before;
    std::optional<std::string> after;

    if (kind == HistoryFlow::Kind::OLDER && !window.data.messages.empty()) {
        before = window.data.messages.front()->cursor;
    }

    if (kind == HistoryFlow::Kind::NEWER && !window.data.messages.empty()) {
        after = window.data.messages.back()->cursor;
    }

    if (kind == HistoryFlow::Kind::LATEST) {
        window.latest = true;
    }

    // `before` leaves its cursor out: the page before the next one ends at the message itself.
    if (around) {
        before = std::to_string(*around);
    }

    RequestId request = internal_request();
    window.loading = true;
    window.missed = false;
    flows_[request.value] = HistoryFlow { .kind = kind, .origin = key.origin, .channel_id = key.channel_id, .view = key.view, .generation = window.generation, .reply_to = reply_to };
    send_guild(request, key.origin, net::guild_api::messages(key.origin, key.channel_id, before, after, HISTORY_PAGE));
}

void Coordinator::advance(RequestId request, HistoryFlow& flow, net::HttpResult&& result)
{
    auto page = net::decode_response<std::vector<net::guild_api::MessageData>>(std::move(result));

    if (!page) {
        fail(request, failure_from(page.error()));
        return;
    }

    std::vector<Message> messages;
    messages.reserve(page->size());

    for (auto& data : *page) {
        auto message = to_message(std::move(data));

        if (!message || message->channel_id != flow.channel_id) {
            fail(request, message ? Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "a message from another channel" }
                                  : std::move(message.error()));
            return;
        }

        messages.push_back(std::move(*message));
    }

    HistoryFlow done = std::move(flow);
    flows_.erase(request.value);

    ViewKey key { done.origin, done.channel_id, done.view };
    auto found = windows_.find(key);

    // Closed while loading, or replaced by a page around a message.
    if (found == windows_.end() || found->second.generation != done.generation) {
        return;
    }

    ChannelMessages& data = found->second.data;
    bool full = messages.size() == static_cast<std::size_t>(HISTORY_PAGE);
    found->second.loading = false;

    if (!messages.empty()) {
        save(storage::CacheMessages { done.origin, messages });
    }

    // Nothing at or before the message any more: the latest page instead.
    if (done.kind == HistoryFlow::Kind::AROUND && messages.empty()) {
        load_history(key, HistoryFlow::Kind::LATEST, done.reply_to);
        return;
    }

    // Pages come newest first, except newer ones.
    if (done.kind != HistoryFlow::Kind::NEWER) {
        std::ranges::reverse(messages);
    }

    std::vector<MessagePtr> loaded = shared(std::move(messages));

    if (done.kind == HistoryFlow::Kind::AROUND) {
        data.messages = std::move(loaded);
        data.has_older = full;
        data.has_newer = true;
        data.cached = false;
        found->second.fetched = true;
    } else if (done.kind == HistoryFlow::Kind::LATEST) {
        // What the cache showed may be stale; live events that arrived meanwhile are newer and stay.
        if ((data.cached || data.has_newer) && loaded.empty()) {
            data.messages.clear();
        }

        if (data.has_newer) {
            std::ranges::move(shared(std::move(found->second.later)), std::back_inserter(data.messages));
        }

        found->second.latest = false;
        found->second.later.clear();
        data.has_newer = false;
        data.cached = false;
        found->second.fetched = true;

        if (!loaded.empty()) {
            const std::string newest = loaded.back()->cursor;

            for (auto& message : data.messages) {
                if (cursor_after(message->cursor, newest)) {
                    loaded.push_back(std::move(message));
                }
            }

            data.messages = std::move(loaded);
        }

        data.has_older = full;
    } else if (done.kind == HistoryFlow::Kind::NEWER) {
        std::erase_if(loaded, [&](const MessagePtr& message) {
            return !data.messages.empty() && !cursor_after(message->cursor, data.messages.back()->cursor);
        });

        std::ranges::move(loaded, std::back_inserter(data.messages));
        data.has_newer = data.has_newer && (full || found->second.missed);

        if (data.messages.size() > MAX_WINDOW) {
            data.messages.erase(data.messages.begin(), data.messages.end() - static_cast<std::ptrdiff_t>(MAX_WINDOW));
            data.has_older = true;
        }
    } else {
        std::erase_if(loaded, [&](const MessagePtr& message) {
            return !data.messages.empty() && !cursor_after(data.messages.front()->cursor, message->cursor);
        });

        data.messages.insert(data.messages.begin(), std::make_move_iterator(loaded.begin()), std::make_move_iterator(loaded.end()));
        data.has_older = full;

        // Scrolling back drops the newest end, which pages in again on the way down.
        if (data.messages.size() > MAX_WINDOW) {
            data.messages.erase(data.messages.begin() + static_cast<std::ptrdiff_t>(MAX_WINDOW), data.messages.end());
            data.has_newer = true;
        }
    }

    publish_window(key);
    reload_if_asked(key);
}

void Coordinator::history_failed(const HistoryFlow& flow, Failure failure)
{
    ViewKey key { flow.origin, flow.channel_id, flow.view };

    // A page for a window that was replaced meanwhile: the newer one is still loading.
    if (auto found = windows_.find(key); found != windows_.end() && found->second.generation != flow.generation) {
        return;
    }

    if (auto found = windows_.find(key); found != windows_.end()) {
        found->second.loading = false;

        if (flow.kind == HistoryFlow::Kind::LATEST) {
            found->second.latest = false;
            found->second.later.clear();
        }
    }

    outbox_->push(ChannelMessagesFailed { flow.reply_to, flow.origin, flow.channel_id, flow.view, std::move(failure) });
    reload_if_asked(key);
}

void Coordinator::reload_if_asked(const ViewKey& key)
{
    auto found = windows_.find(key);

    if (found != windows_.end() && found->second.reload && guilds_.contains(key.origin)) {
        found->second.reload = false;
        load_history(key, HistoryFlow::Kind::LATEST, RequestId { });
    }
}

void Coordinator::reload_windows(const std::string& origin)
{
    for (auto& [key, window] : windows_) {
        if (key.origin != origin) {
            continue;
        }

        if (window.loading) {
            window.reload = true;
        } else {
            load_history(key, HistoryFlow::Kind::LATEST, RequestId { });
        }
    }
}

std::ranges::subrange<std::map<Coordinator::ViewKey, Coordinator::Window>::iterator> Coordinator::channel_windows(
    const std::string& origin, const std::string& channel_id)
{
    return { windows_.lower_bound(ViewKey { origin, channel_id, 0 }),
        windows_.upper_bound(ViewKey { origin, channel_id, std::numeric_limits<std::uint64_t>::max() }) };
}

void Coordinator::publish_window(const ViewKey& key)
{
    auto found = windows_.find(key);

    if (found == windows_.end()) {
        return;
    }

    auto published = std::make_shared<ChannelMessages>(found->second.data);

    std::ranges::move(unsent_.pending_in(key.origin, key.channel_id), std::back_inserter(published->pending));

    outbox_->push(ChannelMessagesChanged { std::move(published) });
}

void Coordinator::publish_channel_of(const PendingMessage& message)
{
    for (const auto& entry : channel_windows(message.origin, message.channel_id)) {
        publish_window(entry.first);
    }
}

void Coordinator::apply_message(const std::string& origin, Message&& message, bool publish_all)
{
    enum class Placed {
        // Not newer than what the view has, or not in its reach.
        IGNORED,
        // After the view's window: it arrives with the newer page that holds it.
        HELD,
        SHOWN,
    };

    auto views = channel_windows(origin, message.channel_id);

    if (views.empty()) {
        return;
    }

    auto fresh = std::make_shared<const Message>(std::move(message));

    auto place = [&](Window& window) {
        auto& messages = window.data.messages;
        auto existing = find_shown(messages, fresh->id);

        if (existing != messages.end()) {
            // Delivery is at least once and answers race events: only a newer revision counts.
            if (fresh->revision <= (*existing)->revision) {
                return Placed::IGNORED;
            }

            *existing = fresh;
        } else if (window.data.has_newer && (messages.empty() || cursor_after(fresh->cursor, messages.back()->cursor))) {
            if (auto held = std::ranges::find(window.later, fresh->id, &Message::id); window.latest && held != window.later.end()) {
                if (fresh->revision > held->revision) {
                    *held = *fresh;
                }
            } else if (window.latest) {
                window.later.push_back(*fresh);
            } else if (window.loading) {
                window.missed = true;
            }

            return Placed::HELD;
        } else if (messages.empty() || cursor_after(fresh->cursor, messages.back()->cursor)) {
            messages.push_back(fresh);
        } else if (!window.data.has_older || cursor_after(fresh->cursor, messages.front()->cursor)) {
            // Inside the window: an older message that was not there.
            messages.insert(std::ranges::upper_bound(messages, fresh, by_cursor), fresh);
        } else {
            // Before the window: it arrives with the older page that holds it.
            return Placed::IGNORED;
        }

        if (messages.size() > MAX_WINDOW && window.data.has_newer) {
            messages.pop_back();
        } else if (messages.size() > MAX_WINDOW) {
            messages.erase(messages.begin());
            window.data.has_older = true;
        }

        return Placed::SHOWN;
    };

    bool keep = false;

    for (auto& [key, window] : views) {
        Placed placed = place(window);
        keep = keep || placed != Placed::IGNORED;

        if (placed == Placed::SHOWN || publish_all) {
            publish_window(key);
        }
    }

    if (keep) {
        save(storage::CacheMessages { origin, { *fresh } });
    }
}

void Coordinator::apply_message_event(const std::string& origin, const net::guild_api::EventFrame& frame)
{
    auto data = net::parse_json<net::guild_api::MessageData>(frame.data.str);

    // Null data: the message is gone; a later event says so with its tombstone.
    if (!data) {
        return;
    }

    auto message = to_message(std::move(*data));

    if (!message) {
        return;
    }

    // One of ours whose answer has not arrived: client message IDs are our own random UUIDs.
    if (unsent_.contains(message->client_message_id)) {
        std::string client_message_id = message->client_message_id;
        message_sent(origin, client_message_id, std::move(*message));
        return;
    }

    for (auto& entry : channel_windows(origin, message->channel_id)) {
        if (auto had = find_shown(entry.second.data.messages, message->id); had != entry.second.data.messages.end()) {
            keep_own_reactions((*had)->reactions, message->reactions);
            break;
        }
    }

    apply_message(origin, std::move(*message));
}

void Coordinator::apply_embeds_event(const std::string& origin, const net::guild_api::EventFrame& frame)
{
    auto data = net::parse_json<net::guild_api::MessageEmbedsData>(frame.data.str);

    if (!data || !frame.channel_id || !is_uuid(data->message_id)) {
        return;
    }

    std::vector<Embed> embeds = to_embeds(std::move(data->embeds));
    std::optional<Message> saved;

    for (auto& [key, window] : channel_windows(origin, *frame.channel_id)) {
        auto shown = find_shown(window.data.messages, data->message_id);
        Message* held = shown == window.data.messages.end() ? find_in(window.later, data->message_id) : nullptr;
        const Message* current = shown != window.data.messages.end() ? shown->get() : held;

        // Another revision comes with its own.
        if (!current || current->deleted || current->revision != data->revision) {
            continue;
        }

        Message updated = *current;
        updated.embeds = embeds;
        saved = updated;

        if (held) {
            *held = std::move(updated);
        } else {
            *shown = std::make_shared<const Message>(std::move(updated));
            publish_window(key);
        }
    }

    if (saved) {
        save(storage::CacheMessages { origin, { std::move(*saved) } });
    }
}

void Coordinator::apply_reactions_event(const std::string& origin, const net::guild_api::EventFrame& frame)
{
    auto data = net::parse_json<net::guild_api::MessageReactionsData>(frame.data.str);

    if (!data || !frame.channel_id || !is_uuid(data->message_id) || !is_uuid(data->member_id)) {
        return;
    }

    auto reactions = to_reactions(std::move(data->reactions));
    auto guild = guilds_.find(origin);
    auto views = channel_windows(origin, *frame.channel_id);

    if (!reactions || guild == guilds_.end() || views.empty()) {
        return;
    }

    bool own = data->member_id == guild->second.guild.member_id;
    std::optional<Message> saved;

    for (auto& [key, window] : views) {
        auto shown = find_shown(window.data.messages, data->message_id);
        Message* held = shown == window.data.messages.end() ? find_in(window.later, data->message_id) : nullptr;
        const Message* current = shown != window.data.messages.end() ? shown->get() : held;

        if (!current || current->deleted) {
            continue;
        }

        Message updated = *current;
        updated.reactions = *reactions;

        if (!own) {
            keep_own_reactions(current->reactions, updated.reactions);
        }

        saved = updated;

        if (held) {
            *held = std::move(updated);
        } else {
            *shown = std::make_shared<const Message>(std::move(updated));
            publish_window(key);
        }
    }

    if (saved) {
        save(storage::CacheMessages { origin, { std::move(*saved) } });
    }
}

void Coordinator::handle_send(SendMessage&& command)
{
    RequestId request = command.request;

    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id)) {
        outbox_->push(MessageActionFailed { request,
            Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "no_guild_session", .message = "no session with this guild, or no such channel" } });
        return;
    }

    if (command.content.empty() && command.files.empty()) {
        outbox_->push(MessageActionFailed { request, invalid("a message needs content or files") });
        return;
    }

    if (command.reply_to_id && !is_uuid(*command.reply_to_id)) {
        outbox_->push(MessageActionFailed { request, invalid("a reply needs a message ID") });
        return;
    }

    if (command.files.size() > MAX_ATTACHMENTS
        || std::ranges::any_of(command.files, [](const auto& file) { return file.filename().empty(); })) {
        outbox_->push(MessageActionFailed { request, invalid(std::format("at most {} files, each with a name", MAX_ATTACHMENTS)) });
        return;
    }

    typing_sent(command.origin, command.channel_id);

    PendingMessage queued = queue_message(std::move(command));
    outbox_->push(MessageQueued { request, queued });
    publish_channel_of(queued);
    run_unsent();
}

PendingMessage Coordinator::queue_message(SendMessage&& command)
{
    PendingMessage message {
        .client_message_id = new_uuid(),
        .origin = std::move(command.origin),
        .channel_id = std::move(command.channel_id),
        .content = std::move(command.content),
        .attachments = { },
        .reply_to_id = std::move(command.reply_to_id),
        .created_at = wall_now(),
        .state = PendingState::SENDING,
        .attempts = 0,
        .failure_code = { },
        .failure_message = { },
    };

    command.thumbnails.resize(command.files.size());

    for (auto [file, thumbnail] : std::views::zip(command.files, command.thumbnails)) {
        std::u8string name = file.filename().u8string();
        message.attachments.push_back(PendingAttachment {
            .path = std::move(file),
            .filename = { name.begin(), name.end() },
            .attachment_id = std::nullopt,
            .thumbnail = std::move(thumbnail),
        });
    }

    unsent_.add(message, wall_now());
    save(storage::SavePending { message });
    return message;
}

void Coordinator::handle_retry(RetryMessage&& command)
{
    Outgoing* outgoing = unsent_.find(command.client_message_id);

    if (outgoing == nullptr || outgoing->message.state != PendingState::FAILED) {
        return;
    }

    outgoing->message.state = PendingState::SENDING;
    outgoing->message.attempts = 0;
    outgoing->message.failure_code.clear();
    outgoing->message.failure_message.clear();
    outgoing->next_attempt = wall_now();

    save_outgoing(*outgoing);
    publish_channel_of(outgoing->message);
    run_unsent();
}

void Coordinator::handle_discard(DiscardMessage&& command)
{
    // One already on its way may still arrive; the guild then shows it like any other message.
    std::optional<PendingMessage> message = unsent_.remove(command.client_message_id);

    if (!message) {
        return;
    }

    save(storage::RemovePending { message->client_message_id });
    publish_channel_of(*message);
    run_unsent();
}

void Coordinator::run_unsent()
{
    // By ID: starting one can fail another synchronously and change the list.
    for (const auto& id : unsent_.due(wall_now())) {
        if (Outgoing* outgoing = unsent_.find(id); outgoing != nullptr && !outgoing->in_flight) {
            start_send(*outgoing);
        }
    }
}

void Coordinator::start_send(Outgoing& outgoing)
{
    RequestId request = internal_request();
    const PendingMessage& message = outgoing.message;
    outgoing.in_flight = true;

    // Files first, one at a time, each with its thumbnail; the message goes once the guild has them all.
    auto thumbnail_waits = [](const PendingAttachment& file) {
        std::error_code error;
        return !file.thumbnail_sent && !file.thumbnail.empty() && std::filesystem::exists(file.thumbnail, error);
    };

    auto upload = std::ranges::find_if(message.attachments,
        [&](const PendingAttachment& file) { return !file.attachment_id || thumbnail_waits(file); });

    if (upload != message.attachments.end()) {
        auto index = static_cast<std::size_t>(upload - message.attachments.begin());

        if (upload->attachment_id) {
            flows_[request.value] = ThumbnailFlow { .origin = message.origin, .client_message_id = message.client_message_id, .index = index };
            send_guild(request, message.origin, net::guild_api::upload_thumbnail(message.origin, *upload->attachment_id, upload->thumbnail));
            return;
        }

        flows_[request.value] = UploadFlow { .origin = message.origin, .client_message_id = message.client_message_id, .index = index };
        send_guild(request, message.origin, net::guild_api::upload_attachment(message.origin, upload->path, upload->filename));
        return;
    }

    net::guild_api::SendMessageBody body {
        .client_message_id = message.client_message_id,
        .content = message.content.empty() ? std::nullopt : std::optional { message.content },
        .attachment_ids = { },
        .reply_to_id = message.reply_to_id,
    };

    for (const auto& file : message.attachments) {
        body.attachment_ids.push_back(*file.attachment_id);
    }

    flows_[request.value] = SendFlow { .origin = message.origin, .client_message_id = message.client_message_id };
    send_guild(request, message.origin, net::guild_api::send_message(message.origin, message.channel_id, body));
}

void Coordinator::advance(RequestId request, UploadFlow& flow, net::HttpResult&& result)
{
    auto uploaded = net::decode_response<net::guild_api::AttachmentData>(std::move(result));

    if (!uploaded || !is_uuid(uploaded->id)) {
        fail(request, uploaded ? Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "an upload without a valid ID" }
                               : failure_from(uploaded.error()));
        return;
    }

    UploadFlow done = std::move(flow);
    flows_.erase(request.value);
    Outgoing* outgoing = unsent_.find(done.client_message_id);

    // Discarded while uploading: the guild drops the unsent upload after an hour.
    if (outgoing == nullptr || done.index >= outgoing->message.attachments.size()) {
        return;
    }

    outgoing->message.attachments[done.index].attachment_id = std::move(uploaded->id);
    save_outgoing(*outgoing);
    start_send(*outgoing);
}

void Coordinator::advance(RequestId request, ThumbnailFlow& flow, net::HttpResult&& result)
{
    if (auto sent = net::decode_response<net::NoContent>(std::move(result)); !sent) {
        fail(request, failure_from(sent.error()));
        return;
    }

    ThumbnailFlow done = std::move(flow);
    flows_.erase(request.value);
    thumbnail_finished(done);
}

void Coordinator::thumbnail_finished(const ThumbnailFlow& flow)
{
    Outgoing* outgoing = unsent_.find(flow.client_message_id);

    if (outgoing == nullptr || flow.index >= outgoing->message.attachments.size()) {
        return;
    }

    outgoing->message.attachments[flow.index].thumbnail_sent = true;
    start_send(*outgoing);
}

void Coordinator::advance(RequestId request, SendFlow& flow, net::HttpResult&& result)
{
    auto data = net::decode_response<net::guild_api::MessageData>(std::move(result));

    if (!data) {
        fail(request, failure_from(data.error()));
        return;
    }

    auto message = to_message(std::move(*data));

    if (!message) {
        fail(request, std::move(message.error()));
        return;
    }

    SendFlow done = std::move(flow);
    flows_.erase(request.value);
    message_sent(done.origin, done.client_message_id, std::move(*message));
}

void Coordinator::message_sent(const std::string& origin, const std::string& client_message_id, Message&& message)
{
    // Already reported (the socket's event and the answer both say so), or discarded meanwhile:
    // it is an ordinary message now.
    if (!unsent_.remove(client_message_id)) {
        apply_message(origin, std::move(message));
        return;
    }

    save(storage::RemovePending { client_message_id });
    outbox_->push(MessageSent { origin, client_message_id, message });

    // The channel changes either way: the message stopped being pending.
    apply_message(origin, std::move(message), true);

    run_unsent();
}

void Coordinator::send_failed(const SendFlow& flow, const Failure& failure)
{
    Outgoing* outgoing = unsent_.find(flow.client_message_id);

    // Discarded while it was on its way.
    if (outgoing == nullptr) {
        return;
    }

    outgoing->in_flight = false;
    PendingMessage& message = outgoing->message;
    message.failure_code = failure.code;
    message.failure_message = failure.message;
    SendFailure kind = classify(failure);

    // The uploads expired (an hour unsent) or were used up: upload the files again.
    if (failure.kind == FailureKind::SERVER && failure.code == "invalid_attachments" && !message.attachments.empty()) {
        for (auto& file : message.attachments) {
            file.attachment_id.reset();
            file.thumbnail_sent = false;
        }

        kind = SendFailure::TRANSIENT;
    }

    switch (kind) {
    case SendFailure::SLOW_DOWN:
        outgoing->next_attempt = wall_now() + (failure.retry_after ? milliseconds { *failure.retry_after } : SLOW_DOWN_WAIT);
        break;

    case SendFailure::TRANSIENT:
        if (++message.attempts < MAX_SEND_ATTEMPTS) {
            milliseconds delay = SEND_BACKOFF.delay(message.attempts - 1);
            outgoing->next_attempt = wall_now() + delay + jitter(delay / 5);

            if (failure.retry_after) {
                outgoing->next_attempt = std::max(outgoing->next_attempt, wall_now() + milliseconds { *failure.retry_after });
            }

            break;
        }

        message.state = PendingState::FAILED;
        break;

    case SendFailure::REFUSED:
        ++message.attempts;
        message.state = PendingState::FAILED;
        break;
    }

    save_outgoing(*outgoing);

    if (message.state == PendingState::FAILED) {
        outbox_->push(MessageSendFailed { message });
    }

    publish_channel_of(message);
    run_unsent();
}

void Coordinator::save_outgoing(const Outgoing& outgoing)
{
    save(storage::SavePending { outgoing.message });
}

void Coordinator::handle_edit(EditMessage&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id) || !is_uuid(command.message_id) || command.content.empty()
        || command.expected_revision < 1) {
        outbox_->push(MessageActionFailed { command.request, invalid("an edit needs a guild session, a message and content") });
        return;
    }

    flows_[command.request.value] = MessageActionFlow { .origin = command.origin, .channel_id = command.channel_id, .message_id = command.message_id, .deleting = false };
    send_guild(command.request, command.origin,
        net::guild_api::edit_message(command.origin, command.channel_id, command.message_id,
            { .content = std::move(command.content), .expected_revision = command.expected_revision }));
}

void Coordinator::handle_delete(DeleteMessage&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id) || !is_uuid(command.message_id)) {
        outbox_->push(MessageActionFailed { command.request, invalid("a delete needs a guild session and a message") });
        return;
    }

    flows_[command.request.value] = MessageActionFlow { .origin = command.origin, .channel_id = command.channel_id, .message_id = command.message_id, .deleting = true };
    send_guild(command.request, command.origin, net::guild_api::delete_message(command.origin, command.channel_id, command.message_id));
}

void Coordinator::handle_react(ReactToMessage&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id) || !is_uuid(command.message_id) || command.emoji.empty()
        || command.emoji.size() > MAX_EMOJI_BYTES) {
        outbox_->push(MessageActionFailed { command.request, invalid("a reaction needs a guild session, a message and one emoji") });
        return;
    }

    ReactionFlow flow {
        .origin = std::move(command.origin),
        .channel_id = std::move(command.channel_id),
        .message_id = std::move(command.message_id),
        .emoji = std::move(command.emoji),
        .add = command.add,
        .shown = false,
    };

    flow.shown = show_reaction(flow, flow.add);

    auto request = net::guild_api::react(flow.origin, flow.channel_id, flow.message_id, flow.emoji, flow.add);
    std::string origin = flow.origin;
    flows_[command.request.value] = std::move(flow);
    send_guild(command.request, origin, std::move(request));
}

bool Coordinator::show_reaction(const ReactionFlow& flow, bool add)
{
    bool changed = false;
    std::optional<Message> saved;

    for (auto& [key, window] : channel_windows(flow.origin, flow.channel_id)) {
        auto shown = find_shown(window.data.messages, flow.message_id);

        if (shown == window.data.messages.end() || (*shown)->deleted) {
            continue;
        }

        Message updated = **shown;

        if (!toggle_reaction(updated, flow.emoji, add)) {
            continue;
        }

        saved = updated;
        *shown = std::make_shared<const Message>(std::move(updated));
        publish_window(key);
        changed = true;
    }

    if (saved) {
        save(storage::CacheMessages { flow.origin, { std::move(*saved) } });
    }

    return changed;
}

void Coordinator::advance(RequestId request, ReactionFlow&, net::HttpResult&& result)
{
    auto done = net::decode_response<net::NoContent>(std::move(result));

    if (!done) {
        fail(request, failure_from(done.error()));
        return;
    }

    flows_.erase(request.value);
    outbox_->push(MessageActionDone { request });
}

void Coordinator::reaction_failed(RequestId request, const ReactionFlow& flow, Failure reason)
{
    if (flow.shown) {
        static_cast<void>(show_reaction(flow, !flow.add));
    }

    outbox_->push(MessageActionFailed { request, std::move(reason) });
}

void Coordinator::advance(RequestId request, MessageActionFlow& flow, net::HttpResult&& result)
{
    if (flow.deleting) {
        auto deleted = net::decode_response<net::NoContent>(std::move(result));

        if (!deleted) {
            fail(request, failure_from(deleted.error()));
            return;
        }

        MessageActionFlow done = std::move(flow);
        flows_.erase(request.value);

        // The tombstone arrives as an event too, but only while the guild is active.
        for (auto& entry : channel_windows(done.origin, done.channel_id)) {
            auto& messages = entry.second.data.messages;

            if (auto found = find_shown(messages, done.message_id); found != messages.end() && !(*found)->deleted) {
                Message tombstone = **found;
                tombstone.deleted = true;
                tombstone.content.reset();
                tombstone.attachments.clear();
                tombstone.mentions.clear();
                tombstone.reactions.clear();
                ++tombstone.revision;
                apply_message(done.origin, std::move(tombstone));
                break;
            }
        }

        outbox_->push(MessageActionDone { request });
        return;
    }

    auto data = net::decode_response<net::guild_api::MessageData>(std::move(result));

    if (!data) {
        fail(request, failure_from(data.error()));
        return;
    }

    auto message = to_message(std::move(*data));

    if (!message) {
        fail(request, std::move(message.error()));
        return;
    }

    std::string origin = std::move(flow.origin);
    flows_.erase(request.value);
    apply_message(origin, std::move(*message));
    outbox_->push(MessageActionDone { request });
}

void Coordinator::handle_draft(SaveDraft&& command)
{
    // Signed out: a draft written just before belonged to the account that is gone.
    if (!id_session_ || command.draft.origin.empty() || command.draft.channel_id.empty()) {
        return;
    }

    save(storage::SaveDraftMessage { std::move(command.draft) });
}

void Coordinator::handle_fetch_attachment(FetchAttachment&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.attachment_id) || !cache_directory_) {
        outbox_->push(AttachmentFailed { command.request, command.attachment_id,
            invalid("fetching attachments needs a guild session, an attachment ID and a cache directory") });
        return;
    }

    std::string name = detail::attachment_name(command.attachment_id, command.hash);
    std::filesystem::path path = attachment_path(command.origin, name);
    std::error_code error;

    // Downloads land under their final name only once complete, and an attachment never changes.
    if (std::filesystem::exists(path, error)) {
        touch_cached_file(path);
        outbox_->push(AttachmentReady { command.request, command.origin, command.attachment_id, std::move(path) });
        return;
    }

    // Already on its way: answer this request too when it arrives.
    if (!downloads_.wait_for_attachment({ command.origin, name }, { command.request, command.attachment_id })) {
        return;
    }

    RequestId request = internal_request();
    flows_[request.value] = DownloadFlow { .origin = command.origin, .attachment_id = command.attachment_id, .hash = command.hash, .thumbnail = command.thumbnail };
    send_guild(request, command.origin,
        command.thumbnail ? net::guild_api::download_thumbnail(command.origin, command.attachment_id, path)
                          : net::guild_api::download_attachment(command.origin, command.attachment_id, path));
}

void Coordinator::advance(RequestId request, DownloadFlow& flow, net::HttpResult&& result)
{
    auto downloaded = net::decode_response<net::NoContent>(std::move(result));

    if (!downloaded) {
        fail(request, failure_from(downloaded.error()));
        return;
    }

    DownloadFlow done = std::move(flow);
    flows_.erase(request.value);
    download_finished(done, std::nullopt);
}

void Coordinator::download_finished(const DownloadFlow& flow, std::optional<Failure> failure)
{
    std::string name = detail::attachment_name(flow.attachment_id, flow.hash);

    // Other attachments with the same content may still be there.
    bool gone = failure && failure->kind == FailureKind::SERVER && failure->code == "attachment_not_found";

    for (auto& [request, attachment_id] : downloads_.finish_attachment({ flow.origin, name })) {
        if (!failure) {
            outbox_->push(AttachmentReady { request, flow.origin, std::move(attachment_id), attachment_path(flow.origin, name) });
        } else if (gone && attachment_id != flow.attachment_id) {
            handle_fetch_attachment({ request, flow.origin, std::move(attachment_id), flow.hash, flow.thumbnail });
        } else {
            outbox_->push(AttachmentFailed { request, std::move(attachment_id), *failure });
        }
    }
}

std::filesystem::path Coordinator::attachment_path(const std::string& origin, const std::string& name) const
{
    return detail::attachment_path(*cache_directory_, origin, name);
}

std::string Coordinator::new_uuid()
{
    // Version 4: random, with the version and variant bits set.
    std::uint64_t high = random_();
    std::uint64_t low = random_();
    high = (high & 0xFFFF'FFFF'FFFF'0FFFULL) | 0x0000'0000'0000'4000ULL;
    low = (low & 0x3FFF'FFFF'FFFF'FFFFULL) | 0x8000'0000'0000'0000ULL;

    return std::format("{:08x}-{:04x}-{:04x}-{:04x}-{:012x}", high >> 32, (high >> 16) & 0xFFFF, high & 0xFFFF, low >> 48,
        low & 0xFFFF'FFFF'FFFFULL);
}

} // namespace binguschat::core::detail
