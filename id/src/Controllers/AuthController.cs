// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using Binguschat.Id.Configuration;
using Binguschat.Id.Http;
using Binguschat.Id.Http.Authentication;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Controllers;

[ApiController]
[Route("api/v1/auth")]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status400BadRequest)]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status413PayloadTooLarge)]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status415UnsupportedMediaType)]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status422UnprocessableEntity)]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status500InternalServerError)]
[ProducesResponseType<ErrorResponse>(StatusCodes.Status503ServiceUnavailable)]
public sealed class AuthController(
    RegistrationService registration,
    LoginService login,
    EmailVerificationService verification,
    VerificationResends resends,
    SessionService sessions,
    PasswordService passwords,
    PasswordResetRequests resetRequests,
    AccountService accounts,
    GuildAdmissionService admission,
    AppConfig config) : ControllerBase
{
    /// <summary>Issues a five-minute identity proof bound to a guild origin and challenge.</summary>
    [Authorize]
    [HttpPost("guild-admission")]
    [ServiceFilter<ValidationFilter<GuildAdmissionRequest>>]
    [ProducesResponseType<GuildAdmissionResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status401Unauthorized)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status403Forbidden)]
    public async Task<ActionResult<GuildAdmissionResponse>> GuildAdmissionAsync(
        GuildAdmissionRequest request, CancellationToken cancellationToken)
    {
        var userId = Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);
        var sessionId = Guid.Parse(User.FindFirstValue(IdSessionHandler.SessionIdClaim)!);
        var result = await admission.IssueAsync(userId, sessionId, request, cancellationToken);

        Response.Headers.CacheControl = "no-store";
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Consumes the single-use token and activates the new email address.</summary>
    [HttpPost("email-change/confirm")]
    [ServiceFilter<ValidationFilter<ConfirmEmailChangeRequest>>]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> ConfirmEmailChangeAsync(ConfirmEmailChangeRequest request, CancellationToken cancellationToken)
    {
        var result = await accounts.ConfirmEmailChangeAsync(request.Token!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    /// <summary>Accepts a password reset request without revealing account eligibility.</summary>
    [HttpPost("password-reset/request")]
    [ServiceFilter<ValidationFilter<PasswordResetRequest>>]
    [ProducesResponseType<MessageResponse>(StatusCodes.Status202Accepted)]
    public ActionResult<MessageResponse> RequestPasswordReset(PasswordResetRequest request)
    {
        if (!config.Smtp.Enabled)
        {
            return ApiResults.Failure(HttpContext, ServiceError.EmailUnavailable);
        }

        if (!resetRequests.TrySchedule(request.Login!.ToLowerInvariant()))
        {
            return ApiResults.Failure(HttpContext, ServiceError.Busy);
        }

        return Accepted(new MessageResponse("If this account is eligible, check its verified email for a reset token"));
    }

    /// <summary>Consumes an email reset token and returns a replacement recovery code.</summary>
    [HttpPost("password-reset/confirm")]
    [ServiceFilter<ValidationFilter<ConfirmPasswordResetRequest>>]
    [ProducesResponseType<RecoveryCodeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<RecoveryCodeResponse>> ConfirmPasswordResetAsync(ConfirmPasswordResetRequest request, CancellationToken cancellationToken)
    {
        var result = await passwords.RecoverAsync(null, request.Token!, request.NewPassword!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Consumes a recovery code and returns its replacement; login is required afterward.</summary>
    [HttpPost("recover")]
    [ServiceFilter<ValidationFilter<RecoverAccountRequest>>]
    [ProducesResponseType<RecoveryCodeResponse>(StatusCodes.Status200OK)]
    public async Task<ActionResult<RecoveryCodeResponse>> RecoverAsync(RecoverAccountRequest request, CancellationToken cancellationToken)
    {
        var result = await passwords.RecoverAsync(request.Username!, request.RecoveryCode!, request.NewPassword!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : Ok(result.Value);
    }

    /// <summary>Revokes the current ID session.</summary>
    [Authorize]
    [HttpPost("logout")]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> LogoutAsync(CancellationToken cancellationToken)
    {
        var userId = Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);
        var sessionId = Guid.Parse(User.FindFirstValue(IdSessionHandler.SessionIdClaim)!);
        var result = await sessions.RevokeAsync(userId, sessionId, sessionId, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    /// <summary>Checks your password and revokes all ID sessions, including this one.</summary>
    [Authorize]
    [HttpPost("logout-all")]
    [ServiceFilter<ValidationFilter<LogoutAllRequest>>]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> LogoutAllAsync(LogoutAllRequest request, CancellationToken cancellationToken)
    {
        var userId = Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);
        var sessionId = Guid.Parse(User.FindFirstValue(IdSessionHandler.SessionIdClaim)!);
        var result = await sessions.LogoutAllAsync(userId, sessionId, request.Password!, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    /// <summary>Creates an account and returns its recovery code once.</summary>
    /// <remarks>All new accounts require email verification. Registration does not create a login session.</remarks>
    [HttpPost("register")]
    [ServiceFilter<ValidationFilter<RegistrationRequest>>]
    [ProducesResponseType<RegistrationResponse>(StatusCodes.Status201Created)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status403Forbidden)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status409Conflict)]
    public async Task<ActionResult<RegistrationResponse>> RegisterAsync(
        RegistrationRequest request,
        CancellationToken cancellationToken)
    {
        var result = await registration.RegisterAsync(request, cancellationToken);

        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        return StatusCode(StatusCodes.Status201Created, result.Value);
    }

    /// <summary>Signs in with a username or verified email and returns a new session.</summary>
    /// <remarks>The session token is returned once and expires after 30 days of inactivity.</remarks>
    [HttpPost("login")]
    [ServiceFilter<ValidationFilter<LoginRequest>>]
    [ProducesResponseType<LoginResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status401Unauthorized)]
    public async Task<ActionResult<LoginResponse>> LoginAsync(
        LoginRequest request,
        CancellationToken cancellationToken)
    {
        var result = await login.LoginAsync(request, cancellationToken);

        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        return Ok(result.Value);
    }

    /// <summary>Verifies an email address using its single-use verification code.</summary>
    [HttpPost("verify-email/confirm")]
    [ServiceFilter<ValidationFilter<EmailVerificationRequest>>]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> ConfirmEmailAsync(
        EmailVerificationRequest request,
        CancellationToken cancellationToken)
    {
        var result = await verification.ConfirmAsync(request, cancellationToken);

        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        return NoContent();
    }

    /// <summary>Queues another verification email for an eligible pending account.</summary>
    /// <remarks>Acceptance does not confirm account existence or guarantee delivery.</remarks>
    [HttpPost("verify-email/resend")]
    [ServiceFilter<ValidationFilter<ResendVerificationRequest>>]
    [ProducesResponseType<MessageResponse>(StatusCodes.Status202Accepted)]
    public async Task<ActionResult<MessageResponse>> ResendVerificationAsync(ResendVerificationRequest request)
    {
        if (!config.Smtp.Enabled)
        {
            return ApiResults.Failure(HttpContext, ServiceError.EmailUnavailable);
        }

        var prepared = await verification.PrepareAsync();

        if (prepared is null)
        {
            return ApiResults.Failure(HttpContext, ServiceError.Busy);
        }

        var address = request.Email!.ToLowerInvariant();

        if (!resends.TrySchedule(address, prepared))
        {
            return ApiResults.Failure(HttpContext, ServiceError.Busy);
        }

        var response = new MessageResponse("If this address needs verification, check its inbox for a code");
        return Accepted(response);
    }
}
