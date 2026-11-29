// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "settings_common.hpp"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <array>
#include <chrono>

namespace binguschat::ui {

namespace {

    constexpr int ID = Qt::UserRole + 1;

    QString when(core::WallTime time)
    {
        return date_text(QDateTime::fromMSecsSinceEpoch(time.time_since_epoch().count()));
    }

    QTreeWidget* table(const QStringList& headers, QWidget* parent)
    {
        auto* tree = new QTreeWidget { parent };
        tree->setHeaderLabels(headers);
        tree->setRootIsDecorated(false);
        tree->setUniformRowHeights(true);
        tree->setAlternatingRowColors(true);
        tree->header()->setStretchLastSection(true);
        tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
        tree->header()->setMinimumSectionSize(120);
        return tree;
    }

    // A list loaded from the guild on demand, with its buttons and what the last request said.
    class ListPage : public GuildPage {
    public:
        ListPage(GuildActions& actions, const QString& title, const QStringList& headers, QWidget* parent)
            : GuildPage { actions, parent }
        {
            auto* content = new QWidget { this };

            tree_ = table(headers, content);
            status_ = muted_label({ }, content);
            refresh_ = new QPushButton { tr("Refresh"), content };

            buttons_ = new QHBoxLayout;
            buttons_->addWidget(status_, 1);
            buttons_->addWidget(refresh_);

            auto* layout = new QVBoxLayout { content };
            layout->setContentsMargins(0, 0, 0, 0);
            layout->addWidget(tree_, 1);
            layout->addLayout(buttons_);

            auto* page_layout = new QVBoxLayout { this };
            page_layout->setContentsMargins(0, 0, 0, 0);
            page_layout->addWidget(filled_page(title, content, this));

            connect(refresh_, &QPushButton::clicked, this, [this] { load(); });
            connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { selection_changed(); });
        }

        void set_state(const GuildStatePtr& state) override
        {
            state_ = state;
        }

        void shown() override
        {
            load();
        }

    protected:
        virtual void load() = 0;

        virtual void selection_changed() { }

        // Buttons go before Refresh.
        QPushButton* add_button(const QString& text)
        {
            auto* button = new QPushButton { text, this };
            buttons_->insertWidget(buttons_->count() - 1, button);
            return button;
        }

        [[nodiscard]] QString selected_id() const
        {
            QTreeWidgetItem* item = tree_->currentItem();
            return item == nullptr ? QString { } : item->data(0, ID).toString();
        }

        void set_loading(bool loading)
        {
            refresh_->setEnabled(!loading);

            if (loading) {
                status_->setText(tr("Loading…"));
            }
        }

        GuildStatePtr state_;
        QTreeWidget* tree_ = nullptr;
        QLabel* status_ = nullptr;

    private:
        QHBoxLayout* buttons_ = nullptr;
        QPushButton* refresh_ = nullptr;
    };

