// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "icons.hpp"
#include "settings_common.hpp"
#include "sidebar_lists.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <map>

namespace binguschat::ui {

namespace {

    constexpr int ID = Qt::UserRole + 1;
    constexpr int MAX_TOPIC = 1000;

    constexpr std::array<int, 14> SLOWMODES { 0, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 21600 };

    QString slowmode_text(int seconds)
    {
        if (seconds == 0) {
            return GuildPage::tr("Off");
        }

        if (seconds < 60) {
            return GuildPage::tr("%n second(s)", nullptr, seconds);
        }

        if (seconds < 3600) {
            return GuildPage::tr("%n minute(s)", nullptr, seconds / 60);
        }

        return GuildPage::tr("%n hour(s)", nullptr, seconds / 3600);
    }

    Qt::CheckState check_state(std::optional<bool> value)
    {
        if (!value) {
            return Qt::PartiallyChecked;
        }

        return *value ? Qt::Checked : Qt::Unchecked;
    }

    std::optional<bool> override_value(Qt::CheckState state)
    {
        if (state == Qt::PartiallyChecked) {
            return std::nullopt;
        }

        return state == Qt::Checked;
    }

    bool same(const core::ChannelOverride& a, const core::ChannelOverride& b)
    {
        return a.view_channel == b.view_channel && a.read_history == b.read_history && a.send_messages == b.send_messages
            && a.manage_messages == b.manage_messages && a.connect == b.connect && a.speak == b.speak && a.video == b.video
            && a.stream == b.stream;
    }

    struct NewChannel {
        QString name;
        bool voice = false;
    };

    // The name and the kind of channel to create; nothing if the user cancels, or the page went away meanwhile.
    std::optional<NewChannel> ask_new_channel(QWidget* parent)
    {
        Child dialog { new QDialog { parent } };
        dialog->setWindowTitle(GuildPage::tr("New Channel"));

        auto* name = new QLineEdit { dialog.get() };
        auto* text = new QRadioButton { GuildPage::tr("Text"), dialog.get() };
        auto* voice = new QRadioButton { GuildPage::tr("Voice"), dialog.get() };
        text->setChecked(true);

        auto* buttons = new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog.get() };
        buttons->button(QDialogButtonBox::Ok)->setEnabled(false);

        auto* layout = new QVBoxLayout { dialog.get() };
        layout->addWidget(caption(GuildPage::tr("Channel Name"), dialog.get()));
        layout->addWidget(name);
        layout->addSpacing(8);
        layout->addWidget(caption(GuildPage::tr("Type"), dialog.get()));
        layout->addWidget(text);
        layout->addWidget(voice);
        layout->addSpacing(8);
        layout->addWidget(buttons);
        dialog->setMinimumWidth(320);

        QObject::connect(name, &QLineEdit::textChanged, dialog.get(),
            [name, buttons] { buttons->button(QDialogButtonBox::Ok)->setEnabled(!name->text().trimmed().isEmpty()); });
        QObject::connect(buttons, &QDialogButtonBox::accepted, dialog.get(), &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, dialog.get(), &QDialog::reject);

        if (dialog.exec() != QDialog::Accepted) {
            return std::nullopt;
        }

        return NewChannel { name->text().trimmed(), voice->isChecked() };
    }

    class ChannelsPage : public GuildPage {
    public:
        ChannelsPage(GuildActions& actions, QWidget* parent)
            : GuildPage { actions, parent }
        {
            auto* content = new QWidget { this };

            // Left: the channels in order.
            channels_ = new QListWidget { content };
            channels_->setItemDelegate(new RowDelegate { channels_ });
            create_ = new QPushButton { tr("New Channel…"), content };
            delete_ = new QPushButton { tr("Delete"), content };
            up_ = new QPushButton { tr("Move Up"), content };
            down_ = new QPushButton { tr("Move Down"), content };

            auto* list_buttons = new QGridLayout;
            list_buttons->addWidget(create_, 0, 0);
            list_buttons->addWidget(delete_, 0, 1);
            list_buttons->addWidget(up_, 1, 0);
            list_buttons->addWidget(down_, 1, 1);

            auto* left = new QVBoxLayout;
            left->addWidget(channels_, 1);
            left->addLayout(list_buttons);

            // Right: the selected channel.
            editor_ = new QTabWidget { content };
            editor_->addTab(build_properties(), tr("Properties"));
            editor_->addTab(build_permissions(), tr("Permissions"));

            footer_ = new EditFooter { content };

            auto* right = new QVBoxLayout;
            right->addWidget(editor_, 1);
            right->addWidget(footer_);

            auto* layout = new QHBoxLayout { content };
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(16);
            layout->addLayout(left, 2);
            layout->addLayout(right, 3);

            auto* page_layout = new QVBoxLayout { this };
            page_layout->setContentsMargins(0, 0, 0, 0);
            page_layout->addWidget(filled_page(tr("Channels"), content, this));

            connect(channels_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem* previous) {
                if (current == nullptr || current->data(ID).toString().toStdString() == channel_id_) {
                    return;
                }

                std::string chosen = current->data(ID).toString().toStdString();

                if (dirty()) {
                    auto answer = ask(this, tr("Unsaved Changes"), tr("Discard the changes to this channel?"),
                        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);

                    if (!answer) {
                        return;
                    }

                    if (*answer != QMessageBox::Discard) {
                        QSignalBlocker blocker { channels_ };
                        channels_->setCurrentItem(previous);
                        return;
                    }
                }

                select(std::move(chosen));
            });

