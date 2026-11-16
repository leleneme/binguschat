// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using Binguschat.Guild.Models.Responses;
using FluentValidation;
using Microsoft.AspNetCore.Mvc.Filters;

namespace Binguschat.Guild.Http;

public sealed class ValidationFilter<T>(IValidator<T> validator) : IAsyncActionFilter where T : class
{
    public async Task OnActionExecutionAsync(
        ActionExecutingContext context,
        ActionExecutionDelegate next)
    {
        var request = context.ActionArguments.Values.OfType<T>().Single();
        var validation = await validator.ValidateAsync(request, context.HttpContext.RequestAborted);

        if (validation.IsValid)
        {
            await next();
            return;
        }

        var details = validation.Errors
            .Select(error => new ValidationIssue(
                JsonNamingPolicy.SnakeCaseLower.ConvertName(error.PropertyName),
                error.ErrorCode,
                error.ErrorMessage))
            .ToArray();

        var failure = new ApiFailure(422, "validation_failed", "Request validation failed", details);
        context.Result = ApiResults.Failure(context.HttpContext, failure);
    }
}
