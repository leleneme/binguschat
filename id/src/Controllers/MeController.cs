// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using Binguschat.Id.Http;
using Binguschat.Id.Http.Authentication;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Controllers;

[ApiController]
[Authorize]
[Route("api/v1/me")]
public sealed class MeController(AvatarService avatars, SessionService sessions, ProfileService profiles, PasswordService passwords, AccountService accounts, DataExportService exports) : ControllerBase
{
    private Guid UserId => Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);
    private Guid SessionId => Guid.Parse(User.FindFirstValue(IdSessionHandler.SessionIdClaim)!);

    /// <summary>Queues a private account export after checking your password.</summary>
    [HttpPost("data-exports")]
    [ServiceFilter<ValidationFilter<CreateDataExportRequest>>]
    [ProducesResponseType<DataExportResponse>(StatusCodes.Status202Accepted)]
    public async Task<ActionResult<DataExportResponse>> CreateExportAsync(CreateDataExportRequest request, CancellationToken cancellationToken)
    {
        var result = await exports.CreateAsync(UserId, SessionId, request.Password!, cancellationToken);
        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        return Accepted($"/api/v1/me/data-exports/{result.Value!.Id}", result.Value);
    }

    /// <summary>Returns an owned export's status, or its JSON attachment when download=true.</summary>
    [HttpGet("data-exports/{id:guid}")]
    [ProducesResponseType<DataExportResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status404NotFound)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status409Conflict)]
    public async Task<IActionResult> GetExportAsync(Guid id, [FromQuery] bool download, CancellationToken cancellationToken)
    {
        var result = await exports.GetAsync(UserId, SessionId, id, download, cancellationToken);
        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        if (!download)
        {
            return Ok(result.Value!.Export);
        }

        if (result.Value!.Content is not { } content)
        {
            return ApiResults.Failure(HttpContext, ServiceError.ExportNotReady);
        }

        return File(content, "application/json", $"binguschat-account-{id}.json");
    }

    /// <summary>Changes your username with password confirmation and a 30-day cooldown.</summary>
    [HttpPatch("username")]
    [ServiceFilter<ValidationFilter<ChangeUsernameRequest>>]
    [ProducesResponseType<ProfileResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status401Unauthorized)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status409Conflict)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status422UnprocessableEntity)]
    public async Task<ActionResult<ProfileResponse>> ChangeUsernameAsync(
        ChangeUsernameRequest request, CancellationToken cancellationToken)
    {
        var result = await profiles.ChangeUsernameAsync(UserId, SessionId, request.Username!, request.Password!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Starts verification of a new email while keeping your current address active.</summary>
    [HttpPost("email-change")]
    [ServiceFilter<ValidationFilter<ChangeEmailRequest>>]
    [ProducesResponseType<EmailChangeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<EmailChangeResponse>> ChangeEmailAsync(ChangeEmailRequest request, CancellationToken cancellationToken)
    {
        var result = await accounts.ChangeEmailAsync(UserId, SessionId, request.Email!, request.Password!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Deletes your account and revokes every ID credential after checking your password.</summary>
    [HttpDelete]
    [ServiceFilter<ValidationFilter<DeleteAccountRequest>>]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> DeleteAsync(DeleteAccountRequest request, CancellationToken cancellationToken)
    {
        var result = await accounts.DeleteAsync(UserId, SessionId, request.Password!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    /// <summary>Changes your password, rotates recovery code, and revokes all sessions.</summary>
    [HttpPost("password")]
    [ServiceFilter<ValidationFilter<ChangePasswordRequest>>]
    [ProducesResponseType<RecoveryCodeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<RecoveryCodeResponse>> ChangePasswordAsync(ChangePasswordRequest request, CancellationToken cancellationToken)
    {
        var result = await passwords.ChangeAsync(UserId, SessionId, request.CurrentPassword!, request.NewPassword!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Replaces your recovery code after checking your password.</summary>
    [HttpPost("recovery-code/regenerate")]
    [ServiceFilter<ValidationFilter<RegenerateRecoveryCodeRequest>>]
    [ProducesResponseType<RecoveryCodeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<RecoveryCodeResponse>> RegenerateRecoveryCodeAsync(RegenerateRecoveryCodeRequest request, CancellationToken cancellationToken)
    {
        var result = await passwords.RegenerateAsync(UserId, SessionId, request.Password!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Returns your profile and renews session inactivity for 30 days.</summary>
    [HttpGet]
    [ProducesResponseType<MeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<MeResponse>> GetAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.GetMeAsync(UserId, SessionId, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Updates your display name and bio; omitted or null fields remain unchanged.</summary>
    [HttpPatch]
    [ServiceFilter<ValidationFilter<UpdateProfileRequest>>]
    [ProducesResponseType<ProfileResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status422UnprocessableEntity)]
    public async Task<ActionResult<ProfileResponse>> UpdateAsync(
        UpdateProfileRequest request, CancellationToken cancellationToken)
    {
        var result = await profiles.UpdateAsync(UserId, SessionId, request, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Removes your avatar. Repeating the request leaves the profile version unchanged.</summary>
    [HttpDelete("avatar")]
    [ProducesResponseType<ProfileResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<ProfileResponse>> RemoveAvatarAsync(CancellationToken cancellationToken)
    {
        var result = await profiles.RemoveAvatarAsync(UserId, SessionId, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Lists your unexpired sessions without exposing credentials.</summary>
    [HttpGet("sessions")]
    [ProducesResponseType<List<SessionResponse>>(StatusCodes.Status200OK)]
    public async Task<ActionResult<List<SessionResponse>>> ListSessionsAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.ListAsync(UserId, SessionId, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Revokes an owned session, including the current session.</summary>
    [HttpDelete("sessions/{id:guid}")]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> RevokeSessionAsync(Guid id, CancellationToken cancellationToken)
    {
        var result = await sessions.RevokeAsync(UserId, SessionId, id, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    /// <summary>Replaces your avatar with a square PNG, JPEG or WebP image.</summary>
    /// <remarks>Send the raw image body. Maximum 5 MiB and 16 megapixels. Output is 500×500 lossless WebP with nearest-neighbour resizing.</remarks>
    [HttpPut("avatar")]
    [Consumes("image/png", "image/jpeg", "image/webp")]
    [RequestSizeLimit(AvatarImageProcessor.MaxUploadBytes)]
    [ProducesResponseType<AvatarResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status400BadRequest)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status401Unauthorized)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status413PayloadTooLarge)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status415UnsupportedMediaType)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status422UnprocessableEntity)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status500InternalServerError)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status503ServiceUnavailable)]
    public async Task<ActionResult<AvatarResponse>> UploadAvatarAsync(CancellationToken cancellationToken)
    {
        var contentType = Request.ContentType?.Split(';', 2)[0].Trim().ToLowerInvariant();

        if (contentType is not ("image/png" or "image/jpeg" or "image/webp"))
        {
            return ApiResults.Failure(HttpContext, ServiceError.UnsupportedImage);
        }

        var result = await avatars.UploadAsync(UserId, SessionId, Request.Body, contentType, cancellationToken);

        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        return Ok(result.Value);
    }
}
