// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Services.Domain;

public sealed class DataExportWorker(IServiceScopeFactory scopes, ILogger<DataExportWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await using var scope = scopes.CreateAsyncScope();
                var service = scope.ServiceProvider.GetRequiredService<DataExportService>();

                await service.CleanupAsync(stoppingToken);

                var job = await service.ClaimAsync(stoppingToken);
                if (job is not null)
                {
                    try
                    {
                        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(stoppingToken);
                        deadline.CancelAfter(TimeSpan.FromMinutes(1));
                        await service.GenerateAsync(job, deadline.Token);
                    }
                    catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
                    {
                        // Leave the lease to expire; another process can resume the job.
                        break;
                    }
                    catch (Exception error)
                    {
                        logger.LogWarning("Data export generation failed ({Type})", error.GetType().Name);
                        await service.RetryAsync(job, stoppingToken);
                    }
                }

                await Task.Delay(TimeSpan.FromSeconds(5), stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                break;
            }
            catch (Exception error)
            {
                logger.LogWarning("Data export worker failed ({Type}); PostgreSQL retains pending work", error.GetType().Name);

                try
                {
                    await Task.Delay(TimeSpan.FromSeconds(5), stoppingToken);
                }
                catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
                {
                    break;
                }
            }
        }
    }
}
