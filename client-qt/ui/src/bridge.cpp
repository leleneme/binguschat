// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "bridge.hpp"

#include <binguschat/core/overloaded.hpp>

#include <QElapsedTimer>
#include <QHash>
#include <QMetaObject>
#include <QTimeZone>

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

namespace binguschat::ui {

namespace {

#ifndef NDEBUG
    constexpr qint64 SLOW_DELIVERY_MS = 100;
#endif

    // What a failed sign-in tells the user. Servers' own messages are shown as plain text, and
    // only for errors we have no wording of our own for.
    QString sign_in_message(const core::Failure& failure)
    {
        using core::FailureKind;

        if (failure.code == "client_outdated") {
            return Bridge::tr("Update Binguschat to use this identity provider.");
        }

        if (failure.code == "server_outdated") {
            return Bridge::tr("This identity provider needs an update to work with this version of Binguschat.");
        }

        if (failure.code == "invalid_credentials") {
            return Bridge::tr("Wrong email, username or password.");
        }

        if (failure.code == "invalid_origin") {
            return Bridge::tr("The identity provider's address is not valid.");
        }

        // The core's message names the issuer to sign in with.
        if (failure.code == "issuer_mismatch" && !failure.message.empty()) {
            QString message = QString::fromStdString(failure.message);
            message[0] = message[0].toUpper();

            return Bridge::tr("%1.").arg(message);
        }

        switch (failure.kind) {
        case FailureKind::NETWORK:
            return Bridge::tr("Could not reach the identity provider. Check your connection and its address.");
        case FailureKind::TLS:
            return Bridge::tr("Could not make a secure connection to the identity provider.");
        case FailureKind::TIMEOUT:
            return Bridge::tr("The identity provider took too long to answer. Try again.");
        case FailureKind::PROTOCOL:
            return Bridge::tr("That address does not answer like a Binguschat identity provider.");
        case FailureKind::SERVER:
            if (!failure.message.empty()) {
                return QString::fromStdString(failure.message);
            }

            break;
        default:
            break;
        }

        return Bridge::tr("Could not sign in (%1).").arg(QString::fromStdString(failure.code));
    }

    QString join_message(const core::Failure& failure)
    {
        using core::FailureKind;

        if (failure.code == "client_outdated") {
            return Bridge::tr("Update Binguschat to join this guild.");
        }

        // Joining also asks the identity provider.
        if (failure.code == "server_outdated") {
            return Bridge::tr("The guild or your identity provider needs an update to work with this version of Binguschat.");
        }

        if (failure.code == "invalid_origin") {
            return Bridge::tr("That is not a valid guild address.");
        }

        if (failure.code == "invalid_invite" || failure.code == "invite_not_found") {
            return Bridge::tr("The invite is not valid, or it expired.");
        }

        if (failure.code == "membership_required" || failure.code == "invite_only") {
            return Bridge::tr("This guild needs an invite.");
        }

        if (failure.code == "member_banned") {
            return Bridge::tr("You are banned from this guild.");
        }

        if (failure.code == "email_verification_required") {
            return Bridge::tr("Verify your email with your identity provider before joining guilds.");
        }

        if (failure.code == "guild_destination_denied") {
            return Bridge::tr("Your identity provider does not allow joining this guild.");
        }

        if (failure.code == "issuer_not_trusted") {
            return Bridge::tr("This guild does not accept accounts from your identity provider.");
        }

        switch (failure.kind) {
        case FailureKind::NOT_SIGNED_IN:
            return Bridge::tr("Sign in before joining a guild.");
        case FailureKind::DECLINED:
            return Bridge::tr("Joining was cancelled.");
        case FailureKind::NETWORK:
            return Bridge::tr("Could not reach the guild. Check your connection and its address.");
        case FailureKind::TLS:
            return Bridge::tr("Could not make a secure connection to the guild.");
        case FailureKind::TIMEOUT:
            return Bridge::tr("The guild took too long to answer. Try again.");
        case FailureKind::PROTOCOL:
            return Bridge::tr("That address does not answer like a Binguschat guild.");
        case FailureKind::SERVER:
            if (!failure.message.empty()) {
                return QString::fromStdString(failure.message);
            }

            break;
        default:
            break;
        }

        return Bridge::tr("Could not join (%1).").arg(QString::fromStdString(failure.code));
    }

    // Loads and lost sessions: short, for a status line.
    QString guild_failure_message(const core::Failure& failure)
    {
        using core::FailureKind;

        switch (failure.kind) {
        case FailureKind::NETWORK:
        case FailureKind::TIMEOUT:
            return Bridge::tr("The guild could not be reached.");
        case FailureKind::TLS:
            return Bridge::tr("No secure connection to the guild.");
        case FailureKind::EXPIRED:
            return Bridge::tr("The session expired.");
        default:
            break;
        }

        if (failure.code == "client_outdated") {
            return Bridge::tr("Update Binguschat to use this guild.");
        }

        if (failure.code == "server_outdated") {
            return Bridge::tr("This guild's server needs an update.");
        }

        if (failure.code == "member_banned") {
            return Bridge::tr("You were banned.");
        }

        if (!failure.message.empty()) {
            return QString::fromStdString(failure.message);
        }

        return QString::fromStdString(failure.code);
    }

    QString action_message(const core::Failure& failure)
    {
        if (failure.code == "missing_permission") {
            return Bridge::tr("You do not have permission to do that.");
        }

        if (failure.code == "message_not_found") {
            return Bridge::tr("The message no longer exists.");
        }

        if (failure.code == "revision_conflict") {
            return Bridge::tr("The message changed meanwhile. Try again.");
        }

        if (failure.code == "not_message_author") {
            return Bridge::tr("Only its author can edit a message.");
        }

        return guild_failure_message(failure);
    }

