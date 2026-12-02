// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Http;

public static class ApiResults
{
    public static ObjectResult Failure(HttpContext context, ServiceError error) =>
        Failure(context, FromServiceError(error));

    public static ObjectResult Failure(HttpContext context, ApiFailure failure)
    {
        ApplyHeaders(context, failure);
        return new ObjectResult(ErrorBody(failure)) { StatusCode = failure.Status };
    }

    public static Task WriteFailureAsync(HttpContext context, ApiFailure failure)
    {
        ApplyHeaders(context, failure);
        context.Response.StatusCode = failure.Status;

        return context.Response.WriteAsJsonAsync(ErrorBody(failure), context.RequestAborted);
    }

    public static ErrorResponse ErrorBody(ApiFailure failure) =>
        new(new ApiError(failure.Code, failure.Message, failure.Details ?? []));

    private static void ApplyHeaders(HttpContext context, ApiFailure failure)
    {
        if (failure.Code == "invalid_session")
        {
            context.Response.Headers.WWWAuthenticate = "Bearer";
        }

        if (failure.RetryAfter is { } seconds)
        {
            context.Response.Headers.RetryAfter = seconds.ToString(CultureInfo.InvariantCulture);
        }
    }

    public static ApiFailure FromServiceError(ServiceError error) => error switch
    {
        ServiceError.InvalidRecoveryCredential => new(400, "invalid_recovery_credential", "Recovery credential is invalid or expired"),
        ServiceError.EmailConflict => new(409, "email_conflict", "Email change could not be completed with these account details"),
        ServiceError.EmailRateLimited => new(429, "email_rate_limited", "Too many emails were requested for this account; try again later"),
        ServiceError.EmailUnavailable => new(422, "email_unavailable", "This ID server does not send email"),
        ServiceError.InvalidEmailChange => new(400, "invalid_email_change", "Email change token is invalid or expired"),
        ServiceError.UsernameConflict => new(409, "username_conflict", "Username is unavailable"),
        ServiceError.UsernameCooldown => new(409, "username_cooldown", "Username can only be changed once every 30 days"),
        ServiceError.EmailVerificationRequired => new(403, "email_verification_required", "Verify your email before requesting guild admission"),
        ServiceError.ExportNotFound => new(404, "export_not_found", "Export not found"),
        ServiceError.ExportNotReady => new(409, "export_not_ready", "Export is not ready for download"),
        ServiceError.GuildDestinationDenied => new(403, "guild_destination_denied", "This ID server does not permit admission to that guild"),
        ServiceError.UserNotFound => new(404, "user_not_found", "Account not found"),
        ServiceError.Busy => ApiFailure.Busy,
        ServiceError.InvalidSession => new(401, "invalid_session", "A valid ID session is required"),
        ServiceError.InvalidImage => new(400, "invalid_image", "Image is malformed or unsupported"),
        ServiceError.UnsupportedImage => new(415, "unsupported_media_type", "Content-Type must match PNG, JPEG or WebP image data"),
        ServiceError.ImageNotSquare => new(422, "image_not_square", "Image must be square; crop it before uploading"),
        ServiceError.ImageTooLarge => new(422, "image_too_large", "Image must contain at most 16 megapixels"),
        ServiceError.AnimatedImage => new(422, "animated_image", "Animated images are not supported"),
        ServiceError.UploadTooLarge => new(413, "request_too_large", "Avatar exceeds the 5 MiB upload limit"),
        ServiceError.InvalidCredentials => ApiFailure.InvalidCredentials,
        ServiceError.RegistrationClosed => new(403, "registration_closed", "Registration is closed"),
        ServiceError.InvalidInvite => new(403, "invalid_invite", "A valid invitation is required"),
        ServiceError.RegistrationConflict => new(
            409,
            "registration_conflict",
            "Registration could not be completed with these account details"),
        ServiceError.InvalidVerificationCode => new(
            400,
            "invalid_verification_code",
            "Code is invalid or has expired"),
        _ => throw new ArgumentOutOfRangeException(nameof(error), error, "Unknown service error")
    };
}
