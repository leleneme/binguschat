// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.AspNetCore.Diagnostics;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace Binguschat.Id.Http;

public static class ApiMiddleware
{
    public static void UseApiResponses(this WebApplication app)
    {
        app.Use(async (context, next) =>
        {
            if (context.GetEndpoint()?.Metadata.GetMetadata<PageActionDescriptor>() is not null)
            {
                context.Items["BrowserPage"] = true;
            }

            context.Response.OnStarting(() =>
            {
                context.Response.Headers["X-Request-Id"] = context.TraceIdentifier;
                context.Response.Headers["X-Content-Type-Options"] = "nosniff";

                if (!context.Response.Headers.ContainsKey("Cache-Control"))
                {
                    context.Response.Headers.CacheControl = "no-store";
                }

                return Task.CompletedTask;
            });

            await next(context);
        });

        app.UseExceptionHandler(new ExceptionHandlerOptions
        {
            // Log only the exception type and request ID; parser errors may contain credentials.
            SuppressDiagnosticsCallback = _ => true,
            ExceptionHandler = async context =>
            {
                var error = context.Features.Get<IExceptionHandlerFeature>()!.Error;
                var failure = error is BadHttpRequestException badRequest
                    ? FailureForStatus(badRequest.StatusCode)
                    : FailureForStatus(500);

                if (failure.Status == 500)
                {
                    app.Logger.LogError(
                        "Unhandled {Type} during request {RequestId}",
                        error.GetType().Name,
                        context.TraceIdentifier);
                }

                if (context.Items.ContainsKey("BrowserPage") && context.Request.Path != "/error")
                {
                    RedirectToBrowserError(context, failure.Status);
                    return;
                }

                await ApiResults.WriteFailureAsync(context, failure);
            }
        });

        app.UseStatusCodePages(async status =>
        {
            var context = status.HttpContext;
            var failure = FailureForStatus(context.Response.StatusCode);

            if (context.Items.ContainsKey("BrowserPage") && context.Request.Path != "/error")
            {
                RedirectToBrowserError(context, failure.Status);
                return;
            }

            await ApiResults.WriteFailureAsync(context, failure);
        });
    }

    private static void RedirectToBrowserError(HttpContext context, int status) =>
        context.Response.Redirect($"/error?status={status}&reference={Uri.EscapeDataString(context.TraceIdentifier)}");

    private static ApiFailure FailureForStatus(int status) => status switch
    {
        400 => new(400, "invalid_json", "Body must be valid JSON matching the request format"),
        404 => new(404, "not_found", "Resource not found"),
        405 => new(405, "method_not_allowed", "Method not allowed"),
        413 => new(413, "request_too_large", "Request body exceeds the endpoint size limit"),
        415 => new(415, "unsupported_media_type", "Unsupported request content type"),
        _ => new(status, "internal_error", "An unexpected server error occurred")
    };
}
