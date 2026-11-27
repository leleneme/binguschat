// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Threading.RateLimiting;
using Binguschat.Id.Configuration;
using Microsoft.AspNetCore.HttpOverrides;
using Microsoft.AspNetCore.RateLimiting;

namespace Binguschat.Id.Http;

/// <summary>Per-address limits for public endpoints that accept requests without a session.</summary>
public static class AnonymousLimits
{
    public const string Policy = "anonymous";

    private static readonly ApiFailure Limited = new(429, "rate_limited", "Too many requests; try again shortly", RetryAfter: 60);

    public static void AddAnonymousLimits(this IServiceCollection services, HttpOptions options)
    {
        services.Configure<ForwardedHeadersOptions>(forwarded =>
        {
            forwarded.ForwardedHeaders = ForwardedHeaders.XForwardedFor;
            forwarded.ForwardLimit = null;
            forwarded.KnownIPNetworks.Clear();
            forwarded.KnownProxies.Clear();

            foreach (var network in options.TrustedProxies)
            {
                forwarded.KnownIPNetworks.Add(System.Net.IPNetwork.Parse(network));
            }
        });

        services.AddRateLimiter(limiter =>
        {
            limiter.AddPolicy(Policy, context => RateLimitPartition.GetFixedWindowLimiter(
                context.Connection.RemoteIpAddress ?? IPAddress.None,
                _ => new FixedWindowRateLimiterOptions { PermitLimit = options.AnonymousRequestsPerMinute, Window = TimeSpan.FromMinutes(1) }));

            limiter.OnRejected = (rejected, _) => new ValueTask(ApiResults.WriteFailureAsync(rejected.HttpContext, Limited));
        });
    }

    public static void UseAnonymousLimits(this WebApplication app, HttpOptions options)
    {
        if (options.TrustedProxies.Count > 0)
        {
            app.UseForwardedHeaders();
        }

        app.UseRateLimiter();
    }
}
