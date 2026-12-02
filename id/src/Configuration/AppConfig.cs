// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models;
using FluentValidation;
using Npgsql;
using Tomlyn.Serialization;

namespace Binguschat.Id.Configuration;

public abstract class ConfigSection
{
    [TomlExtensionData]
    public Dictionary<string, object?> UnknownSettings { get; set; } = [];
}

public sealed class AppConfig : ConfigSection
{
    public string Issuer { get; set; } = "";
    public HttpOptions Http { get; set; } = new();
    public DatabaseOptions Database { get; set; } = new();
    public SigningOptions Signing { get; set; } = new();
    public RegistrationOptions Registration { get; set; } = new();
    public WebOptions Web { get; set; } = new();
    public PrivacyOptions Privacy { get; set; } = new();
    public AdministrationOptions Administration { get; set; } = new();
    public RetentionOptions Retention { get; set; } = new();

    [TomlPropertyName("blob-scan")]
    public BlobScanOptions BlobScan { get; set; } = new();

    [TomlPropertyName("guild-admission")]
    public GuildAdmissionOptions GuildAdmission { get; set; } = new();

    [TomlRequired]
    public SmtpOptions Smtp { get; set; } = new();

    [TomlRequired]
    [TomlPropertyName("blob-storage")]
    public BlobStorageOptions BlobStorage { get; set; } = new();
}

public sealed class ConfigValidator : AbstractValidator<AppConfig>
{
    public ConfigValidator()
    {
        RuleFor(config => config)
            .Custom(ValidateKnownSettings);

        RuleFor(config => config.Issuer)
            .Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS origin without a trailing slash or explicit port 443");

        RuleFor(config => config.Http.Host)
            .Cascade(CascadeMode.Stop)
            .NotEmpty()
            .Must(host => Uri.CheckHostName(host.Trim('[', ']')) != UriHostNameType.Unknown)
            .WithMessage("must be a valid listener hostname or IP address");

        RuleFor(config => config.Http.Port)
            .InclusiveBetween(1, 65535);

        RuleFor(config => config.Http.TrustedProxies)
            .Must(networks => networks.Count <= 100 && networks.All(network => System.Net.IPNetwork.TryParse(network, out _)))
            .WithMessage("must contain at most 100 CIDR networks");

        RuleFor(config => config.Http.AnonymousRequestsPerMinute)
            .InclusiveBetween(1, 1_000_000);

        RuleFor(config => config.Database.ConnectionString)
            .Must(ValidConnectionString)
            .WithMessage("must be a valid PostgreSQL connection string");

        RuleFor(config => config.Database.MaxPoolSize)
            .InclusiveBetween(1, 100);

        RuleFor(config => config.Database.ConnectionTimeoutMs)
            .InclusiveBetween(250, 60000);

        RuleFor(config => config.Signing.PrivateKey)
            .Cascade(CascadeMode.Stop)
            .NotEmpty()
            .Must(path => !path.Contains('\0'))
            .WithMessage("must be a valid file path");

        RuleFor(config => config.Signing.PublicKeys)
            .NotNull()
            .Must(paths => paths is not null && paths.Count <= 7)
            .WithMessage("must contain at most seven additional public key paths");

        RuleForEach(config => config.Signing.PublicKeys)
            .Must(path => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0'))
            .WithMessage("must be a valid public key file path");

        RuleFor(config => config.Registration.Mode)
            .Must(mode => mode is "open" or "invite_only" or "closed")
            .WithMessage("must be open, invite_only, or closed");

        RuleFor(config => config.BlobScan)
            .SetValidator(new BlobScanOptionsValidator());

        RuleFor(config => config.Web)
            .SetValidator(new WebOptionsValidator());

        RuleFor(config => config.Privacy)
            .SetValidator(new PrivacyOptionsValidator());

        RuleFor(config => config.Administration)
            .SetValidator(new AdministrationOptionsValidator());

        RuleFor(config => config.Retention)
            .SetValidator(new RetentionOptionsValidator());

        RuleFor(config => config.GuildAdmission)
            .SetValidator(new GuildAdmissionOptionsValidator());

        RuleFor(config => config.BlobStorage)
            .SetValidator(new BlobStorageValidator());

        RuleFor(config => config.Smtp)
            .SetValidator(new SmtpValidator())
            .When(config => config.Smtp.Enabled);
    }

    private static void ValidateKnownSettings(AppConfig config, ValidationContext<AppConfig> context)
    {
        (string Prefix, ConfigSection? Section)[] sections =
        [
            ("", config),
            ("http.", config.Http),
            ("database.", config.Database),
            ("signing.", config.Signing),
            ("registration.", config.Registration),
            ("retention.", config.Retention),
            ("administration.", config.Administration),
            ("web.", config.Web),
            ("privacy.", config.Privacy),
            ("blob-scan.", config.BlobScan),
            ("guild-admission.", config.GuildAdmission),
            ("smtp.", config.Smtp),
            ("blob-storage.", config.BlobStorage),
            ("blob-storage.fs.", config.BlobStorage.Fs)
        ];

        foreach (var (prefix, section) in sections)
        {
            if (section is null)
            {
                continue;
            }

            foreach (var key in section.UnknownSettings.Keys)
            {
                context.AddFailure(prefix + key, "is not a recognized setting");
            }
        }
    }

    private static bool ValidConnectionString(string value)
    {
        try
        {
            return !string.IsNullOrWhiteSpace(new NpgsqlConnectionStringBuilder(value).Host);
        }
        catch (ArgumentException)
        {
            return false;
        }
    }
}

public sealed class HttpOptions : ConfigSection
{
    public string Host { get; set; } = "127.0.0.1";
    public int Port { get; set; } = 8080;
    public List<string> TrustedProxies { get; set; } = [];
    public int AnonymousRequestsPerMinute { get; set; } = 60;
}

public sealed class DatabaseOptions : ConfigSection
{
    public string ConnectionString { get; set; } = "";
    public string? Username { get; set; }
    public string? Password { get; set; }

