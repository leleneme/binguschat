// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_pages.hpp"

#include <QCoreApplication>

#include <algorithm>
#include <array>

namespace binguschat::ui {

namespace {

    constexpr int MAX_TOPIC = 1000;

    constexpr std::array<int, 14> SLOWMODES { 0, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 21600 };

    QString slowmode_text(int seconds)
    {
        if (seconds == 0) {
            return qtTrId("guild_channels.off");
        }

        if (seconds < 60) {
            return qtTrId("guild_channels.seconds", seconds);
        }

        if (seconds < 3600) {
            return qtTrId("guild_channels.minutes", seconds / 60);
        }

        return qtTrId("guild_channels.hours", seconds / 3600);
    }

    int override_state(std::optional<bool> value)
    {
        if (!value) {
            return GuildChannels::INHERIT;
        }

        return *value ? GuildChannels::ALLOW : GuildChannels::DENY;
    }

    std::optional<bool> override_value(int state)
    {
        if (state == GuildChannels::INHERIT) {
            return std::nullopt;
        }

        return state == GuildChannels::ALLOW;
    }

    bool same(const core::ChannelOverride& a, const core::ChannelOverride& b)
    {
        return a.view_channel == b.view_channel && a.read_history == b.read_history && a.send_messages == b.send_messages
            && a.manage_messages == b.manage_messages && a.connect == b.connect && a.speak == b.speak && a.video == b.video
            && a.stream == b.stream;
    }

} // namespace

void GuildChannels::set_state(const GuildStatePtr& state)
{
    bool fresh = !state_ || !dirty();
    state_ = state;
    moving_ = false;

    if (!created_.empty() && std::ranges::contains(state_->channels, created_, &core::Channel::id) && fresh) {
        channel_id_ = std::exchange(created_, { });
    }

    if (channel() == nullptr) {
        channel_id_ = state_->channels.empty() ? std::string { } : state_->channels.front().id;
        fresh = true;
    }

    emit channels_changed();
    choose_role();

    if (fresh) {
        load();
    } else {
        emit overrides_changed();
        edited();
    }
}

QVariantList GuildChannels::channels() const
{
    QVariantList list;

    if (!state_) {
        return list;
    }

    for (const auto& item : state_->channels) {
        list.append(QVariantMap {
            { QStringLiteral("name"), QString::fromStdString(item.name) },
            { QStringLiteral("voice"), item.type == "voice" },
        });
    }

    return list;
}

int GuildChannels::current() const
{
    if (!state_) {
        return -1;
    }

    auto found = std::ranges::find(state_->channels, channel_id_, &core::Channel::id);
    return found == state_->channels.end() ? -1 : static_cast<int>(found - state_->channels.begin());
}

bool GuildChannels::voice() const
{
    const core::Channel* shown = channel();
    return shown != nullptr && shown->type == "voice";
}

bool GuildChannels::can_move_up() const
{
    return !moving_ && current() > 0;
}

bool GuildChannels::can_move_down() const
{
    int row = current();
    return !moving_ && row >= 0 && row + 1 < static_cast<int>(state_->channels.size());
}

void GuildChannels::set_name(const QString& name)
{
    if (name != name_) {
        name_ = name;
        edited();
    }
}

void GuildChannels::set_topic(const QString& topic)
{
    if (topic != topic_) {
        topic_ = topic;
        edited();
    }
}

int GuildChannels::max_topic()
{
    return MAX_TOPIC;
}

QStringList GuildChannels::slowmodes() const
{
    QStringList texts;

    for (int seconds : slowmodes_) {
        texts << slowmode_text(seconds);
    }

    return texts;
}

int GuildChannels::slowmode() const
{
    return slowmode_;
}

void GuildChannels::set_slowmode(int index)
{
    if (index != slowmode_ && index >= 0 && index < static_cast<int>(slowmodes_.size())) {
        slowmode_ = index;
        edited();
    }
}

bool GuildChannels::properties_dirty() const
{
    const core::Channel* shown = channel();
    return shown != nullptr
        && (name_ != QString::fromStdString(shown->name) || topic_ != QString::fromStdString(shown->topic.value_or(""))
            || slowmodes_.at(static_cast<std::size_t>(slowmode_)) != shown->slowmode_seconds);
}

bool GuildChannels::dirty() const
{
    return properties_dirty() || std::ranges::any_of(edits_, [this](const auto& edit) { return !same(edit.second, saved_override(edit.first)); });
}

QVariantList GuildChannels::roles() const
{
    QVariantList list;

    if (!state_) {
        return list;
    }

    const core::Channel* shown = channel();

    for (const auto& item : state_->roles) {
        bool overridden = shown != nullptr && std::ranges::contains(shown->overrides, item.id, &core::ChannelOverride::role_id);

        list.append(QVariantMap {
            { QStringLiteral("name"), role_label(item) },
            { QStringLiteral("color"), color_name(item.color) },
            { QStringLiteral("overridden"), overridden || edits_.contains(item.id) },
        });
    }

    return list;
}

int GuildChannels::role() const
{
    if (!state_) {
        return -1;
    }

    auto found = std::ranges::find(state_->roles, role_id_, &core::Role::id);
    return found == state_->roles.end() ? -1 : static_cast<int>(found - state_->roles.begin());
}

QString GuildChannels::role_name() const
{
    const core::Role* shown = state_ ? find_role(role_id_) : nullptr;
    return shown == nullptr ? QString { } : role_label(*shown);
}

bool GuildChannels::role_editable() const
{
    const core::Role* shown = state_ ? find_role(role_id_) : nullptr;
    return shown != nullptr && outranks(*state_, shown->position);
}

QVariantList GuildChannels::permissions() const
{
    QVariantList list;
    const core::Role* shown = state_ ? find_role(role_id_) : nullptr;

    if (shown == nullptr) {
        return list;
    }

    core::ChannelOverride value = shown_override(role_id_);

    for (std::size_t index = 0; index < channel_permission_texts().size(); ++index) {
        if ((index >= TEXT_CHANNEL_PERMISSIONS) != voice()) {
            continue;
        }

        const PermissionText& text = channel_permission_texts().at(index);
        bool role_has = shown->permissions.*text.flag;

        list.append(QVariantMap {
            { QStringLiteral("index"), static_cast<int>(index) },
            { QStringLiteral("name"), qtTrId(text.name) },
            { QStringLiteral("value"), override_state(value.*override_field(index)) },
            { QStringLiteral("inherited"), role_has ? qtTrId("guild_channels.role_allows_guild_wide") : qtTrId("guild_channels.role_does_not_allow") },
        });
    }

    return list;
}

void GuildChannels::select(int index)
{
    if (!state_ || index < 0 || index >= static_cast<int>(state_->channels.size())) {
        return;
    }

    channel_id_ = state_->channels.at(static_cast<std::size_t>(index)).id;
    set_status({ });
    emit channels_changed();
    load();
}

void GuildChannels::select_role(int index)
{
    if (!state_ || index < 0 || index >= static_cast<int>(state_->roles.size())) {
        return;
    }

    role_id_ = state_->roles.at(static_cast<std::size_t>(index)).id;
    emit overrides_changed();
}

void GuildChannels::set_override(int permission, int value)
{
    const core::Channel* shown = channel();

    if (shown == nullptr || role_id_.empty() || permission < 0 || permission >= static_cast<int>(channel_permission_texts().size())) {
        return;
    }

    auto index = static_cast<std::size_t>(permission);
    core::ChannelOverride edit = shown_override(role_id_);
    std::optional<bool> wanted = override_value(value);

    // Allowing needs the permission here yourself, unless the role already had it.
    std::array<bool, 8> own { shown->permissions.view_channel, shown->permissions.read_history, shown->permissions.send_messages,
        shown->permissions.manage_messages, shown->permissions.connect, shown->permissions.speak, shown->permissions.video,
        shown->permissions.stream };

    if (wanted == true && !own.at(index) && saved_override(role_id_).*override_field(index) != true) {
        set_status(qtTrId("guild_channels.you_can_only_allow"), true);
        emit overrides_changed();
        return;
    }

    edit.*override_field(index) = wanted;
    edits_[role_id_] = edit;
    emit overrides_changed();
    edited();
}

void GuildChannels::reset()
{
    load();
}

void GuildChannels::apply()
{
    const core::Channel* shown = channel();

    if (shown == nullptr || !dirty()) {
        return;
    }

    QString name = name_.trimmed();

    if (name.isEmpty()) {
        set_status(qtTrId("guild_channels.channel_needs_name"), true);
        return;
    }

    if (topic_.size() > MAX_TOPIC) {
        set_status(qtTrId("guild_channels.topic_too_long"), true);
        return;
    }

    std::vector<core::GuildAction> changes;

    if (properties_dirty()) {
        core::manage::UpdateChannel update { .channel_id = shown->id, .name = { }, .topic = { }, .position = { }, .slowmode_seconds = { } };

        if (name != QString::fromStdString(shown->name)) {
            update.name = name.toStdString();
        }

        if (topic_ != QString::fromStdString(shown->topic.value_or(""))) {
            update.topic = topic_.toStdString();
        }

        if (int seconds = slowmodes_.at(static_cast<std::size_t>(slowmode_)); seconds != shown->slowmode_seconds) {
            update.slowmode_seconds = seconds;
        }

        changes.emplace_back(std::move(update));
    }

    for (const auto& [role_id, value] : edits_) {
        if (!same(value, saved_override(role_id))) {
            changes.emplace_back(core::manage::SetChannelOverride { shown->id, value });
        }
    }

    run_all(std::move(changes));
}

void GuildChannels::create(const QString& name, bool voice)
{
    QString trimmed = name.trimmed();

    if (trimmed.isEmpty()) {
        return;
    }

    set_status(qtTrId("guild_channels.creating").arg(trimmed));

    actions_.run(
        core::manage::CreateChannel { .name = trimmed.toStdString(), .topic = { }, .slowmode_seconds = 0, .type = voice ? "voice" : "text" },
        [this](const core::GuildActionResult& result) {
            set_status({ });

            if (const auto* made = std::get_if<core::CreatedId>(&result)) {
                created_ = made->id;
            }
        },
        [this](const QString& message) { set_status(message, true); });
}

void GuildChannels::remove()
{
    const core::Channel* shown = channel();

    if (shown == nullptr) {
        return;
    }

    actions_.run(
        core::manage::DeleteChannel { shown->id },
        [this](const core::GuildActionResult&) { set_status(qtTrId("guild_channels.deleted")); },
        [this](const QString& message) { set_status(message, true); });
}

void GuildChannels::move(int step)
{
    const core::Channel* shown = channel();
    int row = current();

    if (shown == nullptr || row + step < 0 || row + step >= static_cast<int>(state_->channels.size())) {
        return;
    }

    moving_ = true;
    emit channels_changed();

    actions_.run(
        core::manage::UpdateChannel { .channel_id = shown->id, .name = { }, .topic = { }, .position = row + step, .slowmode_seconds = { } },
        [](const core::GuildActionResult&) { },
        [this](const QString& message) {
            moving_ = false;
            set_status(message, true);
            emit channels_changed();
        });
}

const core::Channel* GuildChannels::channel() const
{
    if (!state_) {
        return nullptr;
    }

    auto found = std::ranges::find(state_->channels, channel_id_, &core::Channel::id);
    return found == state_->channels.end() ? nullptr : &*found;
}

const core::Role* GuildChannels::find_role(const std::string& id) const
{
    auto found = std::ranges::find(state_->roles, id, &core::Role::id);
    return found == state_->roles.end() ? nullptr : &*found;
}

core::ChannelOverride GuildChannels::saved_override(const std::string& role_id) const
{
    const core::Channel* shown = channel();

    if (shown != nullptr) {
        auto found = std::ranges::find(shown->overrides, role_id, &core::ChannelOverride::role_id);

        if (found != shown->overrides.end()) {
            return *found;
        }
    }

    return core::ChannelOverride { .role_id = role_id, .view_channel = { }, .read_history = { }, .send_messages = { }, .manage_messages = { },
        .connect = { }, .speak = { }, .video = { }, .stream = { } };
}

core::ChannelOverride GuildChannels::shown_override(const std::string& role_id) const
{
    auto edit = edits_.find(role_id);
    return edit == edits_.end() ? saved_override(role_id) : edit->second;
}

void GuildChannels::edited()
{
    emit draft_changed();

    if (dirty()) {
        set_status({ });
    }
}

void GuildChannels::load()
{
    edits_.clear();
    const core::Channel* shown = channel();

    name_ = shown == nullptr ? QString { } : QString::fromStdString(shown->name);
    topic_ = shown == nullptr ? QString { } : QString::fromStdString(shown->topic.value_or(""));

    int seconds = shown == nullptr ? 0 : shown->slowmode_seconds;
    slowmodes_.assign(SLOWMODES.begin(), SLOWMODES.end());

    if (!std::ranges::contains(slowmodes_, seconds)) {
        slowmodes_.push_back(seconds);
    }

    slowmode_ = static_cast<int>(std::ranges::find(slowmodes_, seconds) - slowmodes_.begin());

    choose_role();
    emit draft_changed();
    emit overrides_changed();
}

void GuildChannels::choose_role()
{
    if (state_ && find_role(role_id_) == nullptr) {
        role_id_ = state_->roles.empty() ? std::string { } : state_->roles.back().id;
    }
}

void GuildChannels::run_all(std::vector<core::GuildAction> changes)
{
    if (changes.empty()) {
        return;
    }

    waiting_ = static_cast<int>(changes.size());
    failure_.clear();
    set_busy(true);
    set_status(qtTrId("guild_channels.saving"));

    for (auto& change : changes) {
        std::optional<std::string> role_id;

        if (auto* set = std::get_if<core::manage::SetChannelOverride>(&change)) {
            role_id = set->value.role_id;
        }

        actions_.run(
            std::move(change),
            [this, role_id](const core::GuildActionResult&) {
                if (role_id) {
                    edits_.erase(*role_id);
                }

                answered();
            },
            [this](const QString& message) {
                failure_ = message;
                answered();
            });
    }
}

void GuildChannels::answered()
{
    if (--waiting_ > 0) {
        return;
    }

    set_busy(false);
    set_status(failure_.isEmpty() ? qtTrId("guild_channels.saved") : failure_, !failure_.isEmpty());
    emit draft_changed();
}

} // namespace binguschat::ui
