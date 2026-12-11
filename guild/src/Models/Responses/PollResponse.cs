// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Events;

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// A background poll's answer (guild spec §10). `Cursor` is the last event it covers: poll next after it.
/// `More` means it stopped early and the client should poll again at once. `Relevant` holds the events
/// that concern the caller, as socket frames; `Activity` counts every event the caller may see.
/// </summary>
public sealed record PollResponse(
    int V,
    string Cursor,
    bool More,
    int RetentionSeconds,
    IReadOnlyList<EventFrames.Event> Relevant,
    PollActivity Activity);

/// <summary>Visible events in the covered range, and new messages per visible channel.</summary>
public sealed record PollActivity(int Events, IReadOnlyList<PollChannelActivity> Channels);

public sealed record PollChannelActivity(Guid ChannelId, int Messages);
