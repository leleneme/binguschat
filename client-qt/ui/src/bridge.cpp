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
                       },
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
                       // Guild events have no UI yet.
                       [](auto&) { },
                   },
            event);
    }
}

} // namespace binguschat::ui
