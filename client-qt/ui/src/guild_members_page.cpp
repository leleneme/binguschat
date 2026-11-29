// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "avatar.hpp"
#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "message_model.hpp"
#include "settings_common.hpp"
#include "sidebar_lists.hpp"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>

namespace binguschat::ui {

namespace {

    constexpr int ROLE_ID = Qt::UserRole + 1;
    constexpr int CHANGEABLE = Qt::UserRole + 2;
    constexpr int SEARCH = Qt::UserRole + 10;

    class MembersPage : public GuildPage {
    public:
        MembersPage(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QWidget* parent)
            : GuildPage { actions, parent }
            , avatars_ { avatars }
            , own_avatar_ { std::move(own_avatar) }
        {
            auto* content = new QWidget { this };

            filter_ = new QLineEdit { content };
            filter_->setPlaceholderText(tr("Search members"));
            filter_->setClearButtonEnabled(true);

            model_ = new QStandardItemModel { this };
            proxy_ = new QSortFilterProxyModel { this };
            proxy_->setSourceModel(model_);
            proxy_->setFilterRole(SEARCH);
            proxy_->setFilterCaseSensitivity(Qt::CaseInsensitive);

            members_ = new QListView { content };
            members_->setModel(proxy_);
            members_->setItemDelegate(new MemberDelegate { avatars, [this](const QString& member_id) { return own_picture(member_id); }, members_ });
            members_->setEditTriggers(QAbstractItemView::NoEditTriggers);
            members_->setUniformItemSizes(true);

            partial_ = muted_label(tr("This guild has more members than the client loads at once; some are not listed."), content);

            auto* left = new QVBoxLayout;
            left->addWidget(filter_);
            left->addWidget(members_, 1);
            left->addWidget(partial_);

            avatar_ = new AvatarWidget { 48, content };
            name_ = heading({ }, content, 1.2);
            details_ = muted_label({ }, content);

            auto* who_text = new QVBoxLayout;
            who_text->setSpacing(2);
            who_text->addWidget(name_);
            who_text->addWidget(details_);

            auto* who = new QHBoxLayout;
            who->setSpacing(12);
            who->addWidget(avatar_, 0, Qt::AlignTop);
            who->addLayout(who_text, 1);

            roles_ = new QListWidget { content };
            roles_->setItemDelegate(new RowDelegate { roles_ });
            roles_note_ = muted_label({ }, content);

            kick_ = new QPushButton { tr("Kick…"), content };
            ban_ = new QPushButton { tr("Ban…"), content };
            status_ = muted_label({ }, content);

            auto* actions_row = new QHBoxLayout;
            actions_row->addWidget(status_, 1);
            actions_row->addWidget(kick_);
            actions_row->addWidget(ban_);

            auto* right = new QVBoxLayout;
            right->addLayout(who);
            right->addSpacing(8);
            right->addWidget(caption(tr("Roles"), content));
            right->addWidget(roles_, 1);
            right->addWidget(roles_note_);
            right->addLayout(actions_row);

            auto* layout = new QHBoxLayout { content };
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(16);
            layout->addLayout(left, 1);
            layout->addLayout(right, 1);

            auto* page_layout = new QVBoxLayout { this };
            page_layout->setContentsMargins(0, 0, 0, 0);
            page_layout->addWidget(filled_page(tr("Members"), content, this));

            connect(filter_, &QLineEdit::textChanged, proxy_, &QSortFilterProxyModel::setFilterFixedString);

            connect(members_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
                member_id_ = current.data(MEMBER_ID).toString().toStdString();
                status_->clear();
                show_member();
            });

            connect(roles_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) { role_toggled(item); });
            // Pictures arrive after the rows that asked for them were painted.
            connect(&avatars_, &AvatarStore::changed, this, [this] {
                members_->viewport()->update();
                show_avatar();
            });

            connect(kick_, &QPushButton::clicked, this, [this] { kick(); });
            connect(ban_, &QPushButton::clicked, this, [this] { ban(); });
        }

        void set_state(const GuildStatePtr& state) override
        {
            state_ = state;
            fill();
            partial_->setVisible(!state_->members_complete);
            show_member();
        }

    private:
        [[nodiscard]] QString own_picture(const QString& member_id) const
        {
            return state_ && member_id.toStdString() == state_->self.id ? own_avatar_() : QString { };
        }

