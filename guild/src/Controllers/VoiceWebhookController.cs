// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Http;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Voice;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Route("api/v1/voice/webhook")]
public sealed class VoiceWebhookController(
    AppConfig config,
    LiveKitWebhookVerifier verifier,
    VoiceWebhookService webhooks,
    ILogger<VoiceWebhookController> logger) : ControllerBase
{
    private static readonly ApiFailure InvalidSignature = new(401, "invalid_signature", "The webhook signature is missing or invalid");
    private static readonly ApiFailure InvalidBody = new(400, "invalid_json", "Body must match the request format");
    private static readonly ApiFailure NotHandled = new(503, "webhook_not_handled", "The webhook could not be handled; retry it");

    /// <summary>LiveKit's event webhook. Authenticated by LiveKit's signature, not a member session; 404 when voice is off.</summary>
    [HttpPost]
    public async Task<IActionResult> ReceiveAsync(CancellationToken cancellationToken)
    {
        if (!config.Voice.Enabled)
        {
            return NotFound();
        }

        using var buffer = new MemoryStream();
        await Request.Body.CopyToAsync(buffer, cancellationToken);
        byte[] body = buffer.ToArray();

        var now = DateTimeOffset.UtcNow;

        if (verifier.Verify(Request.Headers.Authorization, body, now) is not { } expires)
        {
            return ApiResults.Failure(HttpContext, InvalidSignature);
        }

        LiveKitWebhook? webhook;

        try
        {
            webhook = LiveKitJson.Read<LiveKitWebhook>(System.Text.Encoding.UTF8.GetString(body));
        }
        catch (System.Text.Json.JsonException)
        {
            return ApiResults.Failure(HttpContext, InvalidBody);
        }

        if (webhook is null)
        {
            return ApiResults.Failure(HttpContext, InvalidBody);
        }

        // A copy sent again, as by someone who captured it, was already handled.
        if (!verifier.TryClaim(body, expires, now))
        {
            return NoContent();
        }

        try
        {
            await webhooks.HandleAsync(webhook, cancellationToken);
        }
        catch (OperationCanceledException)
        {
            verifier.Release(body);
            throw;
        }
        catch (Exception error)
        {
            verifier.Release(body);

            // LiveKit retries a webhook that fails.
            logger.LogWarning("Handling the {Event} webhook failed ({Type}); LiveKit retries it", webhook.Event, error.GetType().Name);
            return ApiResults.Failure(HttpContext, NotHandled);
        }

        return NoContent();
    }
}