    QString search_message(const core::Failure& failure)
    {
        if (failure.code == "invalid_search") {
            return Bridge::tr("That search is not valid.");
        }

        return guild_failure_message(failure);
    }

    QString leave_message(const core::Failure& failure)
    {
        if (failure.code == "owner_cannot_leave") {
            return Bridge::tr("You own this guild. Transfer ownership before leaving.");
        }

        return guild_failure_message(failure);
    }

    QString signed_out_message(const core::Failure& failure, bool requested)
    {
        if (failure.code == "account_deleted") {
            return Bridge::tr("Your account was deleted.");
        }

        if (failure.code == "signed_out_everywhere") {
            return Bridge::tr("You signed out on every device.");
        }

        // The user's own choice needs no explanation.
        if (requested) {
            return { };
        }

        if (failure.code == "password_changed") {
            return Bridge::tr("Your password was changed. Sign in with the new one.");
        }

        if (failure.kind == core::FailureKind::EXPIRED) {
            return Bridge::tr("Your session expired. Sign in again.");
        }

        return Bridge::tr("You were signed out. Sign in again.");
    }

    // Account settings: what went wrong, in the settings' own words.
    QString account_message(const core::Failure& failure)
    {
        static const QHash<QString, const char*> MESSAGES = {
            { QStringLiteral("client_outdated"), QT_TRANSLATE_NOOP("Bridge", "Update Binguschat to use this ID server.") },
            { QStringLiteral("server_outdated"), QT_TRANSLATE_NOOP("Bridge", "This ID server needs an update.") },
            { QStringLiteral("invalid_credentials"), QT_TRANSLATE_NOOP("Bridge", "The password is not right.") },
            { QStringLiteral("username_conflict"), QT_TRANSLATE_NOOP("Bridge", "That username is not available.") },
            { QStringLiteral("username_cooldown"), QT_TRANSLATE_NOOP("Bridge", "Your username can change only once every 30 days.") },
            { QStringLiteral("email_conflict"), QT_TRANSLATE_NOOP("Bridge", "That email address cannot be used.") },
            { QStringLiteral("email_rate_limited"), QT_TRANSLATE_NOOP("Bridge", "Too many emails were sent to this account. Try again later.") },
            { QStringLiteral("image_not_square"), QT_TRANSLATE_NOOP("Bridge", "The picture must be square.") },
            { QStringLiteral("image_too_large"), QT_TRANSLATE_NOOP("Bridge", "The picture can have at most 16 megapixels.") },
            { QStringLiteral("request_too_large"), QT_TRANSLATE_NOOP("Bridge", "The picture can be at most 5 MiB.") },
            { QStringLiteral("animated_image"), QT_TRANSLATE_NOOP("Bridge", "Animated pictures are not supported.") },
            { QStringLiteral("invalid_image"), QT_TRANSLATE_NOOP("Bridge", "That file is not a picture the ID server can read.") },
            { QStringLiteral("unsupported_media_type"), QT_TRANSLATE_NOOP("Bridge", "Use a PNG, JPEG or WebP picture.") },
            { QStringLiteral("invalid_session"), QT_TRANSLATE_NOOP("Bridge", "Your session ended. Sign in again.") },
            { QStringLiteral("not_signed_in"), QT_TRANSLATE_NOOP("Bridge", "You are not signed in.") },
        };

        if (auto found = MESSAGES.constFind(QString::fromStdString(failure.code)); found != MESSAGES.constEnd()) {
            return Bridge::tr(*found);
        }

        // Validation: "display_name must contain …" reads as "Display name must contain …".
        if (failure.code == "validation_failed" && !failure.message.empty()) {
            QString message = QString::fromStdString(failure.message).replace(u'_', u' ');
            message[0] = message[0].toUpper();
            return message.endsWith(u'.') ? message : message + u'.';
        }

        switch (failure.kind) {
        case core::FailureKind::NETWORK:
        case core::FailureKind::TIMEOUT:
            return Bridge::tr("The ID server could not be reached.");
        case core::FailureKind::TLS:
            return Bridge::tr("No secure connection to the ID server.");
        default:
            break;
        }

        return failure.message.empty() ? QString::fromStdString(failure.code) : QString::fromStdString(failure.message);
    }

    IncomingMessage incoming(const core::Message& message)
    {
        IncomingMessage result {
            .id = QString::fromStdString(message.id),
            .channel_id = QString::fromStdString(message.channel_id),
            .author_member_id = QString::fromStdString(message.author_member_id),
            .content = QString::fromStdString(message.content.value_or("")),
            .mentions = { },
            .attachments = { },
        };

        for (const auto& mention : message.mentions) {
            result.mentions.push_back(QString::fromStdString(mention));
        }

        for (const auto& attachment : message.attachments) {
            result.attachments.push_back(QString::fromStdString(attachment.filename));
        }

        if (core::is_system(message)) {
            result.system_kind = QString::fromStdString(message.kind);
            result.content = message.reply_to ? QString::fromStdString(message.reply_to->excerpt.value_or("")) : QString { };
        }

        return result;
    }

    QDateTime from_wall(core::WallTime time)
    {
        return QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count(), QTimeZone::UTC);
    }

    FoundMessage found(const core::Message& message)
    {
        QStringList attachments;

        for (const auto& attachment : message.attachments) {
            attachments.push_back(QString::fromStdString(attachment.filename));
        }

        return { .id = QString::fromStdString(message.id),
            .channel_id = QString::fromStdString(message.channel_id),
            .author_id = QString::fromStdString(message.author_member_id),
            .content = QString::fromStdString(message.content.value_or("")),
            .at = from_wall(message.created_at),
            .cursor = QString::fromStdString(message.cursor),
            .attachments = attachments };
    }

