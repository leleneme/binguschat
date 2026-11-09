// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Services.Core;

public interface IEmailService
{
    Task<bool> SendVerificationAsync(string address, string code, DateTimeOffset expiresAt, CancellationToken cancellationToken = default);
    Task<bool> SendPasswordResetAsync(string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken);
    Task<bool> SendEmailChangeAsync(string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken);
    Task<bool> SendEmailChangeNoticeAsync(string address, CancellationToken cancellationToken);
}
