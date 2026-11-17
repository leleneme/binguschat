// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;
using Tomlyn.Serialization;

namespace Binguschat.Id.Configuration;

public sealed class PrivacyOptions : ConfigSection
{
    public string OperatorName { get; set; } = "";
    public string ContactEmail { get; set; } = "";
    public string OperatorUrl { get; set; } = "";
    public string PolicyUrl { get; set; } = "";
    public string LegalBasis { get; set; } = "";
    public string ServiceProviders { get; set; } = "";
    public string LogRetention { get; set; } = "";
    public string BackupRetention { get; set; } = "";
    public string InternationalTransfers { get; set; } = "";
    public string AdditionalInformation { get; set; } = "";

    [TomlIgnore]
    public bool HasRequiredDetails => new[]
    {
        OperatorName, ContactEmail, LegalBasis, ServiceProviders,
        LogRetention, BackupRetention, InternationalTransfers
    }.All(value => !string.IsNullOrWhiteSpace(value));
}

public sealed class PrivacyOptionsValidator : AbstractValidator<PrivacyOptions>
{
    public PrivacyOptionsValidator()
    {
        RuleFor(options => options.OperatorName).NotNull().MaximumLength(200);
        RuleFor(options => options.ContactEmail).NotNull().MaximumLength(254);
        When(options => !string.IsNullOrEmpty(options.ContactEmail), () =>
            RuleFor(options => options.ContactEmail).Mailbox());

        RuleFor(options => options.OperatorUrl).Must(ValidUrl)
            .WithMessage("must be empty or an absolute HTTPS URL without credentials");

        RuleFor(options => options.PolicyUrl).Must(ValidUrl)
            .WithMessage("must be empty or an absolute HTTPS URL without credentials");

        RuleFor(options => options.LegalBasis).NotNull().MaximumLength(5000);
        RuleFor(options => options.ServiceProviders).NotNull().MaximumLength(5000);
        RuleFor(options => options.LogRetention).NotNull().MaximumLength(5000);
        RuleFor(options => options.BackupRetention).NotNull().MaximumLength(5000);
        RuleFor(options => options.InternationalTransfers).NotNull().MaximumLength(5000);
        RuleFor(options => options.AdditionalInformation).NotNull().MaximumLength(10000);
    }

    private static bool ValidUrl(string? value) => value == "" ||
        (value is { Length: <= 2048 } && !value.Any(char.IsWhiteSpace) &&
            Uri.TryCreate(value, UriKind.Absolute, out var uri) &&
            uri.Scheme == "https" && uri.Host.Length > 0 && uri.UserInfo.Length == 0);
}
