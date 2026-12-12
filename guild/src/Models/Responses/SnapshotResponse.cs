// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// Everything a client needs to start, read at one consistent point. `Cursor` is the event sequence that
/// state reflects: connect to the event socket with `after` set to it. Members and history are paged.
/// </summary>
public sealed record SnapshotResponse(
    string Cursor,
    GuildResponse Guild,
    SelfResponse Self,
    IReadOnlyList<ChannelResponse> Channels,
    IReadOnlyList<RoleResponse> Roles,
    IReadOnlyList<EmojiResponse> Emojis);