        void show_avatar()
        {
            const core::Member* shown = member();

            if (shown == nullptr) {
                avatar_->set_avatar({ }, { }, { });
                return;
            }

            QString id = QString::fromStdString(shown->id);
            QString file = own_picture(id);

            if (file.isEmpty() && shown->avatar) {
                file = avatars_.file(QString::fromStdString(shown->issuer), QString::fromStdString(*shown->avatar));
            }

            avatar_->set_avatar(file, member_name(*shown), id);
        }

        [[nodiscard]] const core::Member* member() const
        {
            return state_ && !member_id_.empty() ? find_member(*state_, member_id_) : nullptr;
        }

        [[nodiscard]] bool can_act_on(const core::Member& target) const
        {
            return target.id != state_->self.id && !target.is_owner && outranks(*state_, member_rank(*state_, target));
        }

        void fill()
        {
            QSignalBlocker blocker { members_->selectionModel() };
            std::vector<const core::Member*> sorted;

            for (const auto& item : state_->members) {
                sorted.push_back(&item);
            }

            std::ranges::sort(sorted, [](const core::Member* a, const core::Member* b) {
                return member_name(*a).compare(member_name(*b), Qt::CaseInsensitive) < 0;
            });

            model_->clear();
            QStandardItem* selected = nullptr;

            for (const core::Member* item : sorted) {
                QString name = member_name(*item);
                QString username = item->username ? QString::fromStdString(*item->username) : QString { };

                auto* row = new QStandardItem { name };
                row->setData(QString::fromStdString(item->id), MEMBER_ID);
                row->setData(QString::fromStdString(item->issuer), MEMBER_ISSUER);
                row->setData(item->avatar ? QString::fromStdString(*item->avatar) : QString { }, MEMBER_AVATAR);
                row->setData(name + QLatin1Char(' ') + username, SEARCH);

                if (int color = top_color(*item); color != 0) {
                    row->setForeground(QColor::fromRgb(static_cast<QRgb>(color)));
                }

                model_->appendRow(row);

                if (item->id == member_id_) {
                    selected = row;
                }
            }

            if (selected == nullptr && model_->rowCount() > 0) {
                selected = model_->item(0);
                member_id_ = selected->data(MEMBER_ID).toString().toStdString();
            }

            if (selected != nullptr) {
                members_->setCurrentIndex(proxy_->mapFromSource(selected->index()));
            } else {
                member_id_.clear();
            }
        }

        [[nodiscard]] int top_color(const core::Member& item) const
        {
            for (const auto& role : state_->roles) {
                if (!role.is_everyone && role.color != 0 && std::ranges::contains(item.role_ids, role.id)) {
                    return role.color;
                }
            }

            return 0;
        }

        void show_member()
        {
            const core::Member* shown = member();

            QSignalBlocker blocker { roles_ };
            roles_->clear();

            show_avatar();

            if (shown == nullptr) {
                name_->setText(tr("No member selected"));
                details_->clear();
                roles_note_->clear();
                kick_->setEnabled(false);
                ban_->setEnabled(false);
                return;
            }

            name_->setText(member_name(*shown));

            QStringList details;

            if (shown->username) {
                details << QStringLiteral("@") + QString::fromStdString(*shown->username);
            }

            if (shown->is_owner) {
                details << tr("owner");
            }

            if (shown->joined_at) {
                auto joined = QDateTime::fromMSecsSinceEpoch(shown->joined_at->time_since_epoch().count());
                details << tr("joined %1").arg(QLocale { }.toString(joined.date(), QLocale::ShortFormat));
            }

            details_->setText(details.join(QStringLiteral(" · ")));

            // Your own roles too, as long as each is below your highest.
            bool reachable = shown->id == state_->self.id || can_act_on(*shown);
            bool manage = state_->permissions.manage_roles && reachable;

            for (const auto& role : state_->roles) {
                if (role.is_everyone) {
                    continue;
                }

                auto* row = new QListWidgetItem { color_swatch(role.color), role_label(role), roles_ };
                row->setData(ROLE_ID, QString::fromStdString(role.id));
                row->setCheckState(std::ranges::contains(shown->role_ids, role.id) ? Qt::Checked : Qt::Unchecked);

                row->setData(CHANGEABLE, manage && outranks(*state_, role.position));
            }

            if (!state_->permissions.manage_roles) {
                roles_note_->setText(tr("Assigning roles needs the Manage Roles permission."));
            } else if (!reachable) {
                roles_note_->setText(tr("Their highest role is at or above yours."));
            } else if (!state_->self.is_owner) {
                roles_note_->setText(tr("Roles at or above your highest cannot be given or taken."));
            } else {
                roles_note_->clear();
            }

            enable_roles(busy_ == 0);

            kick_->setEnabled(state_->permissions.kick_members && can_act_on(*shown));
            ban_->setEnabled(state_->permissions.ban_members && can_act_on(*shown));
        }