    public int MaxPoolSize { get; set; } = 10;
    public int ConnectionTimeoutMs { get; set; } = 5000;
}

public sealed class SigningOptions : ConfigSection
{
    public string PrivateKey { get; set; } = "keys/id-private.pem";
    public List<string> PublicKeys { get; set; } = [];
}

public sealed class RegistrationOptions : ConfigSection
{
    public string Mode { get; set; } = "open";
}

public sealed class SmtpOptions : ConfigSection
{
    public string Host { get; set; } = "";
    public int? Port { get; set; }
    public string Security { get; set; } = "starttls";

    public string? Username { get; set; }
    public string? Password { get; set; }

    public string From { get; set; } = "";

    public int ConnectionTimeoutMs { get; set; } = 5000;
    public int ReadTimeoutMs { get; set; } = 10000;
    public int WriteTimeoutMs { get; set; } = 10000;
    public int MaxConcurrentSends { get; set; } = 4;

    /// <summary>Without a host, the server sends no email and every feature that needs one is refused.</summary>
    [TomlIgnore]
    public bool Enabled => Host.Length > 0;

    [TomlIgnore]
    public int EffectivePort => Port ?? (Security == "tls" ? 465 : 587);
}

public sealed class SmtpValidator : AbstractValidator<SmtpOptions>
{
    public SmtpValidator()
    {
        RuleFor(smtp => smtp.Host)
            .NotEmpty()
            .Must(host => !host.Any(char.IsWhiteSpace) && !host.Any(char.IsControl))
            .WithMessage("must be a host without whitespace or controls");

        RuleFor(smtp => smtp.EffectivePort)
            .InclusiveBetween(1, 65535);

        RuleFor(smtp => smtp.Security)
            .Must(security => security is "starttls" or "tls" or "none")
            .WithMessage("must be starttls, tls, or none");

        RuleFor(smtp => smtp.From)
            .Mailbox();

        RuleFor(smtp => smtp.ConnectionTimeoutMs)
            .InclusiveBetween(250, 60000);

        RuleFor(smtp => smtp.ReadTimeoutMs)
            .InclusiveBetween(250, 60000);

        RuleFor(smtp => smtp.WriteTimeoutMs)
            .InclusiveBetween(250, 60000);

        RuleFor(smtp => smtp.MaxConcurrentSends)
            .InclusiveBetween(1, 32);

        When(smtp => smtp.Username is not null || smtp.Password is not null, () =>
        {
            RuleFor(smtp => smtp.Username).NotEmpty();
            RuleFor(smtp => smtp.Password).NotEmpty();
        });

        When(smtp => smtp.Security == "none", () =>
        {
            RuleFor(smtp => smtp.Host)
                .Must(host => host is "localhost" or "127.0.0.1" or "::1" or "[::1]")
                .WithMessage("unencrypted SMTP requires loopback");

            RuleFor(smtp => smtp.Username)
                .Null()
                .WithMessage("SMTP authentication requires encryption");
        });
    }
}
