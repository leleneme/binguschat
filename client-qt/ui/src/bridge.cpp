// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"

#include <binguschat/core/overloaded.hpp>

#include <QMetaObject>
#include <QTimeZone>

#include <utility>
#include <variant>

namespace binguschat::ui {

namespace {

    // What a failed sign-in tells the user. Servers' own messages are shown as plain text, and
    // only for errors we have no wording of our own for.
    QString sign_in_message(const core::Failure& failure)
    {
        using core::FailureKind;

        if (failure.code == "invalid_credentials") {
            return Bridge::tr("Wrong email, username or password.");
        }

        if (failure.code == "invalid_origin") {
            return Bridge::tr("The identity provider's address is not valid.");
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

    QString signed_out_message(const core::Failure& failure)
    {
        if (failure.kind == core::FailureKind::EXPIRED) {
            return Bridge::tr("Your session expired. Sign in again.");
        }

        return Bridge::tr("You were signed out. Sign in again.");
    }

} // namespace

Bridge::Bridge(core::Config config, QObject* parent)
    : QObject { parent }
{
    // Called on a core thread: only queue a drain on this object's (the UI) thread.
    core_ = std::make_unique<core::Core>(config, [this] {
        QMetaObject::invokeMethod(this, &Bridge::drain, Qt::QueuedConnection);
    });
}

Bridge::~Bridge()
{
    // Stop the core's threads before this object goes away, so no wake can target it afterwards.
    core_.reset();
}

quint64 Bridge::ping(const QString& text)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::Ping { request, text.toStdString() })) {
        return 0;
    }

    return request.value;
}

quint64 Bridge::sign_in(const QString& issuer, const QString& login, const QString& password)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::SignIn { request, issuer.toStdString(), login.toStdString(), password.toStdString() })) {
        return 0;
    }

    return request.value;
}

quint64 Bridge::join_guild(const QString& origin, const QString& invite)
{
    auto request = core_->next_request_id();
    std::optional<std::string> code;

    if (!invite.trimmed().isEmpty()) {
        code = invite.trimmed().toStdString();
    }

    if (!core_->submit(core::JoinGuild { request, origin.trimmed().toStdString(), std::move(code) })) {
        return 0;
    }

    return request.value;
}

void Bridge::answer_origin_change(quint64 request, bool accept)
{
    static_cast<void>(core_->submit(core::AnswerOriginChange { core::RequestId { request }, accept }));
}

void Bridge::view_guild(const QString& origin)
{
    static_cast<void>(core_->submit(core::ViewGuild { core_->next_request_id(), origin.toStdString() }));
}

void Bridge::refresh_guild(const QString& origin)
{
    static_cast<void>(core_->submit(core::RefreshGuild { core_->next_request_id(), origin.toStdString() }));
}

void Bridge::save_setting(const QString& key, const QString& value)
{
    static_cast<void>(core_->submit(core::SetSetting { core_->next_request_id(), core::Setting { key.toStdString(), value.toStdString() } }));
}

quint64 Bridge::open_channel(const QString& origin, const QString& channel_id)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::OpenChannel { request, origin.toStdString(), channel_id.toStdString() })) {
        return 0;
    }

    return request.value;
}

void Bridge::close_channel(const QString& origin, const QString& channel_id)
{
    static_cast<void>(core_->submit(core::CloseChannel { core_->next_request_id(), origin.toStdString(), channel_id.toStdString() }));
}

quint64 Bridge::load_older_messages(const QString& origin, const QString& channel_id)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::LoadOlderMessages { request, origin.toStdString(), channel_id.toStdString() })) {
        return 0;
    }

    return request.value;
}

void Bridge::retry_message(const QString& client_message_id)
{
    static_cast<void>(core_->submit(core::RetryMessage { core_->next_request_id(), client_message_id.toStdString() }));
}

void Bridge::discard_message(const QString& client_message_id)
{
    static_cast<void>(core_->submit(core::DiscardMessage { core_->next_request_id(), client_message_id.toStdString() }));
}

quint64 Bridge::send_message(const QString& origin, const QString& channel_id, const QString& content, const QStringList& files)
{
    auto request = core_->next_request_id();
    std::vector<std::filesystem::path> paths;

    for (const QString& file : files) {
        paths.emplace_back(file.toStdU16String());
    }

    core::SendMessage command { request, origin.toStdString(), channel_id.toStdString(), content.toStdString(), std::move(paths) };

    if (!core_->submit(std::move(command))) {
        return 0;
    }

    return request.value;
}

