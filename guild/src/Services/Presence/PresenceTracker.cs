// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using Binguschat.Guild.Services.Events;

namespace Binguschat.Guild.Services.Presence;

/// <summary>The statuses a session can report, and what members see.</summary>
public static class PresenceStatuses
{
    public const string Online = "online";
    public const string Idle = "idle";
    public const string DoNotDisturb = "dnd";
    public const string Invisible = "invisible";
    public const string Offline = "offline";

    /// <summary>What a session may report. <c>offline</c> ends its lease.</summary>
    public static readonly IReadOnlySet<string> Reported = new HashSet<string> { Online, Idle, DoNotDisturb, Invisible, Offline };

    // The most present of a member's sessions is shown.
    public static int Rank(string status) => status switch
    {
        Online => 3,
        DoNotDisturb => 2,
        Idle => 1,
        _ => 0
    };
}

public sealed record MemberPresence(Guid MemberId, string Status);

/// <summary>
/// Who is online, in memory only. Each session reports a status that holds for <see cref="Lease"/>; the member is
/// shown with the most present status among their live sessions, and offline once none is left. Changes are sent
/// to every event socket at most once per <see cref="FlushInterval"/> per member, never logged or replayed.
/// </summary>
public sealed class PresenceTracker(EventHub hub, ILogger<PresenceTracker> logger) : BackgroundService
{
    public static readonly TimeSpan Lease = TimeSpan.FromMinutes(5);
    public static readonly TimeSpan FlushInterval = TimeSpan.FromSeconds(1);

    private sealed record SessionLease(Guid MemberId, string Status, DateTimeOffset ExpiresAt);

    private readonly TimeProvider time = TimeProvider.System;
    private readonly Lock gate = new();
    private readonly Dictionary<Guid, SessionLease> bySession = [];
    private readonly Dictionary<Guid, string> shown = [];
    private readonly HashSet<Guid> dirty = [];

    /// <summary>Records what the session reports; <c>offline</c> ends its lease at once.</summary>
    public void Report(Guid sessionId, Guid memberId, string status)
    {
        lock (gate)
        {
            if (status == PresenceStatuses.Offline)
            {
                bySession.Remove(sessionId);
            }
            else
            {
                bySession[sessionId] = new SessionLease(memberId, status, time.GetUtcNow() + Lease);
            }

            dirty.Add(memberId);
        }
    }

    /// <summary>The session was revoked.</summary>
    public void EndSession(Guid sessionId)
    {
        lock (gate)
        {
            if (bySession.Remove(sessionId, out var lease))
            {
                dirty.Add(lease.MemberId);
            }
        }
    }

    /// <summary>The member left or was removed.</summary>
    public void EndMember(Guid memberId)
    {
        lock (gate)
        {
            foreach (var sessionId in bySession.Where(entry => entry.Value.MemberId == memberId).Select(entry => entry.Key).ToList())
            {
                bySession.Remove(sessionId);
            }

            dirty.Add(memberId);
        }
    }

    /// <summary>Every member shown as anything but offline, as last sent to sockets.</summary>
    public IReadOnlyList<MemberPresence> List()
    {
        lock (gate)
        {
            return shown.Select(entry => new MemberPresence(entry.Key, entry.Value)).ToList();
        }
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        using var timer = new PeriodicTimer(FlushInterval, time);

        try
        {
            while (await timer.WaitForNextTickAsync(stoppingToken))
            {
                try
                {
                    Send(Flush());
                }
                catch (Exception error)
                {
                    logger.LogWarning("Sending presence changes failed ({Type}); clients correct it when they next load presence", error.GetType().Name);
                }
            }
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
        }
    }

    // Expires leases and works out what changed for whom since the last flush.
    private List<MemberPresence> Flush()
    {
        lock (gate)
        {
            var now = time.GetUtcNow();

            foreach (var (sessionId, lease) in bySession.Where(entry => entry.Value.ExpiresAt <= now).ToList())
            {
                bySession.Remove(sessionId);
                dirty.Add(lease.MemberId);
            }

            if (dirty.Count == 0)
            {
                return [];
            }

            var best = new Dictionary<Guid, string>();

            foreach (var lease in bySession.Values.Where(lease => dirty.Contains(lease.MemberId)))
            {
                if (PresenceStatuses.Rank(lease.Status) > PresenceStatuses.Rank(best.GetValueOrDefault(lease.MemberId, PresenceStatuses.Offline)))
                {
                    best[lease.MemberId] = lease.Status;
                }
            }

            var changes = new List<MemberPresence>();

            foreach (var memberId in dirty)
            {
                var next = best.GetValueOrDefault(memberId, PresenceStatuses.Offline);
                var previous = shown.GetValueOrDefault(memberId, PresenceStatuses.Offline);

                if (next == previous)
                {
                    continue;
                }

                if (next == PresenceStatuses.Offline)
                {
                    shown.Remove(memberId);
                }
                else
                {
                    shown[memberId] = next;
                }

                changes.Add(new MemberPresence(memberId, next));
            }

            dirty.Clear();
            return changes;
        }
    }

    private void Send(List<MemberPresence> changes)
    {
        if (changes.Count == 0)
        {
            return;
        }

        var connections = hub.Connections;

        foreach (var change in changes)
        {
            var frame = JsonSerializer.SerializeToUtf8Bytes(EventFrames.Presence.Of(change), EventDispatcher.Json);

            foreach (var connection in connections)
            {
                connection.TryEnqueue(frame);
            }
        }
    }
}
