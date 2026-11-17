// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Threading.Channels;

namespace Binguschat.Id.Services.Domain;

public sealed class PasswordResetRequests(
    IServiceScopeFactory scopes,
    ILogger<PasswordResetRequests> logger) : BackgroundService
{
    // Limit queued and running requests together, regardless of account existence.
    // Queued items are small, so the queue is much larger than the worker pool.
    private const int Capacity = 100;
    private const int Workers = 4;

    private readonly SemaphoreSlim slots = new(Capacity);
    private readonly Channel<string> work =
        Channel.CreateBounded<string>(Capacity);

    public bool TrySchedule(string login)
    {
        if (!slots.Wait(0))
        {
            return false;
        }

        if (work.Writer.TryWrite(login))
        {
            return true;
        }

        slots.Release();
        return false;
    }

    protected override Task ExecuteAsync(CancellationToken stoppingToken)
    {
        var workers = Enumerable.Range(0, Workers)
            .Select(_ => ConsumeAsync(stoppingToken));

        return Task.WhenAll(workers);
    }

    private async Task ConsumeAsync(CancellationToken cancellationToken)
    {
        try
        {
            await foreach (var item in work.Reader.ReadAllAsync(cancellationToken))
            {
                try
                {
                    await using var scope = scopes.CreateAsyncScope();
                    var service = scope.ServiceProvider.GetRequiredService<PasswordService>();

                    await service.ProcessResetRequestAsync(item, cancellationToken);
                }
                catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
                {
                    // Host shutdown cancels in-flight work.
                }
                catch (Exception error)
                {
                    logger.LogWarning("Password reset request failed ({Type})", error.GetType().Name);
                }
                finally
                {
                    slots.Release();
                }
            }
        }
        catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
        {
            // Host shutdown also cancels workers waiting for another request.
        }
    }

    public override async Task StopAsync(CancellationToken cancellationToken)
    {
        work.Writer.TryComplete();
        await base.StopAsync(cancellationToken);
    }

    public override void Dispose()
    {
        base.Dispose();
        slots.Dispose();
    }
}
