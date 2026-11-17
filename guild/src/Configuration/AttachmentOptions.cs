// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Configuration;

public sealed class AttachmentOptions : ConfigSection
{
    // Resolved against the configuration file. Created with owner-only permissions on Unix.
    public string Directory { get; set; } = "../data/attachments";

    public long MaxUploadBytes { get; set; } = 25 * 1024 * 1024;
}

public sealed class AttachmentOptionsValidator : AbstractValidator<AttachmentOptions>
{
    public AttachmentOptionsValidator()
    {
        RuleFor(options => options.Directory)
            .Must(path => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0'))
            .WithMessage("must be a valid directory path");
        RuleFor(options => options.MaxUploadBytes).InclusiveBetween(1024, 500L * 1024 * 1024);
    }
}
