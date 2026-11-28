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

        if (!verifier.Verify(Request.Headers.Authorization, buffer.GetBuffer().AsSpan(0, (int)buffer.Length), DateTimeOffset.UtcNow))
        {
            return ApiResults.Failure(HttpContext, InvalidSignature);
        }

        LiveKitWebhook? webhook;

        try
        {
            webhook = LiveKitJson.Read<LiveKitWebhook>(System.Text.Encoding.UTF8.GetString(buffer.GetBuffer(), 0, (int)buffer.Length));
        }
        catch (System.Text.Json.JsonException)
        {
            return ApiResults.Failure(HttpContext, InvalidBody);
        }

        if (webhook is null)
        {
            return ApiResults.Failure(HttpContext, InvalidBody);
        }

        try
        {
            await webhooks.HandleAsync(webhook, cancellationToken);
        }
        catch (Exception error) when (error is not OperationCanceledException)
        {
            logger.LogWarning("Handling the {Event} webhook failed ({Type}); the voice state is corrected at the next voice check", webhook.Event, error.GetType().Name);
        }

        return NoContent();
    }
}
