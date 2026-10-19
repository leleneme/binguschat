using System.Text.Json;
using Binguschat.Id.Models.Responses;
using FluentValidation;
using Microsoft.AspNetCore.Mvc.Filters;

namespace Binguschat.Id.Http;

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
