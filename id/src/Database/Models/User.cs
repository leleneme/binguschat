// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Database.Models;

public sealed class User
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public string? Username { get; set; }

    public string? PasswordHash { get; set; }
    public string? Email { get; set; }
    public bool EmailVerified { get; set; }
    public bool ActivationPending { get; set; }
    public byte[]? RecoveryCodeHash { get; set; }

    public string? DisplayName { get; set; }
    public string Bio { get; set; } = "";
    /// <summary>Internal storage reference, for example fs:avatars:ab/cd/image.webp.</summary>
    public string? AvatarBlob { get; set; }

    public string State { get; set; } = "active";
    public long ProfileVersion { get; set; } = 1;
    public long SecurityGeneration { get; set; } = 1;

    public DateTimeOffset? UsernameChangedAt { get; set; }
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset UpdatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? DeletedAt { get; set; }

    public Guid Version { get; set; } = Guid.NewGuid();
}
