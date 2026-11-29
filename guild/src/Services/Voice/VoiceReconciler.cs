// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// Rebuilds the voice state from LiveKit's rooms at startup, since webhooks may have been missed while the guild
/// was down, and again periodically. LiveKit being unreachable never blocks startup: the pass is retried shortly.
/// </summary>
public sealed class VoiceReconciler(
    IServiceScopeFactory scopes,
    AppConfig config,
    GuildIdentity identity,
    VoiceStates states,
    LiveKitRooms rooms,
    ILogger<VoiceReconciler> logger) : BackgroundService
{
    private static readonly TimeSpan RetryInterval = TimeSpan.FromSeconds(15);
    private static readonly TimeSpan Interval = TimeSpan.FromMinutes(5);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.Voice.Enabled)
        {
            return;
        }

        while (!stoppingToken.IsCancellationRequested)
        {
            bool complete = false;

            try
            {
                complete = await ReconcileAsync(stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Rebuilding the voice state failed ({Type}); retrying", error.GetType().Name);
            }

            await Task.Delay(complete ? Interval : RetryInterval, stoppingToken);
        }
    }

    /// <summary>Lists the participants of every voice channel's room. False if LiveKit could not be reached.</summary>
    public async Task<bool> ReconcileAsync(CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var admission = scope.ServiceProvider.GetRequiredService<VoiceAdmission>();

        var channelIds = await db.Channels.Where(channel => channel.Type == ChannelTypes.Voice && channel.DeletedAt == null)
            .Select(channel => channel.Id).ToListAsync(cancellationToken);

        foreach (var channelId in channelIds)
        {
            long listedAfter = states.Revision;
            var present = await rooms.ListParticipantsAsync(VoiceRooms.Name(identity.GuildId, channelId), cancellationToken);

            if (present.Failure is not null)
            {
                logger.LogWarning("Cannot list voice participants; check that the voice server is reachable. Retrying shortly");
                return false;
            }

            var admitted = new List<VoiceParticipant>();

            foreach (var participant in present.Value!)
            {
                if (await admission.AdmitAsync(channelId, participant, cancellationToken) is { } item)
                {
                    admitted.Add(item);
                }
            }

            states.Replace(channelId, admitted, listedAfter);
        }

        return true;
    }
}