            connect(create_, &QPushButton::clicked, this, [this] { create(); });
            connect(delete_, &QPushButton::clicked, this, [this] { remove(); });
            connect(up_, &QPushButton::clicked, this, [this] { move(-1); });
            connect(down_, &QPushButton::clicked, this, [this] { move(1); });
            connect(footer_, &EditFooter::reset, this, [this] { load(); });
            connect(footer_, &EditFooter::apply, this, [this] { apply(); });
        }

        void set_state(const GuildStatePtr& state) override
        {
            bool fresh = !state_ || !dirty();
            state_ = state;

            fill_channels();

            if (!created_.empty() && std::ranges::contains(state_->channels, created_, &core::Channel::id) && fresh) {
                channel_id_ = std::exchange(created_, { });
                fresh = true;
            }

            if (channel() == nullptr) {
                channel_id_.clear();
                fresh = true;

                if (!state_->channels.empty()) {
                    channel_id_ = state_->channels.front().id;
                }
            }

            select_row();
            fill_roles();

            if (fresh) {
                load();
            } else {
                edited();
            }
        }

    private:
        QWidget* build_properties()
        {
            auto* page = new QWidget { this };

            name_ = new QLineEdit { page };
            name_->setMaxLength(100);

            topic_ = new QPlainTextEdit { page };
            topic_->setTabChangesFocus(true);
            topic_count_ = muted_label({ }, page);
            topic_count_->setAlignment(Qt::AlignRight);

            slowmode_ = new QComboBox { page };

            for (int seconds : SLOWMODES) {
                slowmode_->addItem(slowmode_text(seconds), seconds);
            }

            auto* topic_head = new QHBoxLayout;
            topic_head->addWidget(caption(tr("Topic"), page), 1);
            topic_head->addWidget(topic_count_);

            auto* layout = new QVBoxLayout { page };
            layout->setContentsMargins(12, 12, 12, 12);
            layout->addWidget(caption(tr("Channel Name"), page));
            layout->addWidget(name_);
            layout->addSpacing(8);
            layout->addLayout(topic_head);
            layout->addWidget(topic_, 1);
            layout->addSpacing(8);
            layout->addWidget(caption(tr("Slowmode"), page));
            layout->addWidget(slowmode_, 0, Qt::AlignLeft);
            layout->addWidget(muted_label(tr("How long members wait between messages. Members who can manage messages are not slowed."), page));

            connect(name_, &QLineEdit::textEdited, this, [this] { edited(); });
            connect(topic_, &QPlainTextEdit::textChanged, this, [this] { edited(); });
            connect(slowmode_, &QComboBox::activated, this, [this] { edited(); });

            return page;
        }