        void role_toggled(QListWidgetItem* item)
        {
            const core::Member* shown = member();

            if (shown == nullptr) {
                return;
            }

            std::vector<std::string> role_ids;

            for (int row = 0; row < roles_->count(); ++row) {
                if (roles_->item(row)->checkState() == Qt::Checked) {
                    role_ids.push_back(roles_->item(row)->data(ROLE_ID).toString().toStdString());
                }
            }

            ++busy_;
            status_->setText(item->checkState() == Qt::Checked ? tr("Adding %1…").arg(item->text()) : tr("Removing %1…").arg(item->text()));
            enable_roles(false);

            actions_.run(
                core::manage::SetMemberRoles { shown->id, std::move(role_ids) },
                [this](const core::GuildActionResult&) {
                    --busy_;
                    status_->clear();
                    enable_roles(busy_ == 0);
                },
                [this](const QString& message) {
                    --busy_;
                    show_member();
                    status_->setText(message);
                });
        }

        // While a change runs, the boxes wait for it.
        void enable_roles(bool enabled)
        {
            QSignalBlocker blocker { roles_ };

            for (int row = 0; row < roles_->count(); ++row) {
                QListWidgetItem* item = roles_->item(row);
                bool on = enabled && item->data(CHANGEABLE).toBool();
                item->setFlags(on ? Qt::ItemIsUserCheckable | Qt::ItemIsEnabled : Qt::ItemIsUserCheckable);
            }
        }

        void kick()
        {
            const core::Member* shown = member();

            if (shown == nullptr) {
                return;
            }

            QString name = member_name(*shown);
            std::string id = shown->id;
            auto answer = ask(this, tr("Kick Member"), tr("Kick %1 from the guild? They can join again.").arg(name), QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel);

            if (answer != QMessageBox::Yes) {
                return;
            }

            status_->setText(tr("Kicking %1…").arg(name));

            actions_.run(
                core::manage::KickMember { std::move(id) },
                [this, name](const core::GuildActionResult&) { status_->setText(tr("%1 was kicked.").arg(name)); },
                [this](const QString& message) { status_->setText(message); });
        }

        void ban()
        {
            const core::Member* shown = member();

            if (shown == nullptr) {
                return;
            }

            QString name = member_name(*shown);
            std::string id = shown->id;
            bool accepted = false;
            QString reason = QInputDialog::getText(this, tr("Ban Member"),
                tr("Ban %1 from the guild? They cannot join again until the ban is lifted.\n\nReason (optional):").arg(name), QLineEdit::Normal,
                { }, &accepted)
                                 .trimmed();

            if (!accepted) {
                return;
            }

            status_->setText(tr("Banning %1…").arg(name));

            actions_.run(
                core::manage::BanMember { std::move(id), reason.isEmpty() ? std::nullopt : std::optional { reason.toStdString() } },
                [this, name](const core::GuildActionResult&) { status_->setText(tr("%1 was banned.").arg(name)); },
                [this](const QString& message) { status_->setText(message); });
        }

        AvatarStore& avatars_;
        std::function<QString()> own_avatar_;
        GuildStatePtr state_;
        std::string member_id_;
        int busy_ = 0;

        QLineEdit* filter_ = nullptr;
        QStandardItemModel* model_ = nullptr;
        QSortFilterProxyModel* proxy_ = nullptr;
        QListView* members_ = nullptr;
        QLabel* partial_ = nullptr;
        AvatarWidget* avatar_ = nullptr;
        QLabel* name_ = nullptr;
        QLabel* details_ = nullptr;
        QListWidget* roles_ = nullptr;
        QLabel* roles_note_ = nullptr;
        QPushButton* kick_ = nullptr;
        QPushButton* ban_ = nullptr;
        QLabel* status_ = nullptr;
    };

} // namespace

GuildPage* members_page(GuildActions& actions, AvatarStore& avatars, std::function<QString()> own_avatar, QWidget* parent)
{
    return new MembersPage { actions, avatars, std::move(own_avatar), parent };
}

} // namespace binguschat::ui
