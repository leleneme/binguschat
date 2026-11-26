// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.AspNetCore.Diagnostics;

namespace Binguschat.Guild.Http;

public static class ApiMiddleware
{
    public static void UseApiResponses(this WebApplication app)
    {
        app.Use(async (context, next) =>
        {
            context.Response.OnStarting(() =>
            {
                // Default to no-store; endpoints such as discovery may opt into public caching.
                if (!context.Response.Headers.ContainsKey("Cache-Control"))
                {
                    context.Response.Headers.CacheControl = "no-store";
                }

                context.Response.Headers["X-Content-Type-Options"] = "nosniff";
                context.Response.Headers["X-Request-Id"] = context.TraceIdentifier;
                return Task.CompletedTask;
            });

            await next(context);
        });

        app.UseExceptionHandler(new ExceptionHandlerOptions
        {
            SuppressDiagnosticsCallback = _ => true,
            ExceptionHandler = async context =>
            {
                var error = context.Features.Get<IExceptionHandlerFeature>()!.Error;
                var failure = error is BadHttpRequestException bad ? FailureForStatus(bad.StatusCode) : FailureForStatus(500);

                if (failure.Status == 500)
                {
                    app.Logger.LogError("Unhandled {Type} during request {RequestId}", error.GetType().Name, context.TraceIdentifier);
                }

                await ApiResults.WriteFailureAsync(context, failure);
            }
        });

        app.UseStatusCodePages(context => ApiResults.WriteFailureAsync(context.HttpContext,
            FailureForStatus(context.HttpContext.Response.StatusCode)));
    }

    private static ApiFailure FailureForStatus(int status) => status switch
    {
        400 => new(400, "invalid_json", "Body must match the request format"),
        404 => new(404, "not_found", "Resource not found"),
        405 => new(405, "method_not_allowed", "Method not allowed"),
        413 => new(413, "request_too_large", "Request body exceeds the endpoint size limit"),
        415 => new(415, "unsupported_media_type", "Unsupported request content type"),
        _ => new(status, "internal_error", "An unexpected server error occurred")
    };
}
