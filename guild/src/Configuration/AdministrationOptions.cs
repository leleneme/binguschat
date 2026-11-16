// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;

namespace Binguschat.Guild.Configuration;

public sealed class AdministrationOptions : ConfigSection
{
    public bool Enabled { get; set; } = true;
    public string Directory { get; set; } = DefaultDirectory;
    public int FallbackPort { get; set; } = 9842;

    public static string DefaultDirectory => Path.Combine(
        Environment.GetEnvironmentVariable("XDG_RUNTIME_DIR") is { Length: > 0 } runtime && Path.IsPathFullyQualified(runtime)
            ? runtime : Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "binguschat-guild", "control");
}

public sealed class AdministrationOptionsValidator : AbstractValidator<AdministrationOptions>
{
    public AdministrationOptionsValidator()
    {
        RuleFor(options => options.Directory)
            .Must(path => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0'))
            .WithMessage("must be a valid control directory path");
        RuleFor(options => options.FallbackPort).InclusiveBetween(1, 65535);
    }
}