    PinnedMessage pinned(const core::Pin& pin)
    {
        return { .message = found(pin.message),
            .cursor = QString::fromStdString(pin.cursor),
            .pinned_by = QString::fromStdString(pin.pinned_by_member_id),
            .pinned_at = from_wall(pin.pinned_at) };
    }

    AccountInfo account_info(const core::Account& account)
    {
        return AccountInfo {
            .id = QString::fromStdString(account.id),
            .issuer = QString::fromStdString(account.issuer),
            .username = QString::fromStdString(account.username),
            .display_name = QString::fromStdString(account.display_name),
            .bio = QString::fromStdString(account.bio),
            .email = QString::fromStdString(account.email),
            .email_verified = account.email_verified,
            .activation_pending = account.activation_pending,
            .profile_version = account.profile_version,
            .avatar_file = account.avatar_file ? QString::fromStdU16String(account.avatar_file->generic_u16string()) : QString { },
        };
    }

} // namespace

Bridge::Bridge(core::Config config, QObject* parent)
    : QObject { parent }
    , gif_search_supported_ { !config.klipy.key.empty() }
{
    if (config.cache_directory) {
        pasted_directory_ = QString::fromStdU16String((*config.cache_directory / "pasted").u16string());
    }

    if (config.database_path) {
        saved_gifs_directory_ = QString::fromStdU16String((config.database_path->parent_path() / "gifs").u16string());
    }

    // Called on a core thread: only queue a drain on this object's (the UI) thread.
    core_ = std::make_unique<core::Core>(config, [this] {
        QMetaObject::invokeMethod(this, &Bridge::drain, Qt::QueuedConnection);
    });
}

QString AccountInfo::name() const
{
    return display_name.isEmpty() ? username : display_name;
}

QString PublicProfileInfo::name() const
{
    return display_name.isEmpty() ? username : display_name;
}

Bridge::~Bridge()
{
    // Stop the core's threads before this object goes away, so no wake can target it afterwards.
    core_.reset();
}

quint64 Bridge::ping(const QString& text)
{
    return submit(core::Ping { core_->next_request_id(), text.toStdString() });
}

quint64 Bridge::sign_in(const QString& issuer, const QString& login, const QString& password)
{
    return submit(core::SignIn { core_->next_request_id(), issuer.toStdString(), login.toStdString(), password.toStdString() });
}

quint64 Bridge::join_guild(const QString& origin, const QString& invite)
{
    std::optional<std::string> code;

    if (!invite.trimmed().isEmpty()) {
        code = invite.trimmed().toStdString();
    }

    return submit(core::JoinGuild { core_->next_request_id(), origin.trimmed().toStdString(), std::move(code) });
}

void Bridge::answer_origin_change(quint64 request, bool accept)
{
    submit(core::AnswerOriginChange { core::RequestId { request }, accept });
}

void Bridge::view_guild(const QString& origin)
{
    submit(core::ViewGuild { core_->next_request_id(), origin.toStdString() });
}

void Bridge::refresh_guild(const QString& origin)
{
    submit(core::RefreshGuild { core_->next_request_id(), origin.toStdString() });
}

void Bridge::refresh_account()
{
    submit(core::RefreshAccount { core_->next_request_id() });
}

void Bridge::save_setting(const QString& key, const QString& value)
{
    submit(core::SetSetting { core_->next_request_id(), core::Setting { key.toStdString(), value.toStdString() } });
}

quint64 Bridge::open_channel(quint64 view, const QString& origin, const QString& channel_id)
{
    return submit(core::OpenChannel { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), view });
}

void Bridge::close_channel(quint64 view, const QString& origin, const QString& channel_id)
{
    submit(core::CloseChannel { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), view });
}

quint64 Bridge::load_older_messages(quint64 view, const QString& origin, const QString& channel_id)
{
    return submit(core::LoadOlderMessages { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), view });
}

quint64 Bridge::load_newer_messages(quint64 view, const QString& origin, const QString& channel_id)
{
    return submit(core::LoadNewerMessages { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), view });
}

quint64 Bridge::load_messages_around(quint64 view, const QString& origin, const QString& channel_id, const QString& cursor)
{
    return submit(core::LoadMessagesAround { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), view, cursor.toStdString() });
}

void Bridge::retry_message(const QString& client_message_id)
{
    submit(core::RetryMessage { core_->next_request_id(), client_message_id.toStdString() });
}

void Bridge::discard_message(const QString& client_message_id)
{
    submit(core::DiscardMessage { core_->next_request_id(), client_message_id.toStdString() });
}

quint64 Bridge::send_message(const QString& origin, const QString& channel_id, const QString& content, const QStringList& files,
    const QString& reply_to)
{
    std::vector<std::filesystem::path> paths;

    for (const QString& file : files) {
        paths.emplace_back(file.toStdU16String());
    }

    std::optional<std::string> reply_to_id = reply_to.isEmpty() ? std::nullopt : std::optional { reply_to.toStdString() };

    return submit(core::SendMessage { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), content.toStdString(), std::move(paths),
        std::move(reply_to_id) });
}

quint64 Bridge::edit_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& content, int expected_revision)
{
    return submit(core::EditMessage { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), message_id.toStdString(), content.toStdString(), expected_revision });
}

void Bridge::save_draft(const QString& origin, const QString& channel_id, const QString& content)
{
    core::Draft draft { origin.toStdString(), channel_id.toStdString(), content.toStdString() };
    submit(core::SaveDraft { core_->next_request_id(), std::move(draft) });
}

quint64 Bridge::delete_message(const QString& origin, const QString& channel_id, const QString& message_id)
{
    return submit(core::DeleteMessage { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), message_id.toStdString() });
}

