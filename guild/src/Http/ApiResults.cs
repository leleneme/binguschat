// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Http;

public static class ApiResults
{
    public static ObjectResult Failure(HttpContext context, ApiFailure failure)
    {
        SetRetryAfter(context, failure);
        return new(ErrorBody(failure)) { StatusCode = failure.Status };
    }

    public static ErrorResponse ErrorBody(ApiFailure failure) =>
        new(new ApiError(failure.Code, failure.Message, failure.Details ?? []));

    public static Task WriteFailureAsync(HttpContext context, ApiFailure failure)
    {
        context.Response.StatusCode = failure.Status;
        SetRetryAfter(context, failure);
        return context.Response.WriteAsJsonAsync(ErrorBody(failure), context.RequestAborted);
    }

    private static void SetRetryAfter(HttpContext context, ApiFailure failure)
    {
        if (failure.RetryAfter is { } seconds)
        {
            context.Response.Headers.RetryAfter = seconds.ToString(System.Globalization.CultureInfo.InvariantCulture);
        }
    }
}
