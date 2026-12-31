// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;

namespace Binguschat.Guild.Http;

public static class ProtocolVersion
{
    public const int Current = 1;
    public const string Header = "Binguschat-Protocol";

    private const int RetryAfterSeconds = 300;

    /// <summary>Refuses API calls from clients on another protocol version. No header means version 1.</summary>
    public static void UseProtocolVersion(this WebApplication app) => app.Use(async (context, next) =>
    {
        var version = Read(context.Request);

        if (version == Current || !IsChecked(context.Request.Path))
        {
            await next(context);
            return;
        }

        var (code, message) = version < Current
            ? ("client_outdated", "The client must be updated")
            : ("server_outdated", "The server must be updated");

        await ApiResults.WriteFailureAsync(context, new ApiFailure(StatusCodes.Status426UpgradeRequired, code,
            $"{message}: this server uses protocol version {Current}", RetryAfter: RetryAfterSeconds));
    });

    // LiveKit calls the webhook, and does not send a version.
    private static bool IsChecked(PathString path) =>
        path.StartsWithSegments("/api/v1") && !path.StartsWithSegments("/api/v1/voice/webhook");

    private static int Read(HttpRequest request)
    {
        if (!request.Headers.TryGetValue(Header, out var value))
        {
            return 1;
        }

        return int.TryParse(value.ToString(), NumberStyles.None, CultureInfo.InvariantCulture, out var version) ? version : 0;
    }
}