    // Choosing how many uses and how long a new invite gets.
    class InviteDialog : public QDialog {
    public:
        explicit InviteDialog(QWidget* parent)
            : QDialog { parent }
        {
            setWindowTitle(tr("Create Invite"));

            uses_ = new QSpinBox { this };
            uses_->setRange(1, 1000);
            uses_->setValue(1);

            expiry_ = new QComboBox { this };

            constexpr std::array<std::pair<int, const char*>, 7> CHOICES { {
                { 1800, QT_TRANSLATE_NOOP("GuildSettings", "30 minutes") },
                { 3600, QT_TRANSLATE_NOOP("GuildSettings", "1 hour") },
                { 6 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "6 hours") },
                { 12 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "12 hours") },
                { 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "1 day") },
                { 7 * 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "7 days") },
                { 30 * 24 * 3600, QT_TRANSLATE_NOOP("GuildSettings", "30 days") },
            } };

            for (const auto& [seconds, text] : CHOICES) {
                expiry_->addItem(QCoreApplication::translate("GuildSettings", text), seconds);
            }

            expiry_->setCurrentIndex(5);

            auto* buttons = new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this };
            buttons->button(QDialogButtonBox::Ok)->setText(tr("Create"));

            auto* form = new QFormLayout;
            form->addRow(tr("Uses:"), uses_);
            form->addRow(tr("Expires after:"), expiry_);

            auto* layout = new QVBoxLayout { this };
            layout->addLayout(form);
            layout->addWidget(muted_label(tr("Invites never give roles."), this));
            layout->addWidget(buttons);

            connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        }

        [[nodiscard]] core::manage::CreateInvite invite() const
        {
            return { .max_uses = uses_->value(), .expires_in = std::chrono::seconds { expiry_->currentData().toInt() } };
        }

    private:
        QSpinBox* uses_ = nullptr;
        QComboBox* expiry_ = nullptr;
    };

    // False when the parent went away while the code was shown.
    bool show_invite_code(QWidget* parent, const QString& origin, const core::CreatedInvite& invite)
    {
        Child child { new QDialog { parent } };
        QDialog& dialog = *child.get();
        dialog.setWindowTitle(GuildPage::tr("Invite Created"));

        auto* address = new QLineEdit { origin, &dialog };
        address->setReadOnly(true);

        auto* code = new QLineEdit { QString::fromStdString(invite.code), &dialog };
        code->setReadOnly(true);
        code->setMinimumWidth(320);

        auto* copy = new QPushButton { GuildPage::tr("Copy Code"), &dialog };
        auto* buttons = new QDialogButtonBox { QDialogButtonBox::Close, &dialog };

        auto* code_row = new QHBoxLayout;
        code_row->addWidget(code, 1);
        code_row->addWidget(copy);

        auto* form = new QFormLayout;
        form->addRow(GuildPage::tr("Guild address:"), address);
        form->addRow(GuildPage::tr("Invite code:"), code_row);

        auto* layout = new QVBoxLayout { &dialog };
        layout->addWidget(muted_label(GuildPage::tr("Give both to the person you invite; they enter them under Join Guild. "
                                                    "The code is shown only now."),
            &dialog));
        layout->addLayout(form);
        layout->addWidget(buttons);

        QObject::connect(copy, &QPushButton::clicked, &dialog, [code, copy] {
            QApplication::clipboard()->setText(code->text());
            copy->setText(GuildPage::tr("Copied"));
        });

        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        return child.exec().has_value();
    }

    class InvitesPage : public ListPage {
    public:
        InvitesPage(GuildActions& actions, QWidget* parent)
            : ListPage { actions, tr("Invites"), { tr("Created By"), tr("Uses Left"), tr("Expires"), tr("Created") }, parent }
        {
            create_ = add_button(tr("Create Invite…"));
            revoke_ = add_button(tr("Revoke"));
            revoke_->setEnabled(false);

            connect(create_, &QPushButton::clicked, this, [this] { create(); });
            connect(revoke_, &QPushButton::clicked, this, [this] { revoke(); });
        }

    private:
        void load() override
        {
            set_loading(true);

            actions_.run(
                core::manage::ListInvites { },
                [this](const core::GuildActionResult& result) {
                    set_loading(false);
                    tree_->clear();

                    const auto* invites = std::get_if<std::vector<core::Invite>>(&result);

                    if (invites == nullptr) {
                        return;
                    }

                    for (const auto& invite : *invites) {
                        auto* row = new QTreeWidgetItem { tree_,
                            { member_label(state_.get(), invite.created_by_member_id), QString::number(invite.remaining_uses), when(invite.expires_at),
                                when(invite.created_at) } };
                        row->setData(0, ID, QString::fromStdString(invite.id));
                    }

                    status_->setText(invites->empty() ? tr("No invites can be used right now.") : tr("%n usable invite(s).", nullptr, static_cast<int>(invites->size())));
                },
                [this](const QString& message) {
                    set_loading(false);
                    status_->setText(message);
                });
        }

        void selection_changed() override
        {
            revoke_->setEnabled(!selected_id().isEmpty());
        }

        void create()
        {
            Child dialog { new InviteDialog { this } };

            if (dialog.exec() != QDialog::Accepted) {
                return;
            }

            actions_.run(
                dialog->invite(),
                [this](const core::GuildActionResult& result) {
                    const auto* created = std::get_if<core::CreatedInvite>(&result);

                    if (created != nullptr && !show_invite_code(this, actions_.origin(), *created)) {
                        return;
                    }

                    load();
                },
                [this](const QString& message) { status_->setText(message); });
        }

        void revoke()
        {
            QString id = selected_id();

            if (id.isEmpty()
                || ask(this, tr("Revoke Invite"), tr("Revoke this invite? Nobody can use it after this."), QMessageBox::Yes | QMessageBox::Cancel,
                       QMessageBox::Cancel)
                    != QMessageBox::Yes) {
                return;
            }

            actions_.run(
                core::manage::RevokeInvite { id.toStdString() },
                [this](const core::GuildActionResult&) { load(); },
                [this](const QString& message) { status_->setText(message); });
        }

        QPushButton* create_ = nullptr;
        QPushButton* revoke_ = nullptr;
    };

    class BansPage : public ListPage {
    public:
        BansPage(GuildActions& actions, QWidget* parent)
            : ListPage { actions, tr("Bans"), { tr("Member"), tr("Reason"), tr("Banned By"), tr("Date") }, parent }
        {
            unban_ = add_button(tr("Lift Ban"));
            unban_->setEnabled(false);

            connect(unban_, &QPushButton::clicked, this, [this] { unban(); });
        }

    private:
        void load() override
        {
            set_loading(true);

            actions_.run(
                core::manage::ListBans { },
                [this](const core::GuildActionResult& result) {
                    set_loading(false);
                    tree_->clear();

                    const auto* bans = std::get_if<std::vector<core::Ban>>(&result);

                    if (bans == nullptr) {
                        return;
                    }

                    for (const auto& ban : *bans) {
                        auto name = ban.display_name ? ban.display_name : ban.username;
                        auto* row = new QTreeWidgetItem { tree_,
                            { member_label(nullptr, ban.member_id, name), QString::fromStdString(ban.reason.value_or("")),
                                member_label(state_.get(), ban.created_by_member_id), when(ban.created_at) } };
                        row->setData(0, ID, QString::fromStdString(ban.member_id));

                        if (ban.username) {
                            row->setToolTip(0, QStringLiteral("@") + QString::fromStdString(*ban.username));
                        }
                    }

                    status_->setText(bans->empty() ? tr("Nobody is banned.") : tr("%n ban(s).", nullptr, static_cast<int>(bans->size())));
                },
                [this](const QString& message) {
                    set_loading(false);
                    status_->setText(message);
                });
        }

        void selection_changed() override
        {
            unban_->setEnabled(!selected_id().isEmpty());
        }

        void unban()
        {
            QTreeWidgetItem* item = tree_->currentItem();

            if (item == nullptr) {
                return;
            }

            // The list may reload while the question is open.
            std::string id = selected_id().toStdString();

            if (ask(this, tr("Lift Ban"), tr("Lift the ban on %1? They can join again as the guild's membership mode allows.").arg(item->text(0)),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                != QMessageBox::Yes) {
                return;
            }

            actions_.run(
                core::manage::UnbanMember { std::move(id) },
                [this](const core::GuildActionResult&) { load(); },
                [this](const QString& message) { status_->setText(message); });
        }

        QPushButton* unban_ = nullptr;
    };

    QString action_text(const std::string& action)
    {
        static const QHash<QString, const char*> TEXTS {
            { QStringLiteral("member.join"), QT_TRANSLATE_NOOP("GuildSettings", "joined") },
            { QStringLiteral("member.leave"), QT_TRANSLATE_NOOP("GuildSettings", "left") },
            { QStringLiteral("member.kick"), QT_TRANSLATE_NOOP("GuildSettings", "kicked") },
            { QStringLiteral("member.ban"), QT_TRANSLATE_NOOP("GuildSettings", "banned") },
            { QStringLiteral("member.unban"), QT_TRANSLATE_NOOP("GuildSettings", "lifted the ban on") },
            { QStringLiteral("member.roles"), QT_TRANSLATE_NOOP("GuildSettings", "changed the roles of") },
            { QStringLiteral("role.create"), QT_TRANSLATE_NOOP("GuildSettings", "created the role") },
            { QStringLiteral("role.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the role") },
            { QStringLiteral("role.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted the role") },
            { QStringLiteral("channel.create"), QT_TRANSLATE_NOOP("GuildSettings", "created the channel") },
            { QStringLiteral("channel.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the channel") },
            { QStringLiteral("channel.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted the channel") },
            { QStringLiteral("channel.override"), QT_TRANSLATE_NOOP("GuildSettings", "changed a role's permissions in") },
            { QStringLiteral("voice.mute"), QT_TRANSLATE_NOOP("GuildSettings", "muted") },
            { QStringLiteral("voice.unmute"), QT_TRANSLATE_NOOP("GuildSettings", "unmuted") },
            { QStringLiteral("voice.disconnect"), QT_TRANSLATE_NOOP("GuildSettings", "disconnected from voice") },
            { QStringLiteral("message.delete"), QT_TRANSLATE_NOOP("GuildSettings", "deleted a message by") },
            { QStringLiteral("guild.update"), QT_TRANSLATE_NOOP("GuildSettings", "changed the guild settings") },
            { QStringLiteral("invite.create"), QT_TRANSLATE_NOOP("GuildSettings", "created an invite") },
            { QStringLiteral("invite.revoke"), QT_TRANSLATE_NOOP("GuildSettings", "revoked an invite") },
        };

        QString key = QString::fromStdString(action);

        // The local operator's commands are recorded under "ctl.".
        if (key.startsWith(QStringLiteral("ctl."))) {
            key = key.mid(4);
        }

        auto found = TEXTS.find(key);
        return found == TEXTS.end() ? QString::fromStdString(action) : QCoreApplication::translate("GuildSettings", found.value());
    }

    class AuditPage : public ListPage {
    public:
        AuditPage(GuildActions& actions, QWidget* parent)
            : ListPage { actions, tr("Audit Log"), { tr("Date"), tr("Member"), tr("Action"), tr("Target") }, parent }
        {
            older_ = add_button(tr("Load Older"));
            older_->setEnabled(false);

            connect(older_, &QPushButton::clicked, this, [this] { fetch(false); });
        }

    private:
        void load() override
        {
            fetch(true);
        }

        void fetch(bool fresh)
        {
            set_loading(true);
            older_->setEnabled(false);

            std::optional<std::string> before;

            if (!fresh && tree_->topLevelItemCount() > 0) {
                before = tree_->topLevelItem(tree_->topLevelItemCount() - 1)->data(0, ID).toString().toStdString();
            }

            actions_.run(
                core::manage::ListAudit { before },
                [this, fresh](const core::GuildActionResult& result) {
                    set_loading(false);

                    if (fresh) {
                        tree_->clear();
                    }

                    const auto* page = std::get_if<core::AuditPage>(&result);

                    if (page == nullptr) {
                        return;
                    }

                    for (const auto& entry : page->entries) {
                        auto* row = new QTreeWidgetItem { tree_,
                            { when(entry.created_at), member_label(state_.get(), entry.actor_member_id, entry.actor_name), action_text(entry.action),
                                target_text(entry) } };
                        row->setData(0, ID, QString::fromStdString(entry.id));
                        row->setToolTip(2, QString::fromStdString(entry.action));
                    }

                    older_->setEnabled(page->more);
                    status_->setText(tree_->topLevelItemCount() == 0 ? tr("Nothing recorded yet.") : QString { });
                },
                [this](const QString& message) {
                    set_loading(false);
                    status_->setText(message);
                });
        }

        [[nodiscard]] QString target_text(const core::AuditEntry& entry) const
        {
            QStringList parts;

            if (entry.target_member_id && entry.target_member_id != entry.actor_member_id) {
                parts << member_label(state_.get(), entry.target_member_id, entry.target_member_name);
            }

            if (entry.target_role_id) {
                parts << (entry.target_role_name ? QString::fromStdString(*entry.target_role_name) : tr("a deleted role"));
            }

            if (entry.target_channel_id) {
                parts << (entry.target_channel_name ? QStringLiteral("#") + QString::fromStdString(*entry.target_channel_name) : tr("a deleted channel"));
            }

            return parts.join(QStringLiteral(", "));
        }

        QPushButton* older_ = nullptr;
    };

} // namespace

GuildPage* invites_page(GuildActions& actions, QWidget* parent)
{
    return new InvitesPage { actions, parent };
}

GuildPage* bans_page(GuildActions& actions, QWidget* parent)
{
    return new BansPage { actions, parent };
}

GuildPage* audit_page(GuildActions& actions, QWidget* parent)
{
    return new AuditPage { actions, parent };
}

} // namespace binguschat::ui
