// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Web;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages.Account;

public sealed class ExportsModel(DataExportService exports) : UiPageModel
{
    [BindProperty] public CreateDataExportRequest Input { get; set; } = new(null);
    public DataExportResponse? Export { get; private set; }

    public async Task<IActionResult> OnGetAsync(Guid? id, CancellationToken cancellationToken)
    {
        if (id is not null)
        {
            var result = await exports.GetAsync(UserId, SessionId, id.Value, false, cancellationToken);
            if (Succeeded(result))
                Export = result.Value!.Export;
        }

        return Page();
    }

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await exports.CreateAsync(UserId, SessionId, Input.Password!, cancellationToken);
        return Succeeded(result) ? RedirectToPage(new { id = result.Value!.Id }) : Page();
    }

    public async Task<IActionResult> OnGetDownloadAsync(Guid id, CancellationToken cancellationToken)
    {
        var result = await exports.GetAsync(UserId, SessionId, id, true, cancellationToken);

        if (!Succeeded(result))
        {
            return Page();
        }
        Export = result.Value!.Export;

        if (result.Value.Content is not { } content)
        {
            ModelState.AddModelError("", "This export is not ready or has expired.");
            return Page();
        }

        return File(content, "application/json", $"binguschat-account-{id}.json");
    }
}
