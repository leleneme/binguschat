// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "client_page.hpp"

#include "avatar.hpp"
#include "bridge.hpp"
#include "composer.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "side_panels.hpp"
#include "tab_strip.hpp"

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <algorithm>

namespace binguschat::ui {

void ClientPage::new_tab()
{
    add_tab(origin_, { });
    tabs_->select(tabs_->count() - 1);
    emit tabs_changed();
}

void ClientPage::open_in_new_tab(const QString& origin, const QString& channel_id)
{
    add_tab(origin, channel_id);
    tabs_->select(tabs_->count() - 1);
    emit tabs_changed();
}

void ClientPage::close_current_tab()
{
    close_tab(tabs_->current());
}

QString ClientPage::saved_tabs() const
{
    QJsonArray tabs;

    for (int index = 0; index < tabs_->count(); ++index) {
        ChannelTab* tab = tab_at(index);
        tabs.append(QJsonArray { tab->origin(), tab->channel_id() });
    }

    QJsonObject saved { { QStringLiteral("tabs"), tabs }, { QStringLiteral("current"), tabs_->current() } };
    return QString::fromUtf8(QJsonDocument { saved }.toJson(QJsonDocument::Compact));
}

void ClientPage::restore_tabs(const QString& saved)
{
    QJsonObject object = QJsonDocument::fromJson(saved.toUtf8()).object();
    QJsonArray tabs = object.value(QStringLiteral("tabs")).toArray();

    if (tabs.isEmpty()) {
        return;
    }

    while (tabs_->count() > 0) {
        remove_tab(0);
    }

    for (const QJsonValue& value : tabs) {
        QJsonArray pair = value.toArray();
        add_tab(pair.at(0).toString(), pair.at(1).toString());
    }

    int current = std::clamp(object.value(QStringLiteral("current")).toInt(), 0, tabs_->count() - 1);
    select_tab(current);
    follow_tab();
}

ChannelTab* ClientPage::add_tab(const QString& origin, const QString& channel_id)
{
    auto* tab = new ChannelTab { bridge_, store_, voice_, open_channels_, *drafts_, *avatars_, *links_, *video_, *emoji_, host_, to_screen_, this };
    tab->set_self_avatar(self_avatar_file_);
    tab->show_channel(origin, channel_id);

    connect(tab, &ChannelTab::title_changed, this, [this, tab] { update_tab(tab); });
    connect(tab, &ChannelTab::join_requested, this, &ClientPage::join_requested);
    connect(tab, &ChannelTab::status_message, this, &ClientPage::status_message);

    connect(tab, &ChannelTab::author_clicked, this, [this](const QString& guild_origin, const QString& member_id, QPoint global) {
        show_profile(guild_origin, member_id, global, false);
    });

    connect(tab, &ChannelTab::author_opened, this, &ClientPage::open_profile);

    connect(tab, &ChannelTab::pins_requested, this, [this, tab] {
        if (tab == current_tab()) {
            open_pins();
        }
    });

    connect(tab->composer(), &Composer::field_height_changed, this, [this, tab] { align_composer(*tab->composer()); });
    align_composer(*tab->composer());

    connect(tab, &ChannelTab::history_changed, this, [this, tab] {
        if (tab == current_tab()) {
            update_history();
        }
    });

    tabs_->add(tab, tab->title());

    if (current_ == nullptr) {
        set_current(tab);
    }
    update_tab(tab);

    return tab;
}

ChannelTab* ClientPage::tab_at(int index) const
{
    return qobject_cast<ChannelTab*>(tabs_->data(index));
}

void ClientPage::close_tab(int index)
{
    if (tabs_->count() <= 1 || index < 0 || index >= tabs_->count()) {
        return;
    }

    remove_tab(index);
    tab_selected(tabs_->current());
    emit tabs_changed();
}

void ClientPage::remove_tab(int index)
{
    ChannelTab* tab = tab_at(index);
    tabs_->remove(index);
    tab->deleteLater();
}

void ClientPage::select_tab(int index)
{
    tabs_->select_quietly(index);
    set_current(tab_at(index));
}

void ClientPage::tab_selected(int index)
{
    ChannelTab* tab = tab_at(index);

    if (tab == nullptr) {
        return;
    }

    set_current(tab);
    composer_focus_wanted_ = true;
    follow_tab();
    emit tabs_changed();
}

void ClientPage::set_current(ChannelTab* tab)
{
    if (tab != current_) {
        current_ = tab;
        emit current_changed();
    }
}

void ClientPage::step_tab(int by)
{
    tabs_->select((tabs_->current() + by + tabs_->count()) % tabs_->count());
}

void ClientPage::select_tab_number(int number)
{
    tabs_->select(number == 9 ? tabs_->count() - 1 : std::min(number - 1, tabs_->count() - 1));
}

void ClientPage::update_tab(ChannelTab* tab)
{
    for (int index = 0; index < tabs_->count(); ++index) {
        if (tab_at(index) == tab) {
            refresh_tab(index);
        }
    }

    if (tab == current_tab()) {
        emit title_changed(tab->full_title());
        take_focus();
    }
}

void ClientPage::focus_composer()
{
    composer_focus_wanted_ = true;
    take_focus();
}

void ClientPage::take_focus()
{
    ChannelTab* tab = current_tab();

    if (!tab->composing() || !tab->composer()->can_send()) {
        return;
    }

    if (std::exchange(composer_focus_wanted_, false) || QGuiApplication::focusObject() == nullptr) {
        tab->composer()->focus_editor();
    }
}

void ClientPage::refresh_tab(int index)
{
    ChannelTab* tab = tab_at(index);
    const GuildEntry* guild = store_.find(tab->origin());

    if (guild == nullptr) {
        tabs_->set(index, tab->title(), tab->full_title(), { }, { }, { }, false);
        return;
    }

    QString key = guild->state ? QString::fromStdString(guild->state->guild_id) : guild->origin;
    tabs_->set(index, tab->title(), tab->full_title(), GuildRailModel::initials(guild->name()), guild_picture(*avatars_, *guild),
        GuildRailModel::color_for(key), !guild->state);
}

void ClientPage::follow_tab()
{
    ChannelTab* tab = current_tab();

    if (tab == nullptr) {
        return;
    }

    QString origin = tab->origin();
    channel_id_ = tab->channel_id();
    pick_first_channel_ = false;

    if (origin != origin_) {
        origin_ = origin;
        close_search();
        show_selected_guild(origin_);

        if (origin_.isEmpty()) {
            view_timer_->stop();
        } else {
            bridge_.view_guild(origin_);
            view_timer_->start();
        }
    }

    store_.set_current(origin_, channel_id_);
    guild_changed(origin_);
    update_history();
    emit title_changed(tab->full_title());
    take_focus();

    if (!channel_id_.isEmpty()) {
        emit channel_shown(origin_, channel_id_);
    }
}

void ClientPage::go_back()
{
    if (current_tab()->can_go_back()) {
        current_tab()->go_back();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::go_forward()
{
    if (current_tab()->can_go_forward()) {
        current_tab()->go_forward();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::update_history()
{
    tabs_->set_history(current_tab()->can_go_back(), current_tab()->can_go_forward());
    update_pins_button();
}

void ClientPage::align_composer(Composer& composer)
{
    composer.set_bottom_margin(std::max(4, account_panel_->account_height() - composer.field_height()));
}

} // namespace binguschat::ui