        QWidget* build_permissions()
        {
            auto* page = new QWidget { this };

            roles_ = new QListWidget { page };
            roles_->setItemDelegate(new RowDelegate { roles_ });
            roles_->setMaximumWidth(220);

            override_title_ = heading({ }, page);
            auto* boxes = new QVBoxLayout;
            boxes->setSpacing(2);

            for (std::size_t index = 0; index < channel_permission_texts().size(); ++index) {
                const PermissionText& text = channel_permission_texts()[index];
                auto* box = new QCheckBox { QCoreApplication::translate("GuildSettings", text.name), page };
                box->setTristate(true);
                boxes->addWidget(box);

                QLabel* inherited = muted_label({ }, page);
                inherited->setContentsMargins(24, 0, 0, 6);
                boxes->addWidget(inherited);

                checks_.at(index) = box;
                inherited_.at(index) = inherited;

                connect(box, &QCheckBox::checkStateChanged, this, [this, index](Qt::CheckState checked) { override_toggled(index, checked); });
            }

            QLabel* legend = muted_label(tr("Checked allows, unchecked denies, and partly checked follows the role's own setting. "
                                            "A member gets a permission when any of their roles allows it."),
                page);

            auto* right = new QVBoxLayout;
            right->addWidget(override_title_);
            right->addLayout(boxes);
            right->addStretch();
            right->addWidget(legend);

            auto* layout = new QHBoxLayout { page };
            layout->setContentsMargins(12, 12, 12, 12);
            layout->setSpacing(16);
            layout->addWidget(roles_);
            layout->addLayout(right, 1);

            connect(roles_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current) {
                role_id_ = current == nullptr ? std::string { } : current->data(ID).toString().toStdString();
                show_override();
            });

