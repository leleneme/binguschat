// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "error_text.hpp"

#include <QHash>

namespace binguschat::ui {

namespace {

    using Texts = QHash<QByteArray, const char*>;

    QString text_of(const Texts& texts, const std::string& key)
    {
        auto found = texts.constFind(QByteArray::fromStdString(key));
        return found == texts.constEnd() ? QString { } : qtTrId(*found);
    }

    // The input a server refused, by its name in the request.
    QString field_text(const std::string& field)
    {
        static const Texts TEXTS {
            { "attachment_ids", QT_TRID_NOOP("invalid_field.attachment_ids") },
            { "bio", QT_TRID_NOOP("invalid_field.bio") },
            { "color", QT_TRID_NOOP("invalid_field.color") },
            { "content", QT_TRID_NOOP("invalid_field.content") },
            { "current_password", QT_TRID_NOOP("invalid_field.current_password") },
            { "display_name", QT_TRID_NOOP("invalid_field.display_name") },
            { "email", QT_TRID_NOOP("invalid_field.email") },
            { "expires_in_seconds", QT_TRID_NOOP("invalid_field.expires_in_seconds") },
            { "guild", QT_TRID_NOOP("invalid_field.guild") },
            { "invite", QT_TRID_NOOP("invalid_field.invite") },
            { "login", QT_TRID_NOOP("invalid_field.login") },
            { "max_uses", QT_TRID_NOOP("invalid_field.max_uses") },
            { "name", QT_TRID_NOOP("invalid_field.name") },
            { "new_password", QT_TRID_NOOP("invalid_field.new_password") },
            { "password", QT_TRID_NOOP("invalid_field.password") },
            { "reason", QT_TRID_NOOP("invalid_field.reason") },
            { "role_ids", QT_TRID_NOOP("invalid_field.role_ids") },
            { "slowmode_seconds", QT_TRID_NOOP("invalid_field.slowmode_seconds") },
            { "topic", QT_TRID_NOOP("invalid_field.topic") },
            { "username", QT_TRID_NOOP("invalid_field.username") },
        };

        return text_of(TEXTS, field);
    }

} // namespace

QString error_text(const std::string& code)
{
    static const Texts TEXTS {
        { "animated_image", QT_TRID_NOOP("error.animated_image") },
        { "attachment_not_found", QT_TRID_NOOP("error.attachment_not_found") },
        { "attachment_too_large", QT_TRID_NOOP("error.attachment_too_large") },
        { "audit_entry_not_found", QT_TRID_NOOP("error.audit_entry_not_found") },
        { "ban_not_found", QT_TRID_NOOP("error.ban_not_found") },
        { "busy", QT_TRID_NOOP("error.busy") },
        { "cancelled", QT_TRID_NOOP("error.cancelled") },
        { "cannot_grant_permission", QT_TRID_NOOP("error.cannot_grant_permission") },
        { "channel_not_found", QT_TRID_NOOP("error.channel_not_found") },
        { "could not connect", QT_TRID_NOOP("error.could_not_connect") },
        { "could not resolve host", QT_TRID_NOOP("error.could_not_connect") },
        { "email_conflict", QT_TRID_NOOP("error.email_conflict") },
        { "email_rate_limited", QT_TRID_NOOP("error.email_rate_limited") },
        { "email_unavailable", QT_TRID_NOOP("error.email_unavailable") },
        { "email_verification_required", QT_TRID_NOOP("error.email_verification_required") },
        { "emoji_name_taken", QT_TRID_NOOP("error.emoji_name_taken") },
        { "emoji_not_found", QT_TRID_NOOP("error.emoji_not_found") },
        { "empty_attachment", QT_TRID_NOOP("error.empty_attachment") },
        { "everyone_role_fixed", QT_TRID_NOOP("error.everyone_role_fixed") },
        { "guild_destination_denied", QT_TRID_NOOP("error.guild_destination_denied") },
        { "guild_mismatch", QT_TRID_NOOP("error.guild_mismatch") },
        { "icon_not_found", QT_TRID_NOOP("error.icon_not_found") },
        { "identity_mismatch", QT_TRID_NOOP("error.identity_mismatch") },
        { "identity_revalidation_required", QT_TRID_NOOP("error.identity_revalidation_required") },
        { "image_not_square", QT_TRID_NOOP("error.image_not_square") },
        { "image_too_large", QT_TRID_NOOP("error.image_too_large") },
        { "insecure URL", QT_TRID_NOOP("error.no_secure_connection") },
        { "insufficient_rank", QT_TRID_NOOP("error.insufficient_rank") },
        { "internal_error", QT_TRID_NOOP("error.internal_error") },
        { "invalid request", QT_TRID_NOOP("error.invalid_input") },
        { "invalid_attachments", QT_TRID_NOOP("error.invalid_attachments") },
        { "invalid_challenge", QT_TRID_NOOP("error.invalid_challenge") },
        { "invalid_credentials", QT_TRID_NOOP("error.invalid_credentials") },
        { "invalid_cursor", QT_TRID_NOOP("error.invalid_cursor") },
        { "invalid_emoji", QT_TRID_NOOP("error.invalid_emoji") },
        { "invalid_emoji_name", QT_TRID_NOOP("error.invalid_emoji_name") },
        { "invalid_image", QT_TRID_NOOP("error.invalid_image") },
        { "invalid_input", QT_TRID_NOOP("error.invalid_input") },
        { "invalid_invite", QT_TRID_NOOP("error.invalid_invite") },
        { "invalid_json", QT_TRID_NOOP("error.invalid_json") },
        { "invalid_origin", QT_TRID_NOOP("error.invalid_origin") },
        { "invalid_position", QT_TRID_NOOP("error.invalid_position") },
        { "invalid_proof", QT_TRID_NOOP("error.invalid_proof") },
        { "invalid_reply", QT_TRID_NOOP("error.invalid_reply") },
        { "invalid_roles", QT_TRID_NOOP("error.invalid_roles") },
        { "invalid_search", QT_TRID_NOOP("error.invalid_search") },
        { "invalid_session", QT_TRID_NOOP("error.invalid_session") },
        { "invite_not_found", QT_TRID_NOOP("error.invite_not_found") },
        { "issuer_not_trusted", QT_TRID_NOOP("error.issuer_not_trusted") },
        { "issuer_unavailable", QT_TRID_NOOP("error.issuer_unavailable") },
        { "member_banned", QT_TRID_NOOP("error.member_banned") },
        { "member_not_found", QT_TRID_NOOP("error.member_not_found") },
        { "membership_ended", QT_TRID_NOOP("error.membership_ended") },
        { "membership_required", QT_TRID_NOOP("error.membership_required") },
        { "message_conflict", QT_TRID_NOOP("error.message_conflict") },
        { "message_not_found", QT_TRID_NOOP("error.message_not_found") },
        { "method_not_allowed", QT_TRID_NOOP("error.not_found") },
        { "missing_permission", QT_TRID_NOOP("error.missing_permission") },
        { "network failure", QT_TRID_NOOP("error.could_not_connect") },
        { "no_guild_session", QT_TRID_NOOP("error.no_guild_session") },
        { "not_a_text_channel", QT_TRID_NOOP("error.not_a_text_channel") },
        { "not_a_video", QT_TRID_NOOP("error.not_a_video") },
        { "not_found", QT_TRID_NOOP("error.not_found") },
        { "not_in_voice", QT_TRID_NOOP("error.not_in_voice") },
        { "not_message_author", QT_TRID_NOOP("error.not_message_author") },
        { "not_signed_in", QT_TRID_NOOP("error.not_signed_in") },
        { "owner_cannot_leave", QT_TRID_NOOP("error.owner_cannot_leave") },
        { "participant_not_found", QT_TRID_NOOP("error.participant_not_found") },
        { "rate_limited", QT_TRID_NOOP("error.rate_limited") },
        { "request_too_large", QT_TRID_NOOP("error.request_too_large") },
        { "response too large", QT_TRID_NOOP("error.unexpected_response") },
        { "resync_required", QT_TRID_NOOP("error.resync_required") },
        { "revision_conflict", QT_TRID_NOOP("error.revision_conflict") },
        { "role_not_found", QT_TRID_NOOP("error.role_not_found") },
        { "service_busy", QT_TRID_NOOP("error.service_busy") },
        { "session_not_found", QT_TRID_NOOP("error.session_not_found") },
        { "shut down", QT_TRID_NOOP("error.cancelled") },
        { "signed_out", QT_TRID_NOOP("error.signed_out") },
        { "slowmode", QT_TRID_NOOP("error.slowmode") },
        { "stale_security_generation", QT_TRID_NOOP("error.stale_security_generation") },
        { "system_message", QT_TRID_NOOP("error.system_message") },
        { "timed out", QT_TRID_NOOP("error.timed_out") },
        { "TLS failure", QT_TRID_NOOP("error.no_secure_connection") },
        { "too_many_channels", QT_TRID_NOOP("error.too_many_channels") },
        { "too_many_invites", QT_TRID_NOOP("error.too_many_invites") },
        { "too_many_pending_attachments", QT_TRID_NOOP("error.too_many_pending_attachments") },
        { "too_many_reactions", QT_TRID_NOOP("error.too_many_reactions") },
        { "too_many_roles", QT_TRID_NOOP("error.too_many_roles") },
        { "unexpected_response", QT_TRID_NOOP("error.unexpected_response") },
        { "unsupported_media_type", QT_TRID_NOOP("error.unsupported_media_type") },
        { "upload_rate_limited", QT_TRID_NOOP("error.upload_rate_limited") },
        { "user_not_found", QT_TRID_NOOP("error.user_not_found") },
        { "username_conflict", QT_TRID_NOOP("error.username_conflict") },
        { "username_cooldown", QT_TRID_NOOP("error.username_cooldown") },
        { "validation_failed", QT_TRID_NOOP("error.validation_failed") },
        { "voice_channel_full", QT_TRID_NOOP("error.voice_channel_full") },
        { "voice_unavailable", QT_TRID_NOOP("error.voice_unavailable") },
    };

    return text_of(TEXTS, code);
}

QString error_text(const core::Failure& failure)
{
    QStringList fields;

    for (const auto& field : failure.fields) {
        if (QString text = field_text(field); !text.isEmpty() && !fields.contains(text)) {
            fields.push_back(text);
        }
    }

    if (!fields.isEmpty()) {
        return fields.join(u' ');
    }

    if (QString text = error_text(failure.code); !text.isEmpty()) {
        return text;
    }

    QString message = QString::fromStdString(failure.message.empty() ? failure.code : failure.message);
    return message.endsWith(u'.') ? message : message + u'.';
}

} // namespace binguschat::ui
