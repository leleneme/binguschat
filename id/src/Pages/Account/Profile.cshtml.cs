// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages.Account;

public sealed class ProfileModel(SessionService sessions, ProfileService profiles) : UiPageModel
{
    [BindProperty] public UpdateProfileRequest Input { get; set; } = new(null, null);
    [BindProperty] public ChangeUsernameRequest Rename { get; set; } = new(null, null);
    public MeResponse Me { get; private set; } = null!;

    private async Task<bool> LoadAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.GetMeAsync(UserId, SessionId, cancellationToken);

        if (!Succeeded(result))
        {
            return false;
        }

        Me = result.Value!;

        if (!Request.HasFormContentType || !Request.Form.ContainsKey("Input.DisplayName"))
        {
            Input = new UpdateProfileRequest(Me.DisplayName, Me.Bio);
        }

        return true;
    }

    public async Task<IActionResult> OnGetAsync(CancellationToken cancellationToken)
    {
        if (!await LoadAsync(cancellationToken))
        {
            return await SignOutAsync();
        }

        Input = new UpdateProfileRequest(Me.DisplayName, Me.Bio);
        return Page();
    }

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await LoadAsync(cancellationToken))
        {
            return await SignOutAsync();
        }

        Input = Input with { Bio = Input.Bio ?? "" };

        if (Input.DisplayName is null)
        {
            ModelState.AddModelError("Input.DisplayName", "validation.display_name.required");
        }

        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await profiles.UpdateAsync(UserId, SessionId, Input, cancellationToken);
        return Succeeded(result) ? Done("notice.profile_saved") : Page();
    }

    public async Task<IActionResult> OnPostRenameAsync(CancellationToken cancellationToken)
    {
        if (!await LoadAsync(cancellationToken))
        {
            return await SignOutAsync();
        }

        if (!await ValidateAsync(Rename, "Rename"))
        {
            return Page();
        }

        var result = await profiles.ChangeUsernameAsync(UserId, SessionId, Rename.Username!, Rename.Password!, cancellationToken);
        return Succeeded(result) ? Done("notice.username_changed") : Page();
    }
}
