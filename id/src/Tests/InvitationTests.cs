// Copyright (c) 2026 leleneme
// SPDX-License-Identifier: MPL-2.0

using System.Net;
using System.Net.Http.Json;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class InvitationTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Registration_policy_gates_signup_and_only_an_admitted_invite_spends_a_use()
    {
        var account = await App.AccountAsync();
        var id = Guid.NewGuid();
        string code = Secrets.Generate();

        await App.WithDbAsync(async db =>
        {
            db.Invites.Add(new Invite { Id = id, SecretHash = Secrets.Hash(code), RemainingUses = 1, ExpiresAt = DateTimeOffset.UtcNow.AddDays(1) });
            await db.SaveChangesAsync();
        });

        try
        {
            using var client = App.Client();
            App.Config.Registration.Mode = "closed";

            using var closed = await client.PostAsJsonAsync("/api/v1/auth/register", new
            {
                username = "closed_" + Guid.NewGuid().ToString("N")[..10],
                email = "closed_" + account.Email,
                password = account.Password,
                invite = code
            });
            await TestApplication.ExpectAsync(closed, HttpStatusCode.Forbidden);

            App.Config.Registration.Mode = "invite_only";

            using var conflict = await client.PostAsJsonAsync("/api/v1/auth/register", new
            {
                username = account.Username,
                email = "conflict_" + account.Email,
                password = account.Password,
                invite = code
            });
            await TestApplication.ExpectAsync(conflict, HttpStatusCode.Conflict);

            await App.WithDbAsync(async db => Assert.Equal(1, (await db.Invites.SingleAsync(item => item.Id == id)).RemainingUses));

            using var accepted = await client.PostAsJsonAsync("/api/v1/auth/register", new
            {
                username = "invited_" + Guid.NewGuid().ToString("N")[..10],
                email = "invited_" + account.Email,
                password = account.Password,
                invite = code
            });
            await TestApplication.ExpectAsync(accepted, HttpStatusCode.Created);

            using var used = await client.PostAsJsonAsync("/api/v1/auth/register", new
            {
                username = "another_" + Guid.NewGuid().ToString("N")[..10],
                email = "another_" + account.Email,
                password = account.Password,
                invite = code
            });
            await TestApplication.ExpectAsync(used, HttpStatusCode.Forbidden);
        }
        finally { App.Config.Registration.Mode = "open"; }
    }
}