quint64 Bridge::react(const QString& origin, const QString& channel_id, const QString& message_id, const QString& emoji, bool add)
{
    return submit(core::ReactToMessage { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), message_id.toStdString(),
        emoji.toStdString(), add });
}

quint64 Bridge::pin_message(const QString& origin, const QString& channel_id, const QString& message_id, bool pin)
{
    return submit(core::PinMessage { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(), message_id.toStdString(), pin });
}

quint64 Bridge::list_pins(const QString& origin, const QString& channel_id, const QString& before)
{
    return submit(core::ListPins { core_->next_request_id(), origin.toStdString(), channel_id.toStdString(),
        before.isEmpty() ? std::nullopt : std::optional { before.toStdString() } });
}

quint64 Bridge::fetch_attachment(const QString& origin, const QString& attachment_id, const QString& hash)
{
    return submit(core::FetchAttachment { core_->next_request_id(), origin.toStdString(), attachment_id.toStdString(),
        hash.isEmpty() ? std::nullopt : std::optional { hash.toStdString() } });
}

quint64 Bridge::fetch_linked_image(const QString& url)
{
    return submit(core::FetchLinkedImage { core_->next_request_id(), url.toStdString() });
}

QString Bridge::cached_avatar(const QString& issuer, const QString& url) const
{
    auto path = core_->cached_avatar(issuer.toStdString(), url.toStdString());
    return path ? QString::fromStdU16String(path->generic_u16string()) : QString { };
}

quint64 Bridge::fetch_avatar(const QString& issuer, const QString& url)
{
    return submit(core::FetchAvatar { core_->next_request_id(), issuer.toStdString(), url.toStdString() });
}

QString Bridge::cached_guild_icon(const QString& origin, const QString& hash) const
{
    auto path = core_->cached_guild_icon(origin.toStdString(), hash.toStdString());
    return path ? QString::fromStdU16String(path->generic_u16string()) : QString { };
}

quint64 Bridge::fetch_guild_icon(const QString& origin, const QString& hash)
{
    return submit(core::FetchGuildIcon { core_->next_request_id(), origin.toStdString(), hash.toStdString() });
}

QString Bridge::cached_guild_emoji(const QString& origin, const QString& hash) const
{
    auto path = core_->cached_guild_emoji(origin.toStdString(), hash.toStdString());
    return path ? QString::fromStdU16String(path->generic_u16string()) : QString { };
}

quint64 Bridge::fetch_guild_emoji(const QString& origin, const QString& hash)
{
    return submit(core::FetchGuildEmoji { core_->next_request_id(), origin.toStdString(), hash.toStdString() });
}

quint64 Bridge::fetch_profile(const QString& issuer, const QString& subject)
{
    return submit(core::FetchProfile { core_->next_request_id(), issuer.toStdString(), subject.toStdString() });
}

void Bridge::sign_out()
{
    submit(core::SignOut { core_->next_request_id() });
}

quint64 Bridge::update_profile(const std::optional<QString>& display_name, const std::optional<QString>& bio)
{
    auto to_std = [](const std::optional<QString>& value) { return value ? std::optional { value->toStdString() } : std::nullopt; };
    return submit(core::UpdateProfile { core_->next_request_id(), to_std(display_name), to_std(bio) });
}

quint64 Bridge::set_avatar(const QByteArray& image, const QString& content_type)
{
    return submit(core::SetAvatar { core_->next_request_id(), image.toStdString(), content_type.toStdString() });
}

quint64 Bridge::remove_avatar()
{
    return submit(core::RemoveAvatar { core_->next_request_id() });
}

quint64 Bridge::change_username(const QString& username, const QString& password)
{
    return submit(core::ChangeUsername { core_->next_request_id(), username.toStdString(), password.toStdString() });
}

quint64 Bridge::change_email(const QString& email, const QString& password)
{
    return submit(core::ChangeEmail { core_->next_request_id(), email.toStdString(), password.toStdString() });
}

quint64 Bridge::change_password(const QString& current_password, const QString& new_password)
{
    return submit(core::ChangePassword { core_->next_request_id(), current_password.toStdString(), new_password.toStdString() });
}

quint64 Bridge::regenerate_recovery_code(const QString& password)
{
    return submit(core::RegenerateRecoveryCode { core_->next_request_id(), password.toStdString() });
}

quint64 Bridge::list_sessions()
{
    return submit(core::ListIdSessions { core_->next_request_id() });
}

quint64 Bridge::revoke_session(const QString& session_id)
{
    return submit(core::RevokeIdSession { core_->next_request_id(), session_id.toStdString() });
}

quint64 Bridge::sign_out_everywhere(const QString& password)
{
    return submit(core::SignOutEverywhere { core_->next_request_id(), password.toStdString() });
}

quint64 Bridge::delete_account(const QString& password)
{
    return submit(core::DeleteAccount { core_->next_request_id(), password.toStdString() });
}

quint64 Bridge::submit(core::Command command)
{
    quint64 request = std::visit([](const auto& value) { return value.request.value; }, command);
    return core_->submit(std::move(command)) ? request : 0;
}

QString Bridge::saved_gifs_directory() const
{
    return saved_gifs_directory_;
}

QString Bridge::pasted_directory() const
{
    return pasted_directory_;
}

quint64 Bridge::manage_guild(const QString& origin, core::GuildAction action)
{
    return submit(core::ManageGuild { core_->next_request_id(), origin.toStdString(), std::move(action) });
}

quint64 Bridge::leave_guild(const QString& origin)
{
    return submit(core::LeaveGuild { core_->next_request_id(), origin.toStdString() });
}

