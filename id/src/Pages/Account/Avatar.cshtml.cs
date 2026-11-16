// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages.Account;

[RequestSizeLimit(6 * 1024 * 1024)]
[RequestFormLimits(MultipartBodyLengthLimit = 6 * 1024 * 1024)]
public sealed class AvatarModel(SessionService sessions, AvatarService avatars, ProfileService profiles) : UiPageModel
{
    public MeResponse Me { get; private set; } = null!;

    private async Task<bool> LoadAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.GetMeAsync(UserId, SessionId, cancellationToken);
        if (!Succeeded(result))
        {
            return false;
        }

        Me = result.Value!;
        return true;
    }

    public async Task<IActionResult> OnGetAsync(CancellationToken cancellationToken) =>
        await LoadAsync(cancellationToken) ? Page() : await SignOutAsync();

    public async Task<IActionResult> OnPostAsync(IFormFile? avatar, CancellationToken cancellationToken)
    {
        if (!await LoadAsync(cancellationToken))
        {
            return await SignOutAsync();
        }

        if (avatar is null || avatar.Length is 0 or > 5 * 1024 * 1024 ||
            avatar.ContentType is not ("image/png" or "image/jpeg" or "image/webp"))
        {
            ModelState.AddModelError("", "avatar_file_invalid");
            return Page();
        }

        await using var input = avatar.OpenReadStream();
        var result = await avatars.UploadAsync(UserId, SessionId, input, avatar.ContentType, cancellationToken);
        return Succeeded(result) ? Done("notice.avatar_changed") : Page();
    }

    public async Task<IActionResult> OnPostRemoveAsync(CancellationToken cancellationToken)
    {
        if (!await LoadAsync(cancellationToken))
        {
            return await SignOutAsync();
        }

        var result = await profiles.RemoveAvatarAsync(UserId, SessionId, cancellationToken);
        return Succeeded(result) ? Done("notice.avatar_removed") : Page();
    }
}
