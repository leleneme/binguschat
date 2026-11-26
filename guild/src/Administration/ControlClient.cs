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

        HttpMethod method;
        string route;
        object? body = null;

        switch (args)
        {
            case ["status"]:
                method = HttpMethod.Get;
                route = "control/status";
                break;
            case ["owner", "set", var issuer, var subject] when Guid.TryParse(subject, out var id) && id != Guid.Empty:
                method = HttpMethod.Post;
                route = "control/owner";
                body = new SetOwnerRequest(issuer, id);
                break;
            case ["owner", "set", var issuer, var subject, "--replace"] when Guid.TryParse(subject, out var id) && id != Guid.Empty:
                method = HttpMethod.Post;
                route = "control/owner";
                body = new SetOwnerRequest(issuer, id, Replace: true);
                break;
            case ["membership", "set", var mode] when mode is MembershipModes.Open or MembershipModes.InviteOnly or MembershipModes.Closed:
                method = HttpMethod.Post;
                route = "control/membership";
                body = new SetMembershipRequest(mode);
                break;
            case ["sessions", "revoke", "--member", var member] when Guid.TryParse(member, out var id) && id != Guid.Empty:
                method = HttpMethod.Post;
                route = "control/sessions/revoke";
                body = new RevokeSessionsRequest(id, false);
                break;
            case ["sessions", "revoke", "--all"]:
                method = HttpMethod.Post;
                route = "control/sessions/revoke";
                body = new RevokeSessionsRequest(null, true);
                break;
            case ["channels", "create", var name, .. var flags] when TryChannelOptions(name, flags, out var channel):
                method = HttpMethod.Post;
                route = "control/channels";
                body = channel;
                break;
            case ["channels", "deleted"]:
                method = HttpMethod.Get;
                route = "control/channels/deleted";
                break;
            // Permanent: requires the explicit flag.
            case ["channels", "purge", var channel, "--confirm"] when Guid.TryParse(channel, out var id) && id != Guid.Empty:
                method = HttpMethod.Post;
                route = $"control/channels/{id}/purge";
                break;
            case ["invites", "list"]:
                method = HttpMethod.Get;
                route = "control/invites";
                break;
            case ["invites", "list", "--after", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Get;
                route = $"control/invites?after={id}";
                break;
            case ["invites", "create", .. var flags] when TryInviteOptions(flags, out var invite):
                method = HttpMethod.Post;
                route = "control/invites";
                body = invite;
                break;
            case ["invites", "revoke", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Delete;
                route = $"control/invites/{id}";
                break;
            case ["issuers"]:
                method = HttpMethod.Get;
                route = "control/issuers";
                break;
            case ["diagnostics"]:
                method = HttpMethod.Get;
                route = "control/diagnostics";
                break;
            default:
                Console.Error.WriteLine("""
                    Usage: binguschat-guild ctl [--config <path>] <command>
                      status
                      owner set <issuer> <subject> [--replace]
                      membership set open | invite_only | closed
                      sessions revoke --member <member-id> | --all
                      channels create <name> [--topic <text>] [--slowmode <seconds>]
                      channels deleted
                      channels purge <channel-id> --confirm
                      invites list [--after <invite-id>]
                      invites create [--uses <n>] [--expires-in-days <n>]
                      invites revoke <invite-id>
                      issuers
                      diagnostics
                    """);
                return args is [] or ["--help"] or ["help"] ? 0 : 2;
        }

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
            using var request = new HttpRequestMessage(method, route);
            request.Headers.Add("X-Guild-Control", token);
            if (body is not null)
            {
                request.Content = JsonContent.Create(body, options: new JsonSerializerOptions { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower });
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
        request = new CreateChannelRequest(name, null, null);

        if (flags.Length > 4 || flags.Length % 2 != 0)
        {
            return false;
        }

        for (int index = 0; index < flags.Length; index += 2)
        {
            switch (flags[index])
            {
                case "--topic" when topic is null:
                    topic = flags[index + 1];
                    break;
                case "--slowmode" when slowmode is null &&
                    int.TryParse(flags[index + 1], NumberStyles.None, CultureInfo.InvariantCulture, out var seconds):
                    slowmode = seconds;
                    break;
                default:
                    return false;
            }
        }

        request = new CreateChannelRequest(name, topic, slowmode);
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
                case "--expires-in-days" when value <= 365:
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
