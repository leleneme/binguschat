// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Text.Json;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Services.Domain;

namespace Binguschat.Guild.Administration;

public static class ControlClient
{
    public static async Task<int> RunAsync(string[] args)
    {
        var options = new AdministrationOptions();

        if (args is ["--config", var path, .. var rest])
        {
            options = ConfigLoader.Load(path).Administration;
            args = rest;
        }

        if (Parse(args) is not { } call)
        {
            Console.Error.WriteLine(Usage);
            return args is [] or ["--help"] or ["help"] ? 0 : 2;
        }

        return await SendAsync(options, call);
    }

    private sealed record Call(HttpMethod Method, string Route, object? Body = null);

    private const string Usage = """
        Usage: binguschat-guild ctl [--config <path>] <command>
          status
          owner set <issuer> <subject> [--replace]
          membership set open | invite_only | closed
          sessions revoke --member <member-id> | --all
          channels create <name> [--topic <text>] [--slowmode <seconds>] [--voice]
          channels deleted
          channels purge <channel-id> --confirm
          invites list [--after <invite-id>]
          invites create [--uses <n>] [--expires-in-days <n>]
          invites revoke <invite-id>
          issuers
          diagnostics
        """;

    private static Call? Parse(string[] args) => args switch
    {
        ["status"] => new(HttpMethod.Get, "control/status"),
        ["owner", "set", var issuer, var subject] when IsId(subject, out var id) =>
            new(HttpMethod.Post, "control/owner", new SetOwnerRequest(issuer, id)),
        ["owner", "set", var issuer, var subject, "--replace"] when IsId(subject, out var id) =>
            new(HttpMethod.Post, "control/owner", new SetOwnerRequest(issuer, id, Replace: true)),
        ["membership", "set", var mode] when mode is MembershipModes.Open or MembershipModes.InviteOnly or MembershipModes.Closed =>
            new(HttpMethod.Post, "control/membership", new SetMembershipRequest(mode)),
        ["sessions", "revoke", "--member", var member] when IsId(member, out var id) =>
            new(HttpMethod.Post, "control/sessions/revoke", new RevokeSessionsRequest(id, false)),
        ["sessions", "revoke", "--all"] => new(HttpMethod.Post, "control/sessions/revoke", new RevokeSessionsRequest(null, true)),
        ["channels", "create", var name, .. var flags] when TryChannelOptions(name, flags, out var channel) =>
            new(HttpMethod.Post, "control/channels", channel),
        ["channels", "deleted"] => new(HttpMethod.Get, "control/channels/deleted"),
        // Permanent: requires the explicit flag.
        ["channels", "purge", var channel, "--confirm"] when IsId(channel, out var id) =>
            new(HttpMethod.Post, $"control/channels/{id}/purge"),
        ["invites", "list"] => new(HttpMethod.Get, "control/invites"),
        ["invites", "list", "--after", var id] when Guid.TryParse(id, out _) => new(HttpMethod.Get, $"control/invites?after={id}"),
        ["invites", "create", .. var flags] when TryInviteOptions(flags, out var invite) => new(HttpMethod.Post, "control/invites", invite),
        ["invites", "revoke", var id] when Guid.TryParse(id, out _) => new(HttpMethod.Delete, $"control/invites/{id}"),
        ["issuers"] => new(HttpMethod.Get, "control/issuers"),
        ["diagnostics"] => new(HttpMethod.Get, "control/diagnostics"),
        _ => null
    };

    private static bool IsId(string value, out Guid id) => Guid.TryParse(value, out id) && id != Guid.Empty;

