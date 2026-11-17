// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using Binguschat.Id.Services.Core;

namespace Binguschat.Id.Tests;

public sealed record TestEmail(string Kind, string Address, string? Secret, DateTimeOffset? ExpiresAt);

public sealed class MemoryEmailService : IEmailService
{
    public ConcurrentQueue<TestEmail> Messages { get; } = new();
    public bool AcceptDelivery { get; set; } = true;

    private Task<bool> Deliver(string kind, string address, string? secret, DateTimeOffset? expiresAt, CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();

        if (AcceptDelivery)
        {
            Messages.Enqueue(new TestEmail(kind, address, secret, expiresAt));
        }

        return Task.FromResult(AcceptDelivery);
    }

    public Task<bool> SendVerificationAsync(string address, string code, DateTimeOffset expiresAt, CancellationToken cancellationToken = default) =>
        Deliver("verification", address, code, expiresAt, cancellationToken);

    public Task<bool> SendPasswordResetAsync(string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken) =>
        Deliver("reset", address, token, expiresAt, cancellationToken);

    public Task<bool> SendEmailChangeAsync(string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken) =>
        Deliver("email-change", address, token, expiresAt, cancellationToken);

    public Task<bool> SendEmailChangeNoticeAsync(string address, CancellationToken cancellationToken) =>
        Deliver("email-notice", address, null, null, cancellationToken);

    public async Task<TestEmail> WaitAsync(string kind, string address, string? excludingSecret = null)
    {
        using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(10));

        while (!deadline.IsCancellationRequested)
        {
            var message = Messages.LastOrDefault(item => item.Kind == kind && item.Address == address && (excludingSecret == null || item.Secret != excludingSecret));
            if (message is not null)
                return message;

            await Task.Delay(10, deadline.Token);
        }

        throw new TimeoutException("Expected email was not delivered");
    }
}
