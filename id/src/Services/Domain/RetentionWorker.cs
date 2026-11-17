// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;

namespace Binguschat.Id.Services.Domain;

public sealed class RetentionWorker(
    AppConfig config, IServiceScopeFactory scopes, ILogger<RetentionWorker> logger) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.Retention.Enabled)
        {
            return;
        }

        try
        {
            do
            {
                await RunAsync("sessions", (service, token) => service.SessionsAsync(token), stoppingToken);
                await RunAsync("reset tokens", (service, token) => service.ResetTokensAsync(token), stoppingToken);
                await RunAsync("email changes", (service, token) => service.EmailChangesAsync(token), stoppingToken);
                await RunAsync("email verification", (service, token) => service.VerificationsAsync(token), stoppingToken);
                await RunAsync("email send limits", (service, token) => service.EmailSendLimitsAsync(token), stoppingToken);
                await RunAsync("invitations", (service, token) => service.InvitesAsync(token), stoppingToken);
                await RunAsync("username reservations", (service, token) => service.UsernamesAsync(token), stoppingToken);
                await RunAsync("abandoned accounts", (service, token) => service.AbandonedAccountsAsync(token), stoppingToken);

                await Task.Delay(TimeSpan.FromSeconds(config.Retention.IntervalSeconds), stoppingToken);
            }
            while (!stoppingToken.IsCancellationRequested);
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
            // Host shutdown; committed batches persist and the next process resumes from PostgreSQL.
        }
    }

    private async Task RunAsync(
        string resource, Func<RetentionService, CancellationToken, Task> cleanup, CancellationToken cancellationToken)
    {
        try
        {
            await using var scope = scopes.CreateAsyncScope();
            await cleanup(scope.ServiceProvider.GetRequiredService<RetentionService>(), cancellationToken);
        }
        catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
        {
            throw;
        }
        catch (Exception error)
        {
            logger.LogWarning("Retention cleanup of {Resource} failed ({Type}); will retry", resource, error.GetType().Name);
        }
    }
}
