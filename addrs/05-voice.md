# Voice and Video

**Project:** Binguschat
**Status:** Proposal, version 0.1 — not implemented
**Stack:** LiveKit (self-hosted SFU) · guild service · LiveKit client SDK in the desktop client
**Scope:** Voice channels with audio, webcams and screen sharing, authorized and moderated by the guild.

This builds on the [Guild Service](03-guild-service.md), which stays the
authority for membership, permissions and moderation. LiveKit only carries media.
The desktop client's side is in [Voice Client](06-voice-client.md).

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
member whose last guild session ends (logout, revocation or expiry), within 30
seconds in the case of expiry (§5).

## 4. Voice state

The guild keeps who is in which voice channel, in memory, from LiveKit's
webhooks (§6). At startup it rebuilds the state by listing each voice room's
participants, since webhooks may have been missed while it was down, and
repeats that every five minutes. LiveKit being unreachable never blocks
startup: the guild logs it and retries every 15 seconds.

A member's voice state:

| Field | Meaning |
| --- | --- |
| `member_id`, `channel_id` | Who, and where (`null` once they leave) |
| `self_mute`, `self_deaf` | Set by the member |
| `server_mute` | Set by a moderator |
| `camera`, `screen` | Whether those tracks are published |

`GET /api/v1/voice` lists the states of the voice channels the caller can view
(`view_channel`), or none while voice is disabled. Changes go over the guild
socket as ephemeral `voice` frames with the same fields, only to connected
members who can view that voice channel:

```json
{ "v": 1, "op": "voice", "member_id": "…", "channel_id": "…",
  "self_mute": false, "self_deaf": false, "server_mute": false, "camera": false, "screen": false }
```

`channel_id` is `null`, and the flags false, once the member leaves voice. A
member who moves to another channel is sent as leaving the first and then
joining the second, each to the viewers of that channel. Frames have no cursor,
are not in the durable event log and are not replayed; after a reconnect, or
after permissions change, the client fetches the list again.

`PUT /api/v1/voice/self` with `{ "self_mute": bool, "self_deaf": bool }` (both
required) sets them for the caller's current voice state and answers with it, or
`409 not_in_voice` when the caller is not in a voice channel. They are
informational: the client mutes and deafens itself, and others see the icons.
They are cleared when the member leaves the channel.

Who is speaking comes from LiveKit, and only participants of the call see it.

## 5. Moderation and enforcement

With `moderate_voice` (checked in a channel the moderator can view) and a higher
rank than the target, who cannot be the owner and must be in that channel:

- `PUT /api/v1/channels/{id}/voice/members/{member_id}` with `{ "server_mute": bool }`
  answers with the target's voice state. Muting removes `microphone` from the
  target's publish grant and mutes the published track; unmuting restores the
  grant if the member may still `speak`, and the client publishes again.
- `DELETE /api/v1/channels/{id}/voice/members/{member_id}` disconnects them and
  answers `204`. They may join again unless something else stops them.

Both answer `404 channel_not_found` (not a voice channel the moderator can
view), `403 missing_permission`, `404 participant_not_found` (the target is not
in that channel's room), `403 insufficient_rank`, `501 voice_unavailable` while
voice is disabled, and `503 voice_unavailable` when LiveKit cannot be reached.
In the last case the change and its audit entry are already recorded; a mute is
applied again by the next check of voice rights, a disconnect is repeated by the
moderator.

A server mute lasts while the member stays in that channel, and is kept only
in memory: leaving the channel, or the guild restarting, clears it. A member who
reconnects from another device while muted gets a token without `microphone`.

The guild re-checks connected participants after anything that could change
their rights, once the change is committed: a role's permissions changing or the
role being deleted, a member's roles changing, a channel's overrides changing,
a channel being deleted, a member being kicked, banned or leaving, ownership
changing, and a member's last guild session ending by logout or revocation. It
also re-checks everyone in voice every 30 seconds, which is how an expired
session ends a call and how a LiveKit call that failed is repeated. A
participant who may no longer view and `connect` to the channel, or is no longer
an active member with a valid session, is disconnected; otherwise their grants
are updated with the same rules as a join token (a server-muted member keeps
`microphone` removed), and LiveKit unpublishes tracks the new grants no longer
allow. Deleting a voice channel closes its room and drops its states.

The work happens in the background after the database transaction commits, so
LiveKit being slow or down never fails the change that triggered it; the guild
logs it and the next check repeats the calls.

Moderation is recorded in the audit log with the moderator as actor and the
member and channel as targets: `voice.mute`, `voice.unmute` (only when the mute
changed) and `voice.disconnect`.

## 6. Webhooks

LiveKit posts events to `POST /api/v1/voice/webhook`, which has no member
session and answers `404` while voice is disabled. The `Authorization` header is
a token signed with the API secret (HS256), issued by the API key, whose
`sha256` claim is the base64 SHA-256 of the raw body. The guild answers
`401 invalid_signature` to anything else. LiveKit's configuration lists the
URL, and the key and secret it signs with are the guild's.

The body is LiveKit's protobuf JSON: field names may be camelCase or snake_case,
and a track's `source` is either its name (`CAMERA`, `MICROPHONE`,
`SCREEN_SHARE`, `SCREEN_SHARE_AUDIO`) or its number (1 to 4). The `event` is
handled as follows, and any other is ignored with `204`:

| Event | Effect |
| --- | --- |
| `participant_joined` | The member is added to the channel's state. |
| `participant_left`, `participant_connection_aborted` | The member is removed, unless the participant that left is not the one on record, as when another device already replaced it. |
| `track_published`, `track_unpublished` | `camera` or `screen` is set for a member in that channel; microphone and screen audio do not show. |
| `room_finished` | Everyone in the channel is removed. |

Rooms that are not `{guild_id}:{voice channel id}` are ignored, and each event
is idempotent. A participant who joins without being a current member with
`connect` in the channel is disconnected at once. A member who joins while the
state has them in another voice channel is disconnected from that one, so a
member is in one channel from one device. Track events for a member the state
does not have are ignored, since webhooks can arrive out of order; the next
rebuild corrects the state.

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
  the voice activity sensitivity. Echo cancellation and noise suppression are
  always on.
- Joining opens a call view with a tile per participant (avatar, or their
  camera), a tile beside it for their screen share, and the speaking participant
  outlined. Clicking a tile pins it large above the others. Video is only
  subscribed while visible; others' screens, and their sound, only once the user
  chooses to watch them.
- Sharing the screen picks a screen or window through the system's picker (the
  portal on Wayland), with optional audio.
- Moderators get Mute and Disconnect on participants, following §5.

## 9. Not included

End-to-end encryption of media, recording, moving members between channels,
server deafen, push-to-talk, per-channel user limits and bitrates, text chat in
voice channels, private calls, stage or broadcast channels, priority speaker, and
custom channel categories.
