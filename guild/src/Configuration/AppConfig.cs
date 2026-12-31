// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;
using FluentValidation;
using Npgsql;
using Tomlyn.Serialization;

namespace Binguschat.Guild.Configuration;

public abstract class ConfigSection
{
    [TomlExtensionData]
    public Dictionary<string, object?> UnknownSettings { get; set; } = [];
}

public sealed class AppConfig : ConfigSection
{
    public string Origin { get; set; } = "";
    public GuildOptions Guild { get; set; } = new();
    public HttpOptions Http { get; set; } = new();
    public DatabaseOptions Database { get; set; } = new();
    public AdministrationOptions Administration { get; set; } = new();
    public IssuerOptions Issuers { get; set; } = new();
    public SessionOptions Sessions { get; set; } = new();
    public AttachmentOptions Attachments { get; set; } = new();
    public EmbedOptions Embeds { get; set; } = new();
    public EventOptions Events { get; set; } = new();
    public RetentionOptions Retention { get; set; } = new();
    public VoiceOptions Voice { get; set; } = new();
}

public sealed class GuildOptions : ConfigSection
{
    public string Name { get; set; } = "Binguschat guild";
}

public sealed class HttpOptions : ConfigSection
{
    public string Host { get; set; } = "127.0.0.1";
    public int Port { get; set; } = 8081;
    public List<string> TrustedProxies { get; set; } = [];
    public int AnonymousRequestsPerMinute { get; set; } = 30;
}

public sealed class DatabaseOptions : ConfigSection
{
    public string ConnectionString { get; set; } = "";
    public string? Username { get; set; }
    public string? Password { get; set; }
    public int MaxPoolSize { get; set; } = 10;
    public int ConnectionTimeoutMs { get; set; } = 5000;
}

public sealed class ConfigValidator : AbstractValidator<AppConfig>
{
    public ConfigValidator()
    {
        RuleFor(config => config).Custom(ValidateKnownSettings);

        RuleFor(config => config.Origin).Must(InputRules.IsCanonicalOrigin)
            .WithMessage("must be a canonical HTTPS origin without a trailing slash or explicit port 443");

        RuleFor(config => config.Guild.Name).NotEmpty()
            .Must(name => name is not null && InputRules.ValidUnicode(name) && InputRules.Length(name) <= 100)
            .WithMessage("must contain at most 100 Unicode characters");

        RuleFor(config => config.Http.Host).NotEmpty()
            .Must(host => host is not null && Uri.CheckHostName(host.Trim('[', ']')) != UriHostNameType.Unknown)
            .WithMessage("must be a listener hostname or IP address");
        RuleFor(config => config.Http.Port).InclusiveBetween(1, 65535);

        RuleFor(config => config.Http.TrustedProxies)
            .Must(networks => networks.Count <= 100 && networks.All(network => System.Net.IPNetwork.TryParse(network, out _)))
            .WithMessage("must contain at most 100 CIDR networks");
        RuleFor(config => config.Http.AnonymousRequestsPerMinute).InclusiveBetween(1, 1_000_000);

        RuleFor(config => config.Database.ConnectionString).Must(ValidConnectionString)
            .WithMessage("must be a valid PostgreSQL connection string");
        RuleFor(config => config.Database.MaxPoolSize).InclusiveBetween(1, 100);
        RuleFor(config => config.Database.ConnectionTimeoutMs).InclusiveBetween(250, 60000);

        RuleFor(config => config.Administration).SetValidator(new AdministrationOptionsValidator());

        RuleFor(config => config.Issuers).SetValidator(new IssuerOptionsValidator());
        RuleFor(config => config.Sessions.IdentityGraceDays).InclusiveBetween(0, 30);
        RuleFor(config => config.Attachments).SetValidator(new AttachmentOptionsValidator());
        RuleFor(config => config.Embeds).SetValidator(new EmbedOptionsValidator());
        RuleFor(config => config.Events.RetentionHours).InclusiveBetween(1, 168);
        RuleFor(config => config.Retention.AuditDays).InclusiveBetween(1, 3650);
        RuleFor(config => config.Voice).SetValidator(new VoiceOptionsValidator());
    }

    private static void ValidateKnownSettings(AppConfig config, ValidationContext<AppConfig> context)
    {
        (string Prefix, ConfigSection Section)[] sections =
        [
            ("", config), ("guild.", config.Guild), ("http.", config.Http),
            ("database.", config.Database), ("administration.", config.Administration),
            ("issuers.", config.Issuers), ("sessions.", config.Sessions), ("attachments.", config.Attachments),
            ("embeds.", config.Embeds), ("events.", config.Events), ("retention.", config.Retention), ("voice.", config.Voice),
            .. config.Issuers.Pinned.Select((pin, index) => ($"issuers.pinned[{index}].", (ConfigSection)pin))
        ];

        foreach (var (prefix, section) in sections)
        {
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
            return !string.IsNullOrWhiteSpace(value) &&
                !string.IsNullOrWhiteSpace(new NpgsqlConnectionStringBuilder(value).Host);
        }
        catch (ArgumentException)
        {
            return false;
        }
    }
}
