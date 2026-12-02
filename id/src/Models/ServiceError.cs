// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models;

public enum ServiceError
{
    Busy,
    UserNotFound,
    GuildDestinationDenied,
    ExportNotFound,
    ExportNotReady,
    EmailVerificationRequired,
    UsernameConflict,
    UsernameCooldown,
    EmailConflict,
    EmailRateLimited,
    EmailUnavailable,
    InvalidEmailChange,
    InvalidRecoveryCredential,
    InvalidCredentials,
    RegistrationClosed,
    InvalidInvite,
    RegistrationConflict,
    InvalidVerificationCode,
    InvalidSession,
    InvalidImage,
    UnsupportedImage,
    ImageNotSquare,
    ImageTooLarge,
    AnimatedImage,
    UploadTooLarge
}
