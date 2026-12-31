// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/time.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Messages as the client shows them (client spec §8): what the guild stored, what this
// client still has to send, and drafts. Published to the UI as immutable values.
namespace binguschat::core {

// A file attached to a message. `url` needs the guild session; nothing is public.
struct Attachment {
    std::string id;
    std::string filename;
    std::int64_t size = 0;
    std::string url;
    std::optional<int> width;
    std::optional<int> height;
    std::string content_type;

    // SHA-256 of the content in lowercase hex, when the guild knows it: equal ones are the same file.
    std::optional<std::string> hash = { };

    // The same of a video's thumbnail, when it has one.
    std::optional<std::string> thumbnail_hash = { };
};

// The message a reply answers, as the guild previews it. `excerpt` is the start of its content
// (absent for a deleted message, or one with only attachments).
struct ReplyPreview {
    std::string id;

    // Where it is in the channel's history, for LoadMessagesAround.
    std::string cursor;

    std::string author_member_id;
    std::optional<std::string> excerpt;
    bool deleted = false;
};

// Members who reacted to a message with one emoji; `me` when this member is one of them.
struct Reaction {
    std::string emoji;
    int count = 0;
    bool me = false;
};

// The preview of a link in a message: what its page says about itself, as plain text.
struct Embed {
    // The link as the message has it.
    std::string url;
    std::string site_name;
    std::optional<std::string> title;
    std::optional<std::string> description;

    // An https URL on the page's own servers, empty without one, and its size when the page says it.
    std::string image_url;
    std::optional<int> image_width;
    std::optional<int> image_height;

    // Of a video file, likewise.
    std::string video_url;

    std::optional<WallTime> published_at;
};

// What a message is (guild spec, system entries). Members write MESSAGE_KIND_DEFAULT messages; any
// other kind is an entry the guild wrote, with no content: its author is the member it is about and
// `reply_to` the message it refers to. Kinds this client does not know are not shown.
inline constexpr std::string_view MESSAGE_KIND_DEFAULT = "default";

// The author pinned the message in `reply_to`.
inline constexpr std::string_view MESSAGE_KIND_PIN = "pin";

// A message as the guild stores it. A deleted message is a tombstone: no content, attachments or
// mentions, and `deleted` set.
struct Message {
    std::string id;
    std::string channel_id;
    std::string author_member_id;
    std::string client_message_id;
    std::optional<std::string> content;

    // Raised by every edit and by deletion; a newer revision always replaces an older one.
    int revision = 1;

    // The creation event's cursor: history is ordered by it.
    std::string cursor;

    WallTime created_at;
    std::optional<WallTime> edited_at;
    bool deleted = false;
    std::vector<Attachment> attachments;

    // Member IDs mentioned as <@member-id>.
    std::vector<std::string> mentions;

    std::optional<ReplyPreview> reply_to = { };

    // In the order each emoji was first added; reactions change neither the revision nor the order.
    std::vector<Reaction> reactions = { };

    bool pinned = false;

    std::string kind = std::string { MESSAGE_KIND_DEFAULT };

    // The guild adds them some time after the message, without a new revision.
    std::vector<Embed> embeds = { };
};

// A system entry rather than a member's message: it cannot be edited, replied to, reacted to or
// pinned, and is not a message to notify about or count as unread, unless it mentions the user.
[[nodiscard]] inline bool is_system(const Message& message)
{
    return message.kind != MESSAGE_KIND_DEFAULT;
}

// A pinned message. `cursor` orders a channel's pins, newest first (ListPins pages by it).
struct Pin {
    std::string cursor;
    std::string pinned_by_member_id;
    WallTime pinned_at;
    Message message;
};

enum class PendingState {
    // Being sent, or waiting for the next automatic attempt.
    SENDING,
    // Automatic attempts ended; the user may retry it (RetryMessage) or discard it (DiscardMessage).
    FAILED,
};

// A file to send with a message. It is read when uploaded, so it must stay where it is until the
// message is sent; `attachment_id` is set once the guild has it (uploads expire after an hour
// unsent, and are made again if needed).
struct PendingAttachment {
    std::filesystem::path path;
    std::string filename;
    std::optional<std::string> attachment_id;

    // A video's thumbnail, a JPEG. The message goes without it when it is not there or is refused.
    std::filesystem::path thumbnail = { };
    bool thumbnail_sent = false;
};

// A message this client has not delivered yet. It survives restarts until the guild has it or the
// user discards it.
struct PendingMessage {
    std::string client_message_id;
    std::string origin;
    std::string channel_id;
    std::string content;
    std::vector<PendingAttachment> attachments;

    std::optional<std::string> reply_to_id = { };

    WallTime created_at;
    PendingState state = PendingState::SENDING;

    // Attempts that failed since the message was queued or last retried by the user.
    int attempts = 0;

    // Why the last attempt failed: the server's error code (for example "missing_permission") or a
    // short fixed word ("network", "timeout"); empty when no attempt failed yet.
    std::string failure_code;
    std::string failure_message;
};

struct Draft {
    std::string origin;
    std::string channel_id;
    std::string content;
};

// One open view of a channel: a window of its history, newest last, and this client's unsent messages there.
struct ChannelMessages {
    std::string origin;
    std::string channel_id;
    std::uint64_t view = 0;

    // Oldest first. Reaches the latest message, kept current by the guild's socket, unless
    // `has_newer` says otherwise. Messages are shared between snapshots; none changes.
    std::vector<std::shared_ptr<const Message>> messages;

    // There is history before the first message (LoadOlderMessages fetches it).
    bool has_older = false;

    // There is history after the last message (LoadNewerMessages fetches it, OpenChannel jumps to
    // the latest): it was dropped to page in older history. New messages are not added meanwhile.
    bool has_newer = false;

    // The messages come from this device's cache: the guild has not answered yet (or could not be
    // reached), so newer messages and recent edits may be missing.
    bool cached = false;

    // In the order they were written.
    std::vector<PendingMessage> pending;
};

} // namespace binguschat::core
