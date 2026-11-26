// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Services.Attachments;

/// <summary>Runs one upload per member at a time, so upload limits hold under concurrent requests.</summary>
public sealed class UploadGates
{
    private readonly Dictionary<Guid, Gate> gates = [];

    public async Task<IDisposable> EnterAsync(Guid memberId, CancellationToken cancellationToken)
    {
        Gate gate;

        lock (gates)
        {
            if (!gates.TryGetValue(memberId, out gate!))
            {
                gate = new Gate();
                gates[memberId] = gate;
            }

            gate.Users++;
        }

        try
        {
            await gate.Semaphore.WaitAsync(cancellationToken);
        }
        catch
        {
            Release(memberId, gate, entered: false);
            throw;
        }

        return new Lease(this, memberId, gate);
    }

    private void Release(Guid memberId, Gate gate, bool entered)
    {
        if (entered)
        {
            gate.Semaphore.Release();
        }

        lock (gates)
        {
            if (--gate.Users == 0)
            {
                gates.Remove(memberId);
                gate.Semaphore.Dispose();
            }
        }
    }

    private sealed class Gate
    {
        public SemaphoreSlim Semaphore { get; } = new(1, 1);

        public int Users { get; set; }
    }

    private sealed class Lease(UploadGates owner, Guid memberId, Gate gate) : IDisposable
    {
        private int disposed;

        public void Dispose()
        {
            if (Interlocked.Exchange(ref disposed, 1) == 0)
            {
                owner.Release(memberId, gate, entered: true);
            }
        }
    }
}
