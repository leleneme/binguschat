// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "settings_common.hpp"
#include "sidebar_lists.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QCoreApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace binguschat::ui {

namespace {

    constexpr int ID = Qt::UserRole + 1;
    constexpr std::size_t PERMISSIONS = 15;

    // Every permission in the order the boxes show them.
    std::array<const PermissionText*, PERMISSIONS> all_permissions()
    {
        std::array<const PermissionText*, PERMISSIONS> list { };
        std::size_t next = 0;

        for (const auto& text : guild_permission_texts()) {
            list.at(next++) = &text;
        }

        for (const auto& text : channel_permission_texts()) {
            list.at(next++) = &text;
        }

        return list;
    }

    bool same(const core::GuildPermissions& a, const core::GuildPermissions& b)
    {
        return std::ranges::all_of(all_permissions(), [&](const PermissionText* text) { return a.*text->flag == b.*text->flag; });
    }

    class RolesPage : public GuildPage {
    public:
        RolesPage(GuildActions& actions, QWidget* parent)
            : GuildPage { actions, parent }
        {
            auto* content = new QWidget { this };

            roles_ = new QListWidget { content };
            roles_->setItemDelegate(new RowDelegate { roles_ });
            create_ = new QPushButton { tr("New Role…"), content };
            delete_ = new QPushButton { tr("Delete"), content };
            up_ = new QPushButton { tr("Move Up"), content };
            down_ = new QPushButton { tr("Move Down"), content };

            auto* list_buttons = new QGridLayout;
            list_buttons->addWidget(create_, 0, 0);
            list_buttons->addWidget(delete_, 0, 1);
            list_buttons->addWidget(up_, 1, 0);
            list_buttons->addWidget(down_, 1, 1);

            auto* left = new QVBoxLayout;
            left->addWidget(muted_label(tr("Higher roles outrank lower ones. Members are shown under their highest role."), content));
            left->addWidget(roles_, 1);
            left->addLayout(list_buttons);

            auto* scroll = new QScrollArea { content };
            scroll->setWidgetResizable(true);
            scroll->setWidget(build_editor());

            footer_ = new EditFooter { content };

            auto* right = new QVBoxLayout;
            right->addWidget(scroll, 1);
            right->addWidget(footer_);

            auto* layout = new QHBoxLayout { content };
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(16);
            layout->addLayout(left, 2);
            layout->addLayout(right, 3);

            auto* page_layout = new QVBoxLayout { this };
            page_layout->setContentsMargins(0, 0, 0, 0);
            page_layout->addWidget(filled_page(tr("Roles"), content, this));

            connect(roles_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem* previous) {
                if (current == nullptr || current->data(ID).toString().toStdString() == role_id_) {
                    return;
                }

                std::string chosen = current->data(ID).toString().toStdString();

                if (dirty()) {
                    auto answer = ask(this, tr("Unsaved Changes"), tr("Discard the changes to this role?"),
                        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);

                    if (!answer) {
                        return;
                    }

                    if (*answer != QMessageBox::Discard) {
                        QSignalBlocker blocker { roles_ };
                        roles_->setCurrentItem(previous);
                        return;
                    }
                }

                role_id_ = std::move(chosen);
                footer_->set_status({ });
                update_buttons();
                load();
            });

            connect(create_, &QPushButton::clicked, this, [this] { create(); });
            connect(delete_, &QPushButton::clicked, this, [this] { remove(); });
            connect(up_, &QPushButton::clicked, this, [this] { move(1); });
            connect(down_, &QPushButton::clicked, this, [this] { move(-1); });
            connect(footer_, &EditFooter::reset, this, [this] { load(); });
            connect(footer_, &EditFooter::apply, this, [this] { apply(); });
        }

        void set_state(const GuildStatePtr& state) override
        {
            bool fresh = !state_ || !dirty();
            state_ = state;

            if (!created_.empty() && std::ranges::contains(state_->roles, created_, &core::Role::id) && fresh) {
                role_id_ = std::exchange(created_, { });
            }

            if (role() == nullptr) {
                role_id_ = state_->roles.empty() ? std::string { } : state_->roles.front().id;
                fresh = true;
            }

            fill();
            update_buttons();

            if (fresh) {
                load();
            } else {
                edited();
            }
        }