quint64 Bridge::edit_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& content, int expected_revision)
{
    auto request = core_->next_request_id();
    core::EditMessage command { request, origin.toStdString(), channel_id.toStdString(), message_id.toStdString(), content.toStdString(), expected_revision };

    if (!core_->submit(std::move(command))) {
        return 0;
    }

    return request.value;
}

void Bridge::save_draft(const QString& origin, const QString& channel_id, const QString& content)
{
    core::Draft draft { origin.toStdString(), channel_id.toStdString(), content.toStdString() };
    static_cast<void>(core_->submit(core::SaveDraft { core_->next_request_id(), std::move(draft) }));
}

quint64 Bridge::delete_message(const QString& origin, const QString& channel_id, const QString& message_id)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::DeleteMessage { request, origin.toStdString(), channel_id.toStdString(), message_id.toStdString() })) {
        return 0;
    }

    return request.value;
}

quint64 Bridge::fetch_attachment(const QString& origin, const QString& attachment_id)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::FetchAttachment { request, origin.toStdString(), attachment_id.toStdString() })) {
        return 0;
    }

    return request.value;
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
    for (auto& event : core_->drain()) {
        std::visit(core::Overloaded {
                       [this](core::Pong& pong) {
                           emit this->pong(pong.request.value, QString::fromStdString(pong.text), pong.handled);
                       },
                       [this](core::EventsDropped& dropped) { emit events_dropped(dropped.count); },
                       [this](core::Restored& restored) {
                           const auto& account = restored.account;

                           emit this->restored(account.has_value(), account ? QString::fromStdString(account->username) : QString { },
                               account ? QString::fromStdString(account->display_name) : QString { });

                           QHash<QString, QString> settings;

                           for (const auto& setting : restored.settings) {
                               settings.insert(QString::fromStdString(setting.key), QString::fromStdString(setting.value));
                           }

                           emit settings_restored(settings);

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
                           emit guild_load_failed(QString::fromStdString(failed.origin), guild_failure_message(failed.failure));
                       },
                       [this](core::GuildSessionLost& lost) {
                           emit guild_session_lost(QString::fromStdString(lost.origin), guild_failure_message(lost.reason));
                       },
                       [this](core::GuildActivity& activity) {
                           ChannelCounts channels;

                           for (const auto& channel : activity.channels) {
                               channels.push_back({ QString::fromStdString(channel.channel_id), channel.messages });
                           }

                           int mentions = 0;

                           for (const auto& notice : activity.notices) {
                               if (notice.type == "message.created") {
                                   ++mentions;
                               }
                           }

                           emit guild_activity(QString::fromStdString(activity.origin), channels, mentions);
                       },
                       [this](core::GuildLiveEvent& live) {
                           // New messages in an active guild count like polled ones; mentions arrive in
                           // the message itself, which the message view reads.
                           if (live.event.type == "message.created" && live.event.channel_id) {
                               emit guild_activity(QString::fromStdString(live.origin), { { QString::fromStdString(*live.event.channel_id), 1 } }, 0);
                           }
                       },
                       [this](core::ChannelMessagesChanged& changed) { emit channel_messages_changed(changed.messages); },
                       [this](core::ChannelMessagesFailed& failed) {
                           emit channel_messages_failed(failed.request.value, QString::fromStdString(failed.origin),
                               QString::fromStdString(failed.channel_id), guild_failure_message(failed.failure));
                       },
                       [this](core::MessageActionFailed& failed) { emit message_action_failed(failed.request.value, action_message(failed.failure)); },
                       [this](core::AttachmentReady& ready) {
                           emit attachment_ready(ready.request.value, QString::fromStdU16String(ready.path.generic_u16string()));
                       },
                       [this](core::AttachmentFailed& failed) {
                           emit attachment_failed(failed.request.value, guild_failure_message(failed.failure));
                       },
                       [this](core::StorageFailed& failed) { emit storage_failed(QString::fromStdString(failed.message)); },
                       [this](core::SignedIn& signed_in) {
                           emit this->signed_in(signed_in.request.value, QString::fromStdString(signed_in.account.username),
                               QString::fromStdString(signed_in.account.display_name));
                       },
                       [this](core::AccountUpdated& updated) {
                           emit account_updated(QString::fromStdString(updated.account.username),
                               QString::fromStdString(updated.account.display_name));
                       },
                       [this](core::SignInFailed& failed) { emit sign_in_failed(failed.request.value, sign_in_message(failed.failure)); },
                       [this](core::SignedOut& signed_out) { emit this->signed_out(signed_out_message(signed_out.reason)); },
                       // Sends show through the channel's messages (ChannelMessagesChanged).
                       [](auto&) { },
                   },
            event);
    }
}

} // namespace binguschat::ui
