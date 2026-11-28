// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using FluentValidation;
using Tomlyn.Serialization;

namespace Binguschat.Guild.Configuration;

public sealed class VoiceOptions : ConfigSection
{
    public const int MinSecretLength = 32;

    public bool Enabled { get; set; }

    // What clients connect to.
    public string Url { get; set; } = "";

    // What the guild calls.
    public string ApiUrl { get; set; } = "";

    public string ApiKey { get; set; } = "";

    // Resolved against the configuration file.
    public string ApiSecretFile { get; set; } = "";

    // Read from ApiSecretFile at startup.
    [TomlIgnore]
    public string ApiSecret { get; set; } = "";
}

public sealed class VoiceOptionsValidator : AbstractValidator<VoiceOptions>
{
    public VoiceOptionsValidator()
    {
        When(options => options.Enabled, () =>
        {
            RuleFor(options => options.Url).Must(url => IsUrl(url, "ws", "wss"))
                .WithMessage("must be a ws or wss URL");
            RuleFor(options => options.ApiUrl).Must(url => IsUrl(url, "http", "https"))
                .WithMessage("must be an http or https URL");
            RuleFor(options => options.ApiKey)
                .Must(key => key.Length is > 0 and <= 128 && key.All(character => char.IsAsciiLetterOrDigit(character) || character is '-' or '_' or '.'))
                .WithMessage("must contain 1 to 128 letters, digits, dots, hyphens or underscores");
            RuleFor(options => options.ApiSecretFile)
                .Must(path => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0'))
                .WithMessage("must be the path of a file holding the API secret");
            RuleFor(options => options.ApiSecret).MinimumLength(VoiceOptions.MinSecretLength)
                .OverridePropertyName(nameof(VoiceOptions.ApiSecretFile))
                .WithMessage($"must name a readable file holding a secret of at least {VoiceOptions.MinSecretLength} characters");
        });
    }

    private static bool IsUrl(string value, params string[] schemes) =>
        Uri.TryCreate(value, UriKind.Absolute, out var uri) && schemes.Contains(uri.Scheme) &&
        uri.Host.Length > 0 && uri.UserInfo.Length == 0 && uri.Query.Length == 0 && uri.Fragment.Length == 0;
}
