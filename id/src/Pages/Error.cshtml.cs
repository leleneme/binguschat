// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.AspNetCore.Mvc.RazorPages;

namespace Binguschat.Id.Pages;

public sealed class ErrorModel : PageModel
{
    public int Status { get; private set; }
    public string? Reference { get; private set; }

    public void OnGet(int status = 500, string? reference = null)
    {
        Status = status is >= 400 and <= 599 ? status : 500;
        Reference = reference is { Length: <= 100 } ? reference : null;
        Response.StatusCode = Status;
    }
}