quint64 Bridge::search_messages(const QString& origin, const QString& text, const QStringList& author_ids, const QStringList& channel_ids,
    const QStringList& mentions, std::optional<core::SearchHas> has, const QString& before)
{
    auto ids = [](const QStringList& list) {
        std::vector<std::string> converted;

        for (const QString& id : list) {
            converted.push_back(id.toStdString());
        }

        return converted;
    };

    return submit(core::SearchMessages {
        .request = core_->next_request_id(),
        .origin = origin.toStdString(),
        .text = text.toStdString(),
        .author_ids = ids(author_ids),
        .channel_ids = ids(channel_ids),
        .mentions = ids(mentions),
        .has = has,
        .from = std::nullopt,
        .until = std::nullopt,
        .before = before.isEmpty() ? std::nullopt : std::optional { before.toStdString() },
    });
}

quint64 Bridge::search_gifs(const QString& text, int page)
{
    return submit(core::SearchGifs { core_->next_request_id(), text.toStdString(), page });
}

quint64 Bridge::fetch_gif(const QString& url)
{
    return submit(core::FetchGif { core_->next_request_id(), url.toStdString() });
}

void Bridge::join_voice(const QString& origin, const QString& channel_id)
{
    submit(core::JoinVoice { core_->next_request_id(), origin.toStdString(), channel_id.toStdString() });
}

void Bridge::leave_voice()
{
    submit(core::LeaveVoice { core_->next_request_id() });
}

void Bridge::set_voice_muted(bool muted)
{
    submit(core::SetVoiceMuted { core_->next_request_id(), muted });
}

void Bridge::set_voice_deafened(bool deafened)
{
    submit(core::SetVoiceDeafened { core_->next_request_id(), deafened });
}

quint64 Bridge::set_video(core::VideoSource source, std::optional<core::VideoOptions> video, std::optional<core::ScreenAudio> audio)
{
    return submit(core::SetVideo { .request = core_->next_request_id(), .source = source, .video = video, .audio = std::move(audio) });
}

std::shared_ptr<core::VideoInput> Bridge::camera_input() const
{
    return core_->camera_input();
}

void Bridge::watch_shareable_apps(bool watching)
{
    submit(core::WatchShareableApps { core_->next_request_id(), watching });
}

void Bridge::set_voice_processing(core::NoiseSuppression suppression, bool automatic_sensitivity, float sensitivity_db)
{
    submit(core::SetVoiceProcessing { core_->next_request_id(), suppression, automatic_sensitivity, sensitivity_db });
}

void Bridge::set_hardware_encoding(bool enabled)
{
    submit(core::SetHardwareEncoding { core_->next_request_id(), enabled });
}

quint64 Bridge::check_microphone(core::MicrophoneCheck mode)
{
    return submit(core::CheckMicrophone { core_->next_request_id(), mode });
}

std::shared_ptr<core::VideoInput> Bridge::screen_input() const
{
    return core_->screen_input();
}

void Bridge::watch_video(quint64 view, const QString& member_id, core::VideoSource source, core::VideoQuality quality)
{
    submit(core::WatchVideo { core_->next_request_id(), view, member_id.toStdString(), source, quality });
}

void Bridge::unwatch_video(quint64 view, const QString& member_id, core::VideoSource source)
{
    submit(core::UnwatchVideo { core_->next_request_id(), view, member_id.toStdString(), source });
}

void Bridge::set_screen_volume(const QString& member_id, float volume)
{
    submit(core::SetScreenVolume { core_->next_request_id(), member_id.toStdString(), volume });
}

QString Bridge::member_volume_key(const QString& issuer, const QString& subject)
{
    return issuer + QLatin1Char('\n') + subject;
}

void Bridge::set_member_volume(const QString& issuer, const QString& subject, int percent)
{
    submit(core::SetMemberVolume { core_->next_request_id(), issuer.toStdString(), subject.toStdString(), percent });
}

std::shared_ptr<core::MediaStream> Bridge::open_attachment(const QString& origin, const QString& attachment_id) const
{
    return core_->open_attachment(origin.toStdString(), attachment_id.toStdString());
}

std::shared_ptr<core::MediaStream> Bridge::open_linked_video(const QString& url) const
{
    return core_->open_linked_video(url.toStdString());
}

std::shared_ptr<core::VideoFeed> Bridge::video_feed(const QString& member_id, core::VideoSource source) const
{
    return core_->video_feed(member_id.toStdString(), source);
}

void Bridge::set_presence(core::PresenceStatus status)
{
    submit(core::SetPresence { core_->next_request_id(), status });
}

void Bridge::send_typing(const QString& origin, const QString& channel_id)
{
    submit(core::SendTyping { core_->next_request_id(), origin.toStdString(), channel_id.toStdString() });
}

quint64 Bridge::list_audio_devices(core::AudioKind kind)
{
    return submit(core::ListAudioDevices { core_->next_request_id(), kind });
}

quint64 Bridge::select_audio_device(core::AudioKind kind, const QString& name)
{
    return submit(core::SelectAudioDevice { core_->next_request_id(), kind, name.toStdString() });
}

void Bridge::set_debug_recording(bool recording)
{
    core_->set_debug_recording(recording);
}

std::vector<DebugRecord> Bridge::debug_records(quint64 after) const
{
    std::vector<DebugRecord> records;

    for (auto& entry : core_->debug_entries(after)) {
        DebugRecord record {
            .id = entry.id,
            .at = QDateTime::fromMSecsSinceEpoch(entry.at.time_since_epoch().count(), QTimeZone::UTC),
            .network = entry.channel == core::DebugChannel::NETWORK,
            .sent = entry.direction == core::DebugDirection::SENT,
            .kind = QString::fromStdString(entry.kind),
            .summary = QString::fromStdString(entry.summary),
            .answers = entry.answers,
            .metadata = { },
            .raw = QString::fromStdString(entry.raw),
        };

        for (const auto& field : entry.metadata) {
            record.metadata.push_back({ QString::fromStdString(field.name), QString::fromStdString(field.value) });
        }

        records.push_back(std::move(record));
    }

    return records;
}

