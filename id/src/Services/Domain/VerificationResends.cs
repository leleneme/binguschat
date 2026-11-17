// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Threading.Channels;

namespace Binguschat.Id.Services.Domain;

public sealed class VerificationResends(
    IServiceScopeFactory scopes,
    ILogger<VerificationResends> logger) : BackgroundService
{
    // Limit queued and running resends together, regardless of account existence.
    // Queued items are small, so the queue is much larger than the worker pool.
    private const int Capacity = 100;
    private const int Workers = 4;

    private readonly SemaphoreSlim slots = new(Capacity);
    private readonly Channel<(string Address, PreparedVerification Prepared)> work =
        Channel.CreateBounded<(string, PreparedVerification)>(Capacity);

    public bool TrySchedule(string address, PreparedVerification prepared)
    {
        if (!slots.Wait(0))
        {
            return false;
        }

        if (work.Writer.TryWrite((address, prepared)))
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
                    var service = scope.ServiceProvider.GetRequiredService<EmailVerificationService>();

                    await service.ProcessResendAsync(item.Address, item.Prepared, cancellationToken);
                }
                catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
                {
                    // Host shutdown cancels in-flight work.
                }
                catch (Exception error)
                {
                    logger.LogWarning("Verification resend failed ({Type})", error.GetType().Name);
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
