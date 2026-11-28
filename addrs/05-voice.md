# Voice and Video

**Project:** Binguschat
**Status:** Proposal, version 0.1 — not implemented
**Stack:** LiveKit (self-hosted SFU) · guild service · LiveKit client SDK in the desktop client
**Scope:** Voice channels with audio, webcams and screen sharing, authorized and moderated by the guild.

This builds on the [Guild Service](03-guild-service.md), which stays the
authority for membership, permissions and moderation. LiveKit only carries media.

## 1. Model

A channel has a `type`, `text` or `voice`, chosen at creation and never changed.
Existing channels are `text`. Voice channels have no messages: sending, editing
and history answer `422 not_a_text_channel`.

Each guild has its own LiveKit server, never shared: a LiveKit API key can sign
tokens for any room on its server. Each voice channel is one room, named
`{guild_id}:{channel_id}`. A participant's identity is their member ID. A member
is in at most one voice channel of a guild at a time, from one device: a newer
connection replaces the older one, which the client shows as "Joined from
another device".

Limits are fixed: at most 20 participants per voice channel, audio at up to
64 kbps (Opus), and camera and screen video at up to 1080p.

A participant publishes up to four tracks: microphone, camera, screen and screen
audio. Others subscribe to what they want to hear or watch.

## 2. Permissions

Four channel permissions, with the same role defaults and per-channel overrides
as the existing ones (guild spec §4), all requiring `view_channel`:

| Permission | Allows |
| --- | --- |
| `connect` | Joining the voice channel and hearing and watching others |
| `speak` | Publishing the microphone |
| `video` | Publishing the camera |
| `stream` | Publishing the screen and screen audio |

One guild permission, `moderate_voice`, allows muting others and disconnecting
them, only for members the actor outranks. The owner has all of them.

New roles and the everyone role default to `connect` and `speak`, without
`video` and `stream`.

## 3. Joining

`POST /api/v1/channels/{id}/voice` (member session) answers:

```json
{ "url": "wss://…", "token": "…", "expires_at": "…" }
```

The guild checks that voice is enabled (`501 voice_unavailable` otherwise), that
the channel is a voice channel the member can view (`404 channel_not_found`
otherwise) and may `connect` to (`403 missing_permission`), and that it has fewer
than 20 participants (`409 voice_channel_full`). A member already in the room may
always get a token, so joining from another device works in a full channel. The
guild lists the room's participants with LiveKit; a room that does not exist yet
is empty, and LiveKit being unreachable or rejecting the guild answers
`503 voice_unavailable`. The token is a LiveKit
access token signed with the guild's API secret, valid for 10 minutes. LiveKit
renews it for connected participants, so it only bounds how long a token can
wait before use. It grants:

- `roomJoin` for the channel's room, identity = member ID, name = display name;
- `canSubscribe`;
- `canPublish` with `canPublishSources` limited to what the member's permissions
  allow: `microphone` (`speak`, and not server-muted), `camera` (`video`),
  `screen_share` and `screen_share_audio` (`stream`);
- no data publishing and no metadata updates.

The client connects to LiveKit with it. Joining another voice channel of the
same guild disconnects the member from the previous one.

Leaving is the client disconnecting from LiveKit. The guild also disconnects a
member whose last guild session ends (logout, revocation or expiry).

## 4. Voice state

The guild keeps who is in which voice channel, in memory, from LiveKit's
webhooks: participant joined or left, track published or unpublished. At startup
it rebuilds the state by listing each voice room's participants, since webhooks
may have been missed while it was down.

A member's voice state:

| Field | Meaning |
| --- | --- |
| `member_id`, `channel_id` | Who, and where (`null` once they leave) |
| `self_mute`, `self_deaf` | Set by the member |
| `server_mute` | Set by a moderator |
| `camera`, `screen` | Whether those tracks are published |

`GET /api/v1/voice` lists the states of the voice channels the caller can view.
Changes go over the guild socket as ephemeral `voice` frames with the same
fields. They are not in the durable event log and are not replayed; after a
reconnect the client fetches the list again.

`PUT /api/v1/voice/self` sets `self_mute` and `self_deaf` for the caller's
current voice state. They are informational: the client mutes and deafens
itself, and others see the icons.

Who is speaking comes from LiveKit, and only participants of the call see it.

## 5. Moderation and enforcement

With `moderate_voice` and a higher rank than the target:

- `PUT /api/v1/channels/{id}/voice/members/{member_id}` with `{ "server_mute": bool }`.
  Muting removes `microphone` from the target's publish grant and mutes the
  published track; unmuting restores the grant if the member may still `speak`.
- `DELETE /api/v1/channels/{id}/voice/members/{member_id}` disconnects them.
  They may join again unless something else stops them.

The guild re-checks every connected participant when something could change
their rights: role or override changes, kicks, bans, leaving, session ends, and
channel deletion. A participant who may no longer `connect` is disconnected;
otherwise their grants are updated to the new permissions, and LiveKit
unpublishes tracks the new grants no longer allow. Deleting a voice channel
closes its room.

Server mutes, disconnects and permission changes are recorded in the audit log.

## 6. Webhooks

LiveKit posts events to `POST /api/v1/voice/webhook`. The guild accepts a request
only with a valid LiveKit signature (a token signed with the API secret carrying
the body's SHA-256), ignores rooms that are not its voice channels, and handles
each event idempotently. A participant whose identity is not a current member
with `connect` is disconnected at once.

## 7. Configuration

A guild with voice disabled, the default, has no voice channels to offer: creating
one and joining one answer `501 voice_unavailable`. Enabling it needs all four
settings below, and the secret in `api_secret_file` must be at least 32
characters. The guild signs tokens with `api_key` and the secret, and calls
LiveKit's room API at `api_url` with short-lived server tokens.

```toml
[voice]
enabled = true
url = "wss://livekit.example.com"   # what clients connect to
api_url = "https://livekit.example.com"  # what the guild calls
api_key = "…"
api_secret_file = "…"
```

## 8. Client

- The channel list has two sections, "Text Channels" and "Voice Channels", each
  in channel order. Voice channels show the members in them with their mute,
  deafen, camera and screen icons; who is speaking shows only to participants.
- Clicking a voice channel joins it, leaving any other voice channel first. A bar
  shows the channel with mute, deafen, camera, screen and disconnect buttons.
- Mute stops sending the microphone; deafen also stops playing others and mutes.
  Both are reported with `PUT /api/v1/voice/self`.
- Settings choose the microphone, speakers and camera, with a level meter and
  the voice activity sensitivity. Echo cancellation and noise suppression are on
  by default.
- Joining opens a call view with a tile per participant (avatar, or their
  camera), a larger tile for screen shares, and the speaking participant
  outlined. Video is only subscribed while visible.
- Sharing the screen picks a screen or window through the system's picker (the
  portal on Wayland), with optional audio.
- Moderators get Mute and Disconnect on participants, following §5.

## 9. Not included

End-to-end encryption of media, recording, moving members between channels,
server deafen, push-to-talk, per-channel user limits and bitrates, text chat in
voice channels, private calls, stage or broadcast channels, priority speaker, and
custom channel categories.
