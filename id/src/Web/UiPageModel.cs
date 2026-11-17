// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using System.Text.Json;
using Binguschat.Id.Http;
using Binguschat.Id.Http.Authentication;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using FluentValidation;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.Mvc.RazorPages;

namespace Binguschat.Id.Web;

public abstract class UiPageModel : PageModel
{
    protected Guid UserId => Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);
    protected Guid SessionId => Guid.Parse(User.FindFirstValue(IdSessionHandler.SessionIdClaim)!);

    protected async Task<bool> ValidateAsync<T>(T input, string prefix = "Input") where T : class
    {
        var validator = HttpContext.RequestServices.GetRequiredService<IValidator<T>>();
        var result = await validator.ValidateAsync(input, HttpContext.RequestAborted);

        foreach (var error in result.Errors)
        {
            var property = input is RegistrationRequest && error.PropertyName == nameof(RegistrationRequest.Password)
                ? "NewPassword" : error.PropertyName;
            var field = JsonNamingPolicy.SnakeCaseLower.ConvertName(property);
            var reason = error.ErrorCode is "NotNullValidator" or "NotEmptyValidator" ? "required" : "invalid";
            ModelState.AddModelError($"{prefix}.{error.PropertyName}", $"validation.{field}.{reason}");
        }

        return ModelState.IsValid;
    }

    protected bool Succeeded<T>(Outcome<T> result)
    {
        if (result.Error is not { } error)
        {
            return true;
        }

        ModelState.AddModelError("", ApiResults.FromServiceError(error).Code);
        return false;
    }

    protected IActionResult Done(string messageKey, string? page = null)
    {
        TempData["Message"] = messageKey;
        return RedirectToPage(page);
    }

    protected async Task<IActionResult> SignOutAsync()
    {
        await HttpContext.SignOutAsync(BrowserSession.Scheme);
        return RedirectToPage("/Login");
    }
}
