// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Text.Json;
using Binguschat.Id.Configuration;
using Binguschat.Id.Models.Requests;

namespace Binguschat.Id.Administration;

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
            case ["users", "list"]:
                method = HttpMethod.Get;
                route = "control/users";
                break;
            case ["users", "list", "--after", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Get;
                route = $"control/users?after={id}";
                break;
            case ["users", "show", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Get;
                route = $"control/users/{id}";
                break;
            case ["users", var action, var id] when action is "suspend" or "unsuspend" && Guid.TryParse(id, out _):
                method = HttpMethod.Post;
                route = $"control/users/{id}/{action}";
                break;
            case ["sessions", "revoke-all", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Post;
                route = $"control/users/{id}/revoke-sessions";
                break;
            case ["invites", "list"]:
                method = HttpMethod.Get;
                route = "control/invites";
                break;
            case ["invites", "list", "--after", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Get;
                route = $"control/invites?after={id}";
                break;
            case ["invites", "revoke", var id] when Guid.TryParse(id, out _):
                method = HttpMethod.Delete;
                route = $"control/invites/{id}";
                break;
            case ["invites", "create", .. var flags] when TryInviteOptions(flags, out var invite):
                method = HttpMethod.Post;
                route = "control/invites";
                body = invite;
                break;
            default:
                Console.Error.WriteLine("Usage: binguschat-id ctl [--config <path>] status | users list [--after <id>] | users show/suspend/unsuspend <id> | sessions revoke-all <id> | invites list [--after <id>] | invites create [--uses <n>] [--expires-in-days <n>] | invites revoke <id>");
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
            request.Headers.Add("X-Id-Control", token);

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

    private static bool TryInviteOptions(string[] flags, out CreateInviteRequest request)
    {
        int uses = 1;
        int days = 7;
        var seen = new HashSet<string>(StringComparer.Ordinal);
        request = new CreateInviteRequest();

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
                case "--expires-in-days":
                    days = value;
                    break;
                default:
                    return false;
            }
        }

        request = new CreateInviteRequest(uses, days);
        return true;
    }
}