            return page;
        }

        [[nodiscard]] const core::Channel* channel() const
        {
            if (!state_) {
                return nullptr;
            }

            auto found = std::ranges::find(state_->channels, channel_id_, &core::Channel::id);
            return found == state_->channels.end() ? nullptr : &*found;
        }

        [[nodiscard]] const core::Role* role(const std::string& id) const
        {
            auto found = std::ranges::find(state_->roles, id, &core::Role::id);
            return found == state_->roles.end() ? nullptr : &*found;
        }

        [[nodiscard]] core::ChannelOverride saved_override(const std::string& role_id) const
        {
            const core::Channel* current = channel();

            if (current != nullptr) {
                auto found = std::ranges::find(current->overrides, role_id, &core::ChannelOverride::role_id);

                if (found != current->overrides.end()) {
                    return *found;
                }
            }

            return core::ChannelOverride { .role_id = role_id, .view_channel = { }, .read_history = { }, .send_messages = { }, .manage_messages = { },
                .connect = { }, .speak = { }, .video = { }, .stream = { } };
        }

        [[nodiscard]] core::ChannelOverride shown_override(const std::string& role_id) const
        {
            auto edit = edits_.find(role_id);
            return edit == edits_.end() ? saved_override(role_id) : edit->second;
        }

        [[nodiscard]] int slowmode() const
        {
            return slowmode_->currentData().toInt();
        }

        [[nodiscard]] bool properties_dirty() const
        {
            const core::Channel* current = channel();
            return current != nullptr
                && (name_->text() != QString::fromStdString(current->name)
                    || topic_->toPlainText() != QString::fromStdString(current->topic.value_or(""))
                    || slowmode() != current->slowmode_seconds);
        }

        [[nodiscard]] bool dirty() const
        {
            return properties_dirty() || std::ranges::any_of(edits_, [this](const auto& edit) { return !same(edit.second, saved_override(edit.first)); });
        }

        void fill_channels()
        {
            QSignalBlocker blocker { channels_ };
            channels_->clear();

            for (const auto& item : state_->channels) {
                bool voice = item.type == "voice";
                auto* row = new QListWidgetItem { voice ? QString::fromStdString(item.name) : QStringLiteral("# ") + QString::fromStdString(item.name), channels_ };
                row->setData(ID, QString::fromStdString(item.id));

                if (voice) {
                    row->setIcon(feather_icon(QStringLiteral("volume-2"), 14, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));
                }
            }
        }

        void select_row()
        {
            QSignalBlocker blocker { channels_ };

            for (int row = 0; row < channels_->count(); ++row) {
                if (channels_->item(row)->data(ID).toString().toStdString() == channel_id_) {
                    channels_->setCurrentRow(row);
                }
            }

            int row = channels_->currentRow();
            bool selected = channel() != nullptr;

            editor_->setEnabled(selected);
            delete_->setEnabled(selected);
            up_->setEnabled(selected && row > 0);
            down_->setEnabled(selected && row + 1 < channels_->count());
        }

        void fill_roles()
        {
            QSignalBlocker blocker { roles_ };
            roles_->clear();

            const core::Channel* current = channel();
            QListWidgetItem* selected = nullptr;

            for (const auto& item : state_->roles) {
                auto* row = new QListWidgetItem { color_swatch(item.color), role_label(item), roles_ };
                row->setData(ID, QString::fromStdString(item.id));

                bool overridden = current != nullptr && std::ranges::contains(current->overrides, item.id, &core::ChannelOverride::role_id);
                QFont font = row->font();
                font.setBold(overridden || edits_.contains(item.id));
                row->setFont(font);

                if (item.id == role_id_) {
                    selected = row;
                }
            }

            if (selected == nullptr && roles_->count() > 0) {
                selected = roles_->item(roles_->count() - 1);
                role_id_ = selected->data(ID).toString().toStdString();
            }

            roles_->setCurrentItem(selected);
            show_override();
        }

        void show_override()
        {
            const core::Role* shown = role_id_.empty() || !state_ ? nullptr : role(role_id_);

            if (shown == nullptr) {
                override_title_->clear();
                return;
            }

            override_title_->setText(tr("%1 in this channel").arg(role_label(*shown)));

            bool editable = outranks(*state_, shown->position);
            core::ChannelOverride value = shown_override(role_id_);

            const core::Channel* current = channel();
            bool voice = current != nullptr && current->type == "voice";

            for (std::size_t index = 0; index < checks_.size(); ++index) {
                bool applies = (index >= TEXT_CHANNEL_PERMISSIONS) == voice;
                checks_.at(index)->setVisible(applies);
                inherited_.at(index)->setVisible(applies);

                QSignalBlocker blocker { checks_.at(index) };
                checks_.at(index)->setCheckState(check_state(value.*override_field(index)));
                checks_.at(index)->setEnabled(editable);

                bool role_has = shown->permissions.*channel_permission_texts().at(index).flag;
                inherited_.at(index)->setText(role_has ? tr("The role allows this guild-wide.") : tr("The role does not allow this guild-wide."));
            }
        }

        void override_toggled(std::size_t index, Qt::CheckState checked)
        {
            const core::Channel* current = channel();

            if (current == nullptr || role_id_.empty()) {
                return;
            }

            core::ChannelOverride value = shown_override(role_id_);
            std::optional<bool> wanted = override_value(checked);

            // Allowing needs the permission here yourself, unless the role already had it.
            std::array<bool, 8> own { current->permissions.view_channel, current->permissions.read_history, current->permissions.send_messages,
                current->permissions.manage_messages, current->permissions.connect, current->permissions.speak, current->permissions.video,
                current->permissions.stream };

            if (wanted == true && !own.at(index) && saved_override(role_id_).*override_field(index) != true) {
                QSignalBlocker blocker { checks_.at(index) };
                checks_.at(index)->setCheckState(check_state(value.*override_field(index)));
                footer_->set_status(tr("You can only allow what you can do in this channel."), true);
                return;
            }

            value.*override_field(index) = wanted;
            edits_[role_id_] = value;

            if (QListWidgetItem* row = roles_->currentItem()) {
                QFont font = row->font();
                font.setBold(true);
                row->setFont(font);
            }

            edited();
        }

        void edited()
        {
            topic_count_->setText(QStringLiteral("%1 / %2").arg(topic_->toPlainText().size()).arg(MAX_TOPIC));
            footer_->set_dirty(dirty());

            if (dirty()) {
                footer_->set_status({ });
            }
        }

        void load()
        {
            edits_.clear();
            const core::Channel* current = channel();

            {
                QSignalBlocker name_blocker { name_ };
                QSignalBlocker topic_blocker { topic_ };

                name_->setText(current == nullptr ? QString { } : QString::fromStdString(current->name));
                topic_->setPlainText(current == nullptr ? QString { } : QString::fromStdString(current->topic.value_or("")));

                int seconds = current == nullptr ? 0 : current->slowmode_seconds;
                int index = slowmode_->findData(seconds);

                if (index < 0) {
                    slowmode_->addItem(slowmode_text(seconds), seconds);
                    index = slowmode_->count() - 1;
                }

                slowmode_->setCurrentIndex(index);
            }

            if (state_) {
                fill_roles();
            }

            topic_count_->setText(QStringLiteral("%1 / %2").arg(topic_->toPlainText().size()).arg(MAX_TOPIC));
            footer_->set_dirty(false);
        }

        void select(std::string id)
        {
            channel_id_ = std::move(id);
            footer_->set_status({ });
            select_row();
            load();
        }

        void apply()
        {
            const core::Channel* current = channel();

            if (current == nullptr) {
                return;
            }

            QString name = name_->text().trimmed();

            if (name.isEmpty()) {
                footer_->set_status(tr("The channel needs a name."), true);
                return;
            }

            if (topic_->toPlainText().size() > MAX_TOPIC) {
                footer_->set_status(tr("The topic is too long."), true);
                return;
            }

            std::vector<core::GuildAction> changes;

            if (properties_dirty()) {
                core::manage::UpdateChannel update { .channel_id = current->id, .name = { }, .topic = { }, .position = { }, .slowmode_seconds = { } };

                if (name != QString::fromStdString(current->name)) {
                    update.name = name.toStdString();
                }

                if (QString topic = topic_->toPlainText(); topic != QString::fromStdString(current->topic.value_or(""))) {
                    update.topic = topic.toStdString();
                }

                if (slowmode() != current->slowmode_seconds) {
                    update.slowmode_seconds = slowmode();
                }

                changes.emplace_back(std::move(update));
            }

            for (const auto& [role_id, value] : edits_) {
                if (!same(value, saved_override(role_id))) {
                    changes.emplace_back(core::manage::SetChannelOverride { current->id, value });
                }
            }

            run_all(std::move(changes));
        }

        // Runs changes together; the footer reports once all have answered.
        void run_all(std::vector<core::GuildAction> changes)
        {
            if (changes.empty()) {
                return;
            }

            waiting_ = static_cast<int>(changes.size());
            failure_.clear();
            footer_->set_busy(true);
            footer_->set_status(tr("Saving…"));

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

        void answered()
        {
            if (--waiting_ > 0) {
                return;
            }

            footer_->set_busy(false);
            footer_->set_status(failure_.isEmpty() ? tr("Saved.") : failure_, !failure_.isEmpty());
        }

        void create()
        {
            std::optional<NewChannel> chosen = ask_new_channel(this);

            if (!chosen) {
                return;
            }

            footer_->set_status(tr("Creating %1…").arg(chosen->name));

            actions_.run(
                core::manage::CreateChannel { .name = chosen->name.toStdString(), .topic = { }, .slowmode_seconds = 0, .type = chosen->voice ? "voice" : "text" },
                [this](const core::GuildActionResult& result) {
                    footer_->set_status({ });

                    if (const auto* created = std::get_if<core::CreatedId>(&result)) {
                        created_ = created->id;
                    }
                },
                [this](const QString& message) { footer_->set_status(message, true); });
        }

        void remove()
        {
            const core::Channel* current = channel();

            if (current == nullptr) {
                return;
            }

            QString name = QString::fromStdString(current->name);
            std::string id = current->id;
            auto answer = ask(this, tr("Delete Channel"),
                tr("Delete #%1? Nobody will see it anymore. Its messages stay stored until the guild's operator purges them.").arg(name),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);

            if (answer != QMessageBox::Yes) {
                return;
            }

            actions_.run(
                core::manage::DeleteChannel { std::move(id) },
                [this](const core::GuildActionResult&) { footer_->set_status(tr("Deleted.")); },
                [this](const QString& message) { footer_->set_status(message, true); });
        }

        void move(int step)
        {
            const core::Channel* current = channel();
            int row = channels_->currentRow();

            if (current == nullptr || row + step < 0 || row + step >= channels_->count()) {
                return;
            }

            up_->setEnabled(false);
            down_->setEnabled(false);

            actions_.run(
                core::manage::UpdateChannel { .channel_id = current->id, .name = { }, .topic = { }, .position = row + step, .slowmode_seconds = { } },
                [](const core::GuildActionResult&) { },
                [this](const QString& message) {
                    footer_->set_status(message, true);
                    select_row();
                });
        }

        GuildStatePtr state_;
        std::string channel_id_;
        std::string role_id_;

        // A channel the user just created, to select once it shows up.
        std::string created_;
        std::map<std::string, core::ChannelOverride> edits_;
        int waiting_ = 0;
        QString failure_;

        QListWidget* channels_ = nullptr;
        QPushButton* create_ = nullptr;
        QPushButton* delete_ = nullptr;
        QPushButton* up_ = nullptr;
        QPushButton* down_ = nullptr;
        QTabWidget* editor_ = nullptr;
        QLineEdit* name_ = nullptr;
        QPlainTextEdit* topic_ = nullptr;
        QLabel* topic_count_ = nullptr;
        QComboBox* slowmode_ = nullptr;
        QListWidget* roles_ = nullptr;
        QLabel* override_title_ = nullptr;
        std::array<QCheckBox*, 8> checks_ { };
        std::array<QLabel*, 8> inherited_ { };
        EditFooter* footer_ = nullptr;
    };

} // namespace

GuildPage* channels_page(GuildActions& actions, QWidget* parent)
{
    return new ChannelsPage { actions, parent };
}

} // namespace binguschat::ui