    private static async Task<int> SendAsync(AdministrationOptions options, Call call)
    {
        try
        {
            var endpoint = File.ReadAllText(Path.Combine(options.Directory, "endpoint"));
            var token = File.ReadAllText(Path.Combine(options.Directory, "token"));

            if (token.Length != 43 || !token.All(character => char.IsAsciiLetterOrDigit(character) || character is '-' or '_'))
            {
                throw new IOException("Invalid control credential file");
            }

            bool unix = endpoint == "unix";

            if (!unix && endpoint != $"tcp:{options.FallbackPort}")
            {
                throw new IOException("Invalid local control endpoint");
            }

            using var handler = new SocketsHttpHandler
            {
                UseProxy = false,
                UseCookies = false,
                AllowAutoRedirect = false,
                ConnectCallback = async (_, cancellationToken) =>
                {
                    var socket = new Socket(unix ? AddressFamily.Unix : AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Unspecified);

                    try
                    {
                        EndPoint target = unix ? new UnixDomainSocketEndPoint(Path.Combine(options.Directory, "control.sock")) :
                            new IPEndPoint(IPAddress.Loopback, options.FallbackPort);
                        await socket.ConnectAsync(target, cancellationToken);

                        return new NetworkStream(socket, ownsSocket: true);
                    }
                    catch
                    {
                        socket.Dispose();
                        throw;
                    }
                }
            };

            using var client = new HttpClient(handler)
            {
                BaseAddress = new Uri(unix ? "http://localhost" : $"http://localhost:{options.FallbackPort}"),
                Timeout = TimeSpan.FromSeconds(30)
            };

            using var request = new HttpRequestMessage(call.Method, call.Route);
            request.Headers.Add("X-Guild-Control", token);

            if (call.Body is not null)
            {
                request.Content = JsonContent.Create(call.Body, options: new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower });
            }

            using var response = await client.SendAsync(request);
            var text = await response.Content.ReadAsStringAsync();

            if (text.Length > 0)
            {
                (response.IsSuccessStatusCode ? Console.Out : Console.Error).WriteLine(text);
            }
            else if (response.IsSuccessStatusCode)
            {
                Console.WriteLine("OK");
            }

            return response.IsSuccessStatusCode ? 0 : 1;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or HttpRequestException or OperationCanceledException or SocketException)
        {
            Console.Error.WriteLine($"Local control connection failed ({error.GetType().Name}). Is the server running as this user with the same control directory?");
            return 1;
        }
    }

    // Limits are checked by the server.
    private static bool TryChannelOptions(string name, string[] flags, out CreateChannelRequest request)
    {
        string? topic = null;
        int? slowmode = null;
        bool voice = false;
        request = new CreateChannelRequest(name, null, null);

        for (int index = 0; index < flags.Length; index++)
        {
            switch (flags[index])
            {
                case "--voice" when !voice:
                    voice = true;
                    break;
                case "--topic" when topic is null && index + 1 < flags.Length:
                    topic = flags[++index];
                    break;
                case "--slowmode" when slowmode is null && index + 1 < flags.Length &&
                    int.TryParse(flags[index + 1], NumberStyles.None, CultureInfo.InvariantCulture, out var seconds):
                    slowmode = seconds;
                    index++;
                    break;
                default:
                    return false;
            }
        }

        request = new CreateChannelRequest(name, topic, slowmode, voice ? ChannelTypes.Voice : null);
        return true;
    }

    // Same flags as the ID server's ctl. Uses: 1–1000, default 1; days: 1–30, default 7 (checked by the server).
    private static bool TryInviteOptions(string[] flags, out CreateInviteRequest request)
    {
        int uses = InviteService.DefaultUses;
        int days = (int)InviteService.DefaultLifetime.TotalDays;
        var seen = new HashSet<string>(StringComparer.Ordinal);
        request = new CreateInviteRequest(null, null);

        if (flags.Length > 4 || flags.Length % 2 != 0)
        {
            return false;
        }

        for (int index = 0; index < flags.Length; index += 2)
        {
            if (!seen.Add(flags[index]) ||
                !int.TryParse(flags[index + 1], NumberStyles.None, CultureInfo.InvariantCulture, out var value))
            {
                return false;
            }

            switch (flags[index])
            {
                case "--uses":
                    uses = value;
                    break;
                case "--expires-in-days" when value <= InviteService.MaxLifetimeDays:
                    days = value;
                    break;
                default:
                    return false;
            }
        }

        request = new CreateInviteRequest(uses, days * 24 * 3600);
        return true;
    }
}
