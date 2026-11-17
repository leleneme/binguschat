// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;

namespace Binguschat.Guild.Services.Events;

/// <summary>Open event connections: at most one per session, and a bounded total.</summary>
public sealed class EventHub
{
    public const int MaxConnections = 10_000;

    private readonly ConcurrentDictionary<Guid, EventConnection> bySession = new();

    // Held while the dispatcher delivers a batch, so a new connection's starting cursor matches exactly
    // the events it will and will not receive.
    public readonly SemaphoreSlim Delivery = new(1, 1);

    public IReadOnlyCollection<EventConnection> Connections => bySession.Values.ToList();

    public bool HasCapacity => bySession.Count < MaxConnections;

    /// <summary>
    /// Adds a connection; a previous connection of the same session is replaced and closed.
    /// Callers hold <see cref="Delivery"/>, so registrations never race each other.
    /// </summary>
    public void Register(EventConnection connection)
    {
        bySession.TryGetValue(connection.SessionId, out var previous);
        bySession[connection.SessionId] = connection;

        previous?.Close(EventCloseCodes.Replaced, "replaced");
    }

    public EventConnection? Find(Guid sessionId) => bySession.GetValueOrDefault(sessionId);

    public void Remove(EventConnection connection) =>
        bySession.TryRemove(new KeyValuePair<Guid, EventConnection>(connection.SessionId, connection));

    public void CloseSession(Guid sessionId, int code, string reason)
    {
        if (bySession.TryGetValue(sessionId, out var connection))
        {
            connection.Close(code, reason);
        }
    }

    public void CloseMember(Guid memberId, int code, string reason)
    {
        foreach (var connection in bySession.Values.Where(item => item.MemberId == memberId))
        {
            connection.Close(code, reason);
        }
    }

    public void CloseAll(int code, string reason)
    {
        foreach (var connection in bySession.Values)
        {
            connection.Close(code, reason);
        }
    }
}
