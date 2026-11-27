// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "settings_common.hpp"

#include <QButtonGroup>
#include <QLineEdit>
#include <QRadioButton>
#include <QVBoxLayout>

#include <array>

namespace binguschat::ui {

namespace {

    struct Mode {
        const char* value;
        const char* name;
        const char* description;
    };

    constexpr std::array<Mode, 3> MODES { {
        { "open", QT_TRANSLATE_NOOP("GuildSettings", "Open"),
            QT_TRANSLATE_NOOP("GuildSettings", "Anyone whose ID server the guild accepts can join.") },
        { "invite_only", QT_TRANSLATE_NOOP("GuildSettings", "Invite only"),
            QT_TRANSLATE_NOOP("GuildSettings", "People need an invite to join.") },
        { "closed", QT_TRANSLATE_NOOP("GuildSettings", "Closed"),
            QT_TRANSLATE_NOOP("GuildSettings", "Nobody new can join, even with an invite.") },
    } };

    class OverviewPage : public GuildPage {
    public:
        OverviewPage(GuildActions& actions, QWidget* parent)
            : GuildPage { actions, parent }
        {
            auto* form = new QWidget { this };

            name_ = new QLineEdit { form };
            name_->setMaxLength(100);

            modes_ = new QButtonGroup { form };
            auto* mode_list = new QVBoxLayout;
            mode_list->setSpacing(2);

            for (std::size_t index = 0; index < MODES.size(); ++index) {
                auto* button = new QRadioButton { tr(MODES[index].name), form };
                modes_->addButton(button, static_cast<int>(index));
                mode_list->addWidget(button);

                QLabel* description = muted_label(tr(MODES[index].description), form);
                description->setContentsMargins(24, 0, 0, 6);
                mode_list->addWidget(description);
            }

            owner_ = plain_label({ }, form);
            address_ = plain_label({ }, form);
            address_->setTextInteractionFlags(Qt::TextSelectableByMouse);
            read_only_ = muted_label(tr("Only members with the Manage Guild permission can change these."), form);

            footer_ = new EditFooter { form };

            auto* layout = new QVBoxLayout { form };
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(8);
            layout->addWidget(caption(tr("Guild Name"), form));
            layout->addWidget(name_);
            layout->addSpacing(12);
            layout->addWidget(caption(tr("Who Can Join"), form));
            layout->addLayout(mode_list);
            layout->addSpacing(12);
            layout->addWidget(caption(tr("Owner"), form));
            layout->addWidget(owner_);
            layout->addSpacing(4);
            layout->addWidget(caption(tr("Address"), form));
            layout->addWidget(address_);
            layout->addSpacing(12);
            layout->addWidget(read_only_);
            layout->addWidget(footer_);

            auto* page_layout = new QVBoxLayout { this };
            page_layout->setContentsMargins(0, 0, 0, 0);
            page_layout->addWidget(titled_page(tr("Overview"), form, this));

            connect(name_, &QLineEdit::textEdited, this, [this] { edited(); });
            connect(modes_, &QButtonGroup::idClicked, this, [this] { edited(); });
            connect(footer_, &EditFooter::reset, this, [this] { load(); });
            connect(footer_, &EditFooter::apply, this, [this] { apply(); });
        }

        void set_state(const GuildStatePtr& state) override
        {
            bool fresh = !state_ || !dirty();
            state_ = state;

            bool editable = state->permissions.manage_guild;
            name_->setReadOnly(!editable);

            for (QAbstractButton* button : modes_->buttons()) {
                button->setEnabled(editable);
            }

            footer_->setVisible(editable);
            read_only_->setVisible(!editable);

            owner_->setText(state->owner_member_id ? member_label(state.get(), state->owner_member_id) : tr("Nobody yet"));
            address_->setText(QString::fromStdString(state->origin));

            if (fresh) {
                load();
            } else {
                footer_->set_dirty(dirty());
            }
        }

    private:
        [[nodiscard]] int mode_index(const std::string& mode) const
        {
            for (std::size_t index = 0; index < MODES.size(); ++index) {
                if (mode == MODES[index].value) {
                    return static_cast<int>(index);
                }
            }

            return -1;
        }

        [[nodiscard]] bool dirty() const
        {
            return state_ && (name_->text() != QString::fromStdString(state_->name) || modes_->checkedId() != mode_index(state_->membership_mode));
        }

        void edited()
        {
            footer_->set_dirty(dirty());
            footer_->set_status({ });
        }

        void load()
        {
            if (!state_) {
                return;
            }

            name_->setText(QString::fromStdString(state_->name));

            if (QAbstractButton* button = modes_->button(mode_index(state_->membership_mode))) {
                button->setChecked(true);
            }

            footer_->set_dirty(false);
        }

        void apply()
        {
            core::manage::UpdateGuild update;
            QString name = name_->text().trimmed();

            if (name.isEmpty()) {
                footer_->set_status(tr("The guild needs a name."), true);
                return;
            }

            if (name != QString::fromStdString(state_->name)) {
                update.name = name.toStdString();
            }

            if (int mode = modes_->checkedId(); mode >= 0 && mode != mode_index(state_->membership_mode)) {
                update.membership_mode = MODES.at(static_cast<std::size_t>(mode)).value;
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

        GuildStatePtr state_;
        QLineEdit* name_ = nullptr;
        QButtonGroup* modes_ = nullptr;
        QLabel* owner_ = nullptr;
        QLabel* address_ = nullptr;
        QLabel* read_only_ = nullptr;
        EditFooter* footer_ = nullptr;
    };

} // namespace

GuildPage* overview_page(GuildActions& actions, QWidget* parent)
{
    return new OverviewPage { actions, parent };
}

} // namespace binguschat::ui
