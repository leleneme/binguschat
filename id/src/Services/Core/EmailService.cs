// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using MailKit.Net.Smtp;
using MailKit.Security;
using MimeKit;

namespace Binguschat.Id.Services.Core;

public sealed class EmailService(AppConfig config, ILogger<EmailService> logger) : IEmailService, IDisposable
{
    private static readonly TimeSpan QueueTimeout = TimeSpan.FromSeconds(5);

    private readonly SemaphoreSlim slots = new(config.Smtp.MaxConcurrentSends);

    private readonly string verificationSubject =
        Resources.Read("resources/email/verification-code.subject.txt").Trim();
    private readonly string verificationBody = Resources.Read("resources/email/verification-code.txt");

    public Task<bool> SendVerificationAsync(
        string address,
        string code,
        DateTimeOffset expiresAt,
        CancellationToken cancellationToken = default)
    {
        var url = $"{config.Issuer}/verify-email#email={Uri.EscapeDataString(address)}&code={code}";
        var link = config.Web.Enabled
            ? Resources.Read("resources/email/verification-link.txt").Replace("{{url}}", url)
            : "";

        var body = verificationBody
            .Replace("{{issuer}}", config.Issuer)
            .Replace("{{code}}", code)
            .Replace("{{verification_link}}", link)
            .Replace("{{expires_at}}", expiresAt.ToString("u"));

        return SendAsync(address, verificationSubject, body, cancellationToken);
    }

    public Task<bool> SendPasswordResetAsync(
        string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken)
    {
        var body = Resources.Read("resources/email/password-reset.txt")
            .Replace("{{issuer}}", config.Issuer)
            .Replace("{{token}}", token)
            .Replace("{{expires_at}}", expiresAt.ToString("u"));

        var subject = Resources.Read("resources/email/password-reset.subject.txt").Trim();
        return SendAsync(address, subject, body, cancellationToken);
    }

    public Task<bool> SendEmailChangeAsync(
        string address, string token, DateTimeOffset expiresAt, CancellationToken cancellationToken)
    {
        var body = Resources.Read("resources/email/email-change.txt")
            .Replace("{{issuer}}", config.Issuer)
            .Replace("{{token}}", token)
            .Replace("{{expires_at}}", expiresAt.ToString("u"));

        return SendAsync(address, Resources.Read("resources/email/email-change.subject.txt").Trim(), body, cancellationToken);
    }

    public Task<bool> SendEmailChangeNoticeAsync(string address, CancellationToken cancellationToken)
    {
        var body = Resources.Read("resources/email/email-change-notice.txt").Replace("{{issuer}}", config.Issuer);
        return SendAsync(address, Resources.Read("resources/email/email-change-notice.subject.txt").Trim(), body, cancellationToken);
    }

    private async Task<bool> SendAsync(
        string address,
        string subject,
        string body,
        CancellationToken cancellationToken)
    {
        var smtp = config.Smtp;

        if (!smtp.Enabled || !EmailAddresses.IsValid(address))
        {
            return false;
        }

        // Inline and background sends share these slots, so wait briefly instead of dropping mail.
        try
        {
            if (!await slots.WaitAsync(QueueTimeout, cancellationToken))
            {
                logger.LogWarning("SMTP submission skipped: all send slots busy");
                return false;
            }
        }
        catch (OperationCanceledException)
        {
            return false;
        }

        try
        {
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
            deadline.CancelAfter(smtp.ConnectionTimeoutMs + smtp.ReadTimeoutMs + smtp.WriteTimeoutMs);

            using var client = new SmtpClient
            {
                Timeout = Math.Max(smtp.ReadTimeoutMs, smtp.WriteTimeoutMs)
            };

            var message = CreateMessage(smtp.From, address, subject, body);
            await ConnectAsync(client, smtp, deadline.Token);

            if (smtp.Username is not null)
            {
                await client.AuthenticateAsync(smtp.Username, smtp.Password!, deadline.Token);
            }

            await client.SendAsync(message, deadline.Token);
            await DisconnectAsync(client, deadline.Token);

            return true;
        }
        catch (Exception error) when (error is not OutOfMemoryException)
        {
            logger.LogWarning("SMTP submission failed ({Type})", error.GetType().Name);
            return false;
        }
        finally
        {
            slots.Release();
        }
    }

    private static MimeMessage CreateMessage(string sender, string recipient, string subject, string body)
    {
        var message = new MimeMessage
        {
            Subject = subject,
            Body = new TextPart("plain") { Text = body }
        };

        message.From.Add(MailboxAddress.Parse(sender));
        message.To.Add(MailboxAddress.Parse(recipient));

        return message;
    }

    private static async Task ConnectAsync(
        SmtpClient client,
        SmtpOptions smtp,
        CancellationToken cancellationToken)
    {
        var security = smtp.Security switch
        {
            "tls" => SecureSocketOptions.SslOnConnect,
            "starttls" => SecureSocketOptions.StartTls,
            _ => SecureSocketOptions.None
        };

        using var connect = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        connect.CancelAfter(smtp.ConnectionTimeoutMs);

        await client.ConnectAsync(smtp.Host, smtp.EffectivePort, security, connect.Token);
    }

    private static async Task DisconnectAsync(SmtpClient client, CancellationToken cancellationToken)
    {
        try
        {
            await client.DisconnectAsync(true, cancellationToken);
        }
        catch (Exception error) when (error is IOException or OperationCanceledException or MailKit.ProtocolException)
        {
            // Submission succeeded. A disconnect failure must not report it as unsent.
        }
    }

    public void Dispose() => slots.Dispose();
}
