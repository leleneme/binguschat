// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// Open event connections and held background polls: at most one of each per session, and a bounded
/// total of both together.
/// </summary>
public sealed class EventHub
{
    public const int MaxConnections = 10_000;

    private readonly ConcurrentDictionary<Guid, EventConnection> bySession = new();
    private readonly ConcurrentDictionary<Guid, HeldPoll> polls = new();
    private TaskCompletionSource delivered = new(TaskCreationOptions.RunContinuationsAsynchronously);

    // Held while the dispatcher delivers a batch, so a new connection's starting cursor matches exactly
    // the events it will and will not receive.
    public readonly SemaphoreSlim Delivery = new(1, 1);

    public IReadOnlyCollection<EventConnection> Connections => bySession.Values.ToList();

    public bool HasCapacity => bySession.Count + polls.Count < MaxConnections;

    /// <summary>
    /// Completes when the dispatcher next delivers a batch. Take it before reading events, so a batch
    /// delivered between the read and the wait still wakes the waiter.
    /// </summary>
    public Task NextDelivery => Volatile.Read(ref delivered).Task;

    /// <summary>Called by the dispatcher after each delivered batch; wakes held polls.</summary>
    public void Delivered()
    {
        var previous = Interlocked.Exchange(ref delivered, new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously));
        previous.TrySetResult();
    }

    /// <summary>
    /// Registers a held poll. A previous held poll of the same session is released: its token is
    /// cancelled and it answers with what it has. Pass the returned poll to <see cref="Release"/>.
    /// </summary>
    public HeldPoll Hold(Guid sessionId, Guid memberId)
    {
        var poll = new HeldPoll(sessionId, memberId);
        HeldPoll? previous = null;

        polls.AddOrUpdate(sessionId, poll, (_, existing) =>
        {
            previous = existing;
            return poll;
        });

        previous?.Wake();
        return poll;
    }

    public void Release(HeldPoll poll) =>
        polls.TryRemove(new KeyValuePair<Guid, HeldPoll>(poll.SessionId, poll));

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

        if (polls.TryGetValue(sessionId, out var poll))
        {
            poll.Wake();
        }
    }

    public void CloseMember(Guid memberId, int code, string reason)
    {
        foreach (var connection in bySession.Values.Where(item => item.MemberId == memberId))
        {
            connection.Close(code, reason);
        }

        foreach (var poll in polls.Values.Where(item => item.MemberId == memberId))
        {
            poll.Wake();
        }
    }

    public void CloseAll(int code, string reason)
    {
        foreach (var connection in bySession.Values)
        {
            connection.Close(code, reason);
        }

        foreach (var poll in polls.Values)
        {
            poll.Wake();
        }
    }
}

/// <summary>A background poll waiting for events. <see cref="Woken"/> is cancelled to make it answer early.</summary>
public sealed class HeldPoll(Guid sessionId, Guid memberId)
{
    // Never disposed: it has no timer, and a concurrent Wake must not find it disposed.
    private readonly CancellationTokenSource woken = new();

    public Guid SessionId { get; } = sessionId;
    public Guid MemberId { get; } = memberId;
    public CancellationToken Woken => woken.Token;

    public void Wake() => woken.Cancel();
}