    private:
        QWidget* build_editor()
        {
            auto* editor = new QWidget { this };

            name_ = new QLineEdit { editor };
            name_->setMaxLength(100);

            color_ = new QPushButton { editor };
            clear_color_ = new QPushButton { tr("No Color"), editor };

            auto* colors = new QHBoxLayout;
            colors->addWidget(color_);
            colors->addWidget(clear_color_);
            colors->addStretch();

            auto* layout = new QVBoxLayout { editor };
            layout->setContentsMargins(12, 12, 12, 12);
            layout->addWidget(caption(tr("Role Name"), editor));
            layout->addWidget(name_);
            layout->addSpacing(8);
            layout->addWidget(caption(tr("Color"), editor));
            layout->addLayout(colors);
            layout->addSpacing(8);

            auto add_group = [&](const QString& title, const QString& note, auto begin, auto end) {
                layout->addSpacing(8);
                layout->addWidget(caption(title, editor));

                if (!note.isEmpty()) {
                    layout->addWidget(muted_label(note, editor));
                }

                for (auto it = begin; it != end; ++it) {
                    auto* box = new QCheckBox { QCoreApplication::translate("GuildSettings", it->name), editor };
                    QLabel* description = muted_label(QCoreApplication::translate("GuildSettings", it->description), editor);
                    description->setContentsMargins(24, 0, 0, 4);

                    layout->addWidget(box);
                    layout->addWidget(description);
                    boxes_.at(next_box_++) = box;

                    connect(box, &QCheckBox::toggled, this, [this] { edited(); });
                }
            };

            add_group(tr("Guild Permissions"), { }, guild_permission_texts().begin(), guild_permission_texts().end());
            auto text_end = channel_permission_texts().begin() + TEXT_CHANNEL_PERMISSIONS;

            add_group(tr("Text Channel Permissions"), tr("Each channel can allow or deny these for the role."), channel_permission_texts().begin(),
                text_end);
            add_group(tr("Voice Channel Permissions"), { }, text_end, channel_permission_texts().end());

            layout->addStretch();

            connect(name_, &QLineEdit::textEdited, this, [this] { edited(); });

            connect(color_, &QPushButton::clicked, this, [this] {
                QColor initial = color_value_ == 0 ? QColor { Qt::white } : QColor::fromRgb(static_cast<QRgb>(color_value_));
                QColor chosen = QColorDialog::getColor(initial, this, tr("Role Color"));

                if (chosen.isValid()) {
                    set_color(static_cast<int>(chosen.rgb() & 0xFFFFFFu));
                    edited();
                }
            });

            connect(clear_color_, &QPushButton::clicked, this, [this] {
                set_color(0);
                edited();
            });

            return editor;
        }

        [[nodiscard]] const core::Role* role() const
        {
            if (!state_) {
                return nullptr;
            }

            auto found = std::ranges::find(state_->roles, role_id_, &core::Role::id);
            return found == state_->roles.end() ? nullptr : &*found;
        }

        [[nodiscard]] int custom_roles() const
        {
            return static_cast<int>(std::ranges::count_if(state_->roles, [](const core::Role& item) { return !item.is_everyone; }));
        }

        [[nodiscard]] core::GuildPermissions checked() const
        {
            core::GuildPermissions permissions;
            auto texts = all_permissions();

            for (std::size_t index = 0; index < PERMISSIONS; ++index) {
                permissions.*texts.at(index)->flag = boxes_.at(index)->isChecked();
            }

            return permissions;
        }

        [[nodiscard]] bool dirty() const
        {
            const core::Role* current = role();
            return current != nullptr
                && (name_->text() != QString::fromStdString(current->name) || color_value_ != current->color || !same(checked(), current->permissions));
        }

        void set_color(int color)
        {
            color_value_ = color;
            color_->setIcon(color_swatch(color));
            color_->setText(color == 0 ? tr("Choose…") : QColor::fromRgb(static_cast<QRgb>(color)).name().toUpper());
            clear_color_->setEnabled(color != 0 && color_->isEnabled());
        }

        void fill()
        {
            QSignalBlocker blocker { roles_ };
            roles_->clear();

            for (const auto& item : state_->roles) {
                auto* row = new QListWidgetItem { color_swatch(item.color), role_label(item), roles_ };
                row->setData(ID, QString::fromStdString(item.id));

                if (!outranks(*state_, item.position)) {
                    row->setForeground(palette().color(QPalette::PlaceholderText));
                    row->setToolTip(tr("Ranked at or above your highest role."));
                }

                if (item.id == role_id_) {
                    roles_->setCurrentItem(row);
                }
            }
        }

        void update_buttons()
        {
            const core::Role* current = role();
            bool manageable = current != nullptr && outranks(*state_, current->position);
            bool custom = manageable && !current->is_everyone;

            delete_->setEnabled(custom);
            up_->setEnabled(custom && current->position < custom_roles() && outranks(*state_, current->position + 1));
            down_->setEnabled(custom && current->position > 1);
        }