void Bridge::drain()
{
    std::vector<core::Event> events = core_->drain();

    if (delivering_) {
        std::ranges::move(events, std::back_inserter(undelivered_));
        return;
    }

    delivering_ = true;

    for (core::Event& event : events) {
        deliver_timed(event);
    }

    while (!undelivered_.empty()) {
        core::Event event = std::move(undelivered_.front());
        undelivered_.pop_front();
        deliver_timed(event);
    }

    delivering_ = false;
}

void Bridge::deliver_timed(core::Event& event)
{
#ifndef NDEBUG
    QElapsedTimer timer;
    timer.start();
    deliver(event);

    // A slot that runs a nested event loop holds every later event back until it returns.
    if (timer.elapsed() > SLOW_DELIVERY_MS) {
        qWarning("Delivering an event took %lld ms: a slot may be running a nested event loop", timer.elapsed());
    }
#else
    deliver(event);
#endif
}

void Bridge::deliver(core::Event& event)
{
    std::visit(core::Overloaded {
                   [this](core::Pong& pong) {
                       emit this->pong(pong.request.value, QString::fromStdString(pong.text), pong.handled);
                   },
                   [this](core::EventsDropped& dropped) { emit events_dropped(dropped.count); },
                   [this](core::Restored& restored) {
                       const auto& account = restored.account;

                       // The account first, so whoever shows the client already knows it.
                       if (account) {
                           emit account_changed(account_info(*account));
                       }

                       emit this->restored(account.has_value(), account ? QString::fromStdString(account->username) : QString { },
                           account ? QString::fromStdString(account->display_name) : QString { });

                       QHash<QString, QString> settings;

                       for (const auto& setting : restored.settings) {
                           settings.insert(QString::fromStdString(setting.key), QString::fromStdString(setting.value));
                       }

                       emit settings_restored(settings);

                       QHash<QString, int> volumes;

                       for (const auto& volume : restored.member_volumes) {
                           volumes.insert(member_volume_key(QString::fromStdString(volume.issuer), QString::fromStdString(volume.subject)),
                               volume.percent);
                       }

                       emit member_volumes_restored(volumes);

                       for (const auto& draft : restored.drafts) {
                           emit draft_restored(QString::fromStdString(draft.origin), QString::fromStdString(draft.channel_id),
                               QString::fromStdString(draft.content));
                       }

                       for (const auto& guild : restored.guilds) {
                           emit guild_added(QString::fromStdString(guild.origin));
                       }

                       for (auto& state : restored.states) {
                           emit guild_state_changed(QString::fromStdString(state->origin), state);
                       }
                   },
                   [this](core::GuildJoined& joined) {
                       QString origin = QString::fromStdString(joined.guild.origin);
                       emit guild_added(origin);
                       emit guild_joined(joined.request.value, origin);
                   },
                   [this](core::GuildJoinFailed& failed) { emit guild_join_failed(failed.request.value, join_message(failed.failure)); },
                   [this](core::ConfirmOriginChange& change) {
                       emit origin_change_requested(change.request.value, QString::fromStdString(change.from), QString::fromStdString(change.to));
                   },
                   [this](core::GuildStateChanged& changed) {
                       emit guild_state_changed(QString::fromStdString(changed.origin), changed.state);
                   },
                   [this](core::GuildLoadFailed& failed) {
                       emit guild_load_failed(QString::fromStdString(failed.origin), guild_failure_message(failed.failure),
                           core::is_outdated(failed.failure));
                   },
                   [this](core::GuildConnectionChanged& changed) {
                       emit guild_connection_changed(QString::fromStdString(changed.origin), changed.connection);
                   },
                   [this](core::GuildSessionLost& lost) {
                       emit guild_session_lost(QString::fromStdString(lost.origin), guild_failure_message(lost.reason));
                   },
                   [this](core::GuildActivity& activity) {
                       QString origin = QString::fromStdString(activity.origin);
                       ChannelCounts channels;

                       for (const auto& channel : activity.channels) {
                           channels.push_back({ QString::fromStdString(channel.channel_id), channel.messages });
                       }

                       // The guild counts members' messages only; a system entry that concerns the user counts too.
                       for (const auto& notice : activity.notices) {
                           if (notice.type != "message.created" || !notice.message || !core::is_system(*notice.message)) {
                               continue;
                           }

                           QString channel_id = QString::fromStdString(notice.message->channel_id);
                           auto channel = std::ranges::find(channels, channel_id, [](const auto& count) { return count.first; });

                           if (channel == channels.end()) {
                               channels.push_back({ channel_id, 1 });
                           } else {
                               ++channel->second;
                           }
                       }

                       auto mentions = static_cast<int>(std::ranges::count(activity.notices, std::string { "message.created" }, &core::GuildNotice::type));
                       emit guild_activity(origin, channels, mentions);

                       // Counts first, without the mentions among them, which follow and say more.
                       ChannelCounts counted;

                       for (const auto& [channel_id, count] : channels) {
                           auto mentioned = std::ranges::count_if(activity.notices, [&](const core::GuildNotice& notice) {
                               return notice.type == "message.created" && notice.message && notice.channel_id == channel_id.toStdString();
                           });

                           if (count > static_cast<quint64>(mentioned)) {
                               counted.push_back({ channel_id, count - static_cast<quint64>(mentioned) });
                           }
                       }

                       emit messages_counted(origin, counted);

                       for (const auto& notice : activity.notices) {
                           if (notice.type == "message.created" && notice.message) {
                               emit message_received(origin, incoming(*notice.message));
                           }
                       }
                   },
                   [this](core::GuildLiveEvent& live) {
                       QString origin = QString::fromStdString(live.origin);

                       // New messages in an active guild count like polled ones.
                       if (live.event.type == "message.created" && live.event.channel_id) {
                           std::optional<IncomingMessage> message;

                           if (live.event.message) {
                               message = incoming(*live.event.message);
                           }

                           emit live_message_created(origin, QString::fromStdString(*live.event.channel_id), message ? message->author_member_id : QString { },
                               message ? message->mentions : QStringList { }, message && !message->system_kind.isEmpty());

                           if (message) {
                               emit message_received(origin, *message);
                           }
                       }
                   },
                   [this](core::ChannelMessagesChanged& changed) { emit channel_messages_changed(changed.messages); },
                   [this](core::ChannelMessagesFailed& failed) {
                       emit channel_messages_failed(failed.request.value, failed.view, QString::fromStdString(failed.origin), QString::fromStdString(failed.channel_id),
                           guild_failure_message(failed.failure));
                   },
                   [this](core::MessageQueued& queued) { emit message_action_done(queued.request.value); },
                   [this](core::MessageActionDone& done) { emit message_action_done(done.request.value); },
                   [this](core::MessageActionFailed& failed) { emit message_action_failed(failed.request.value, action_message(failed.failure)); },
                   [this](core::AttachmentReady& ready) {
                       emit attachment_ready(ready.request.value, QString::fromStdU16String(ready.path.generic_u16string()));
                   },
                   [this](core::AttachmentFailed& failed) {
                       emit attachment_failed(failed.request.value, guild_failure_message(failed.failure));
                   },
                   [this](core::LinkedImageReady& ready) {
                       emit linked_image_ready(ready.request.value, QString::fromStdU16String(ready.path.generic_u16string()));
                   },
                   [this](core::LinkedImageFailed& failed) { emit linked_image_failed(failed.request.value); },
                   [this](core::StorageFailed& failed) { emit storage_failed(QString::fromStdString(failed.message)); },
                   [this](core::SignedIn& signed_in) {
                       emit account_changed(account_info(signed_in.account));
                       emit this->signed_in(signed_in.request.value, QString::fromStdString(signed_in.account.username),
                           QString::fromStdString(signed_in.account.display_name));
                   },
                   [this](core::AccountUpdated& updated) { emit account_changed(account_info(updated.account)); },
                   [this](core::SignInFailed& failed) { emit sign_in_failed(failed.request.value, sign_in_message(failed.failure)); },
                   [this](core::SignedOut& signed_out) {
                       emit this->signed_out(signed_out_message(signed_out.reason, signed_out.requested), signed_out.requested);
                   },
                   [this](core::AvatarReady& ready) {
                       emit avatar_ready(QString::fromStdString(ready.url), QString::fromStdU16String(ready.path.generic_u16string()));
                   },
                   [](core::AvatarFailed&) { },
                   [this](core::GuildIconReady& ready) {
                       emit guild_icon_ready(QString::fromStdString(ready.origin), QString::fromStdString(ready.hash),
                           QString::fromStdU16String(ready.path.generic_u16string()));
                   },
                   [](core::GuildIconFailed&) { },
                   [this](core::GuildEmojiReady& ready) {
                       emit guild_emoji_ready(QString::fromStdString(ready.origin), QString::fromStdString(ready.hash),
                           QString::fromStdU16String(ready.path.generic_u16string()));
                   },
                   [](core::GuildEmojiFailed&) { },
                   [this](core::ProfileFetched& fetched) {
                       const core::PublicProfile& profile = fetched.profile;

                       emit profile_fetched(fetched.request.value,
                           { .username = QString::fromStdString(profile.username),
                               .display_name = QString::fromStdString(profile.display_name),
                               .bio = QString::fromStdString(profile.bio),
                               .avatar = QString::fromStdString(profile.avatar.value_or("")) });
                   },
                   [this](core::ProfileFetchFailed& failed) {
                       emit profile_failed(failed.request.value, failed.failure.code == "user_not_found");
                   },
                   [this](core::AccountActionDone& done) {
                       emit account_action_done(done.request.value, QString::fromStdString(done.recovery_code.value_or("")),
                           done.verification_email_sent);
                   },
                   [this](core::AccountActionFailed& failed) { emit account_action_failed(failed.request.value, account_message(failed.failure)); },
                   [this](core::IdSessionsListed& listed) {
                       QList<IdSessionRow> sessions;

                       for (const auto& session : listed.sessions) {
                           sessions.push_back({ .id = QString::fromStdString(session.id),
                               .created_at = from_wall(session.created_at),
                               .last_activity_at = from_wall(session.last_activity_at),
                               .expires_at = from_wall(session.expires_at),
                               .current = session.current });
                       }

                       emit sessions_listed(listed.request.value, sessions);
                   },
                   [this](core::GuildActionDone& done) {
                       emit guild_action_done(done.request.value, QString::fromStdString(done.origin), done.result);
                   },
                   [this](core::GuildActionFailed& failed) {
                       emit guild_action_failed(failed.request.value, QString::fromStdString(failed.origin), action_message(failed.failure));
                   },
                   [this](core::GuildLeft& left) { emit guild_left(left.request.value, QString::fromStdString(left.origin)); },
                   [this](core::GuildLeaveFailed& failed) {
                       emit guild_leave_failed(failed.request.value, QString::fromStdString(failed.origin), leave_message(failed.failure));
                   },
                   [this](core::MessagesFound& found) {
                       QList<FoundMessage> messages;

                       for (const auto& message : found.messages) {
                           messages.push_back(ui::found(message));
                       }

                       emit messages_found(found.request.value, QString::fromStdString(found.origin), messages, found.more);
                   },
                   [this](core::GifsFound& found) {
                       QList<GifInfo> gifs;

                       for (const auto& gif : found.gifs) {
                           gifs.push_back({
                               .title = QString::fromStdString(gif.title),
                               .url = QString::fromStdString(gif.url),
                               .preview = QString::fromStdString(gif.preview),
                               .size = { static_cast<int>(gif.width), static_cast<int>(gif.height) },
                           });
                       }

                       emit gifs_found(found.request.value, gifs, found.more);
                   },
                   [this](core::GifSearchFailed& failed) { emit gif_search_failed(failed.request.value, failed.failure.problem); },
                   [this](core::GifReady& ready) { emit gif_ready(QString::fromStdString(ready.url), QByteArray::fromStdString(ready.image)); },
                   [this](core::GifFetchFailed& failed) { emit gif_fetch_failed(QString::fromStdString(failed.url), failed.failure.problem); },
                   [this](core::PinsListed& listed) {
                       QList<PinnedMessage> pins;

                       for (const auto& pin : listed.pins) {
                           pins.push_back(pinned(pin));
                       }

                       emit pins_listed(listed.request.value, QString::fromStdString(listed.origin), QString::fromStdString(listed.channel_id), pins,
                           listed.more);
                   },
                   [this](core::PinsFailed& failed) {
                       emit pins_failed(failed.request.value, QString::fromStdString(failed.origin), QString::fromStdString(failed.channel_id),
                           guild_failure_message(failed.failure));
                   },
                   [this](core::PinsChanged& changed) {
                       QString origin = QString::fromStdString(changed.origin);
                       QString channel_id = QString::fromStdString(changed.channel_id);

                       if (changed.pin) {
                           emit message_pinned(origin, channel_id, pinned(*changed.pin));
                       } else if (changed.edited) {
                           emit pinned_message_edited(origin, channel_id, ui::found(*changed.edited));
                       } else {
                           emit message_unpinned(origin, channel_id, QString::fromStdString(changed.message_id));
                       }
                   },
                   [this](core::MessagesFailed& failed) {
                       emit messages_search_failed(failed.request.value, QString::fromStdString(failed.origin), search_message(failed.failure));
                   },
                   [this](core::VoiceConnectionChanged& changed) {
                       emit voice_connection_changed(QString::fromStdString(changed.origin), QString::fromStdString(changed.channel_id),
                           changed.state, QString::fromStdString(changed.reason));
                   },
                   [this](core::VoiceStatesChanged& changed) {
                       QList<VoiceMemberState> states;
                       states.reserve(static_cast<qsizetype>(changed.states->size()));

                       for (const auto& state : *changed.states) {
                           states.push_back({ .member_id = QString::fromStdString(state.member_id),
                               .channel_id = QString::fromStdString(state.channel_id),
                               .self_mute = state.self_mute,
                               .self_deaf = state.self_deaf,
                               .server_mute = state.server_mute,
                               .camera = state.camera,
                               .screen = state.screen });
                       }

                       emit voice_states_changed(QString::fromStdString(changed.origin), states);
                   },
                   [this](core::TypingChanged& changed) {
                       QStringList ids;

                       for (const auto& id : changed.member_ids) {
                           ids.push_back(QString::fromStdString(id));
                       }

                       emit typing_changed(QString::fromStdString(changed.origin), QString::fromStdString(changed.channel_id), ids);
                   },
                   [this](core::PresencesChanged& changed) {
                       QHash<QString, core::PresenceStatus> presences;

                       for (const auto& presence : *changed.presences) {
                           presences.insert(QString::fromStdString(presence.member_id), presence.status);
                       }

                       emit presences_changed(QString::fromStdString(changed.origin), presences, changed.active);
                   },
                   [this](core::VoiceSpeakers& speakers) {
                       QStringList ids;

                       for (const auto& id : speakers.identities) {
                           ids.push_back(QString::fromStdString(id));
                       }

                       emit voice_speakers_changed(ids);
                   },
                   [this](core::AudioDevicesListed& listed) {
                       QStringList devices;
                       devices.reserve(static_cast<qsizetype>(listed.devices.size()));

                       for (const auto& device : listed.devices) {
                           devices.push_back(QString::fromStdString(device));
                       }

                       emit audio_devices_listed(listed.request.value, listed.kind, devices,
                           listed.current ? QString::fromStdString(*listed.current) : QString { });
                   },
                   [this](core::LocalVideoChanged& changed) { emit local_video_changed(changed.source, changed.state); },
                   [this](core::VideoTracksChanged& changed) {
                       QList<VideoTrackInfo> tracks;
                       tracks.reserve(static_cast<qsizetype>(changed.tracks.size()));

                       for (const auto& track : changed.tracks) {
                           tracks.push_back({ QString::fromStdString(track.member_id), track.source, track.width, track.height, track.muted });
                       }

                       emit video_tracks_changed(QString::fromStdString(changed.origin), QString::fromStdString(changed.channel_id), tracks);
                   },
                   [this](core::ShareableAppsChanged& changed) {
                       QList<ShareableAppInfo> apps;
                       apps.reserve(static_cast<qsizetype>(changed.apps.size()));

                       for (const auto& app : changed.apps) {
                           apps.push_back({ QString::fromStdString(app.key), QString::fromStdString(app.name), QString::fromStdString(app.icon) });
                       }

                       emit shareable_apps_changed(apps);
                   },
                   [this](core::MicrophoneLevel& level) { emit microphone_level(level.level_db, level.open); },
                   [this](core::VoiceFailed& failed) {
                       emit voice_failed(failed.request.value, QString::fromStdString(failed.code), QString::fromStdString(failed.message));
                   },
                   // Sends show through the channel's messages (ChannelMessagesChanged).
                   [](auto&) { },
               },
        event);
}

} // namespace binguschat::ui
