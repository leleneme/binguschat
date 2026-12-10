// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "side_panels.hpp"

#include "quick.hpp"
#include "style.hpp"


namespace binguschat::ui {

void GuildTitle::set(const QString& name, const QString& connection, const QString& tip)
{
    if (name != name_ || connection != connection_ || tip != tip_) {
        name_ = name;
        connection_ = connection;
        tip_ = tip;
        emit changed();
    }
}

void GuildTitle::request_menu(QPointF position)
{
    emit menu_requested(position);
}

void AccountPanel::set_account(const QVariantMap& account)
{
    if (account != account_) {
        account_ = account;
        emit account_changed();
    }
}

void AccountPanel::set_voice(bool muted, bool deafened)
{
    if (muted != muted_ || deafened != deafened_) {
        muted_ = muted;
        deafened_ = deafened;
        emit voice_changed();
    }
}

void AccountPanel::set_call(const QVariantMap& call)
{
    if (call != call_) {
        call_ = call;
        emit call_changed();
    }
}

void AccountPanel::set_account_height(int height)
{
    if (height != account_height_) {
        account_height_ = height;
        emit account_height_changed();
    }
}

void AccountPanel::choose_presence(QPointF position)
{
    emit presence_requested(position);
}

void AccountPanel::request_menu(QPointF position)
{
    emit menu_requested(position);
}

} // namespace binguschat::ui