        void edited()
        {
            footer_->set_dirty(dirty());

            if (dirty()) {
                footer_->set_status({ });
            }
        }

        void load()
        {
            const core::Role* current = role();
            bool manageable = current != nullptr && outranks(*state_, current->position);

            name_->setText(current == nullptr ? QString { } : QString::fromStdString(current->name));
            name_->setReadOnly(!manageable || current->is_everyone);
            color_->setEnabled(manageable);
            set_color(current == nullptr ? 0 : current->color);

            auto texts = all_permissions();

            for (std::size_t index = 0; index < PERMISSIONS; ++index) {
                bool has = current != nullptr && current->permissions.*texts.at(index)->flag;
                QSignalBlocker blocker { boxes_.at(index) };
                boxes_.at(index)->setChecked(has);

                // A role can only gain permissions you have yourself.
                boxes_.at(index)->setEnabled(manageable && (has || state_->permissions.*texts.at(index)->flag));
            }

            footer_->set_dirty(false);
        }

        void apply()
        {
            const core::Role* current = role();

            if (current == nullptr) {
                return;
            }

            QString name = name_->text().trimmed();

            if (name.isEmpty()) {
                footer_->set_status(tr("The role needs a name."), true);
                return;
            }

            core::manage::UpdateRole update { .role_id = current->id, .name = { }, .color = { }, .position = { }, .permissions = { } };

            if (!current->is_everyone && name != QString::fromStdString(current->name)) {
                update.name = name.toStdString();
            }

            if (color_value_ != current->color) {
                update.color = color_value_;
            }

            if (!same(checked(), current->permissions)) {
                update.permissions = checked();
            }

            footer_->set_busy(true);
            footer_->set_status(tr("Saving…"));

            actions_.run(
                std::move(update),
                [this](const core::GuildActionResult&) {
                    footer_->set_busy(false);
                    footer_->set_status(tr("Saved."));
                },
                [this](const QString& message) {
                    footer_->set_busy(false);
                    footer_->set_status(message, true);
                });
        }

        void create()
        {
            bool accepted = false;
            QString name = QInputDialog::getText(this, tr("New Role"), tr("Role name:"), QLineEdit::Normal, { }, &accepted).trimmed();

            if (!accepted || name.isEmpty()) {
                return;
            }

            actions_.run(
                core::manage::CreateRole { .name = name.toStdString(), .color = 0, .permissions = { } },
                [this](const core::GuildActionResult& result) {
                    if (const auto* created = std::get_if<core::CreatedId>(&result)) {
                        created_ = created->id;
                    }
                },
                [this](const QString& message) { footer_->set_status(message, true); });
        }

        void remove()
        {
            const core::Role* current = role();

            if (current == nullptr) {
                return;
            }

            std::string id = current->id;
            auto answer = ask(this, tr("Delete Role"), tr("Delete the role %1? Members who have it lose it.").arg(role_label(*current)),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);

            if (answer != QMessageBox::Yes) {
                return;
            }

            actions_.run(
                core::manage::DeleteRole { std::move(id) },
                [this](const core::GuildActionResult&) { footer_->set_status(tr("Deleted.")); },
                [this](const QString& message) { footer_->set_status(message, true); });
        }

        void move(int step)
        {
            const core::Role* current = role();

            if (current == nullptr) {
                return;
            }

            up_->setEnabled(false);
            down_->setEnabled(false);

            actions_.run(
                core::manage::UpdateRole { .role_id = current->id, .name = { }, .color = { }, .position = current->position + step, .permissions = { } },
                [](const core::GuildActionResult&) { },
                [this](const QString& message) {
                    footer_->set_status(message, true);
                    update_buttons();
                });
        }

        GuildStatePtr state_;
        std::string role_id_;
        std::string created_;
        int color_value_ = 0;

        QListWidget* roles_ = nullptr;
        QPushButton* create_ = nullptr;
        QPushButton* delete_ = nullptr;
        QPushButton* up_ = nullptr;
        QPushButton* down_ = nullptr;
        QLineEdit* name_ = nullptr;
        QPushButton* color_ = nullptr;
        QPushButton* clear_color_ = nullptr;
        std::array<QCheckBox*, PERMISSIONS> boxes_ { };
        std::size_t next_box_ = 0;
        EditFooter* footer_ = nullptr;
    };

} // namespace

GuildPage* roles_page(GuildActions& actions, QWidget* parent)
{
    return new RolesPage { actions, parent };
}

} // namespace binguschat::ui
