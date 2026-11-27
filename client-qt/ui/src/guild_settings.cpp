// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "guild_settings.hpp"

#include "guild_settings_common.hpp"
#include "guild_settings_pages.hpp"
#include "guild_store.hpp"
#include "settings_common.hpp"
#include "style.hpp"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QListWidget>
#include <QPainter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace binguschat::ui {

namespace {

    // Like the settings' sidebar: room at the sides, the selection inset from the edges.
    class InsetDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem inset = option;
            inset.rect.adjust(12, 1, -8, -1);
            QStyledItemDelegate::paint(painter, inset, index);
        }
    };

    // Which permission each section needs, in the order of the pages; none for the sections every
    // member can open.
    constexpr std::array<bool core::GuildPermissions::*, 7> NEEDS {
        nullptr,
        &core::GuildPermissions::manage_channels,
        &core::GuildPermissions::manage_roles,
        nullptr,
        &core::GuildPermissions::manage_invites,
        &core::GuildPermissions::ban_members,
        &core::GuildPermissions::manage_guild,
    };

    QString needs_text(bool core::GuildPermissions::* flag)
    {
        for (const auto& text : guild_permission_texts()) {
            if (text.flag == flag) {
                return GuildSettings::tr("Needs the %1 permission.").arg(QCoreApplication::translate("GuildSettings", text.name));
            }
        }

        return { };
    }

} // namespace

GuildSettings::GuildSettings(Bridge& bridge, GuildStore& store, AvatarStore& avatars, std::function<QString()> own_avatar, const QString& origin,
    QWidget* parent)
    : QDialog { parent }
    , store_ { store }
    , origin_ { origin }
{
    setObjectName("settings");
    resize(960, 660);
    setSizeGripEnabled(true);

    actions_ = new GuildActions { bridge, origin, this };

    auto* side = new QWidget { this };
    side->setObjectName("settings_side");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(220);

    side_name_ = heading({ }, side);
    side_origin_ = muted_label({ }, side);

    auto* who = new QVBoxLayout;
    who->setContentsMargins(16, 16, 16, 10);
    who->setSpacing(2);
    who->addWidget(side_name_);
    who->addWidget(side_origin_);

    sections_ = new QListWidget { side };
    sections_->setObjectName("sections");
    sections_->setItemDelegate(new InsetDelegate { sections_ });
    sections_->setFrameShape(QFrame::NoFrame);
    sections_->viewport()->setBackgroundRole(QPalette::Window);

    auto* side_layout = new QVBoxLayout { side };
    side_layout->setContentsMargins(0, 0, 0, 0);
    side_layout->setSpacing(0);
    side_layout->addLayout(who);
    side_layout->addWidget(rule(side));
    side_layout->addWidget(sections_, 1);

    auto* content = new QWidget { this };
    content->setAutoFillBackground(true);
    content->setBackgroundRole(QPalette::Base);

    pages_ = new QStackedWidget { content };

    auto* content_layout = new QHBoxLayout { content };
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->addWidget(pages_);

    auto* line = new QFrame { this };
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(side);
    layout->addWidget(line);
    layout->addWidget(content, 1);

    QFont caption_font = scaled_font(bold_font(sections_->font()), 0.8);

    auto add_caption = [&](const QString& text) {
        auto* item = new QListWidgetItem { text.toUpper(), sections_ };
        item->setFlags(Qt::NoItemFlags);
        item->setFont(caption_font);
        item->setSizeHint({ 0, 30 });
    };

    add_caption(tr("Guild"));
    add_page(tr("Overview"), overview_page(*actions_, pages_));
    add_page(tr("Channels"), channels_page(*actions_, pages_));
    add_page(tr("Roles"), roles_page(*actions_, pages_));
    add_caption(tr("People"));
    add_page(tr("Members"), members_page(*actions_, avatars, std::move(own_avatar), pages_));
    add_page(tr("Invites"), invites_page(*actions_, pages_));
    add_page(tr("Bans"), bans_page(*actions_, pages_));
    add_caption(tr("Moderation"));
    add_page(tr("Audit Log"), audit_page(*actions_, pages_));

    connect(sections_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current) {
        auto found = std::ranges::find(items_, current);

        if (found == items_.end()) {
            return;
        }

        auto index = static_cast<std::size_t>(found - items_.begin());
        pages_->setCurrentWidget(page_list_[index]);
        page_list_[index]->shown();
    });

    connect(&store_, &GuildStore::guild_changed, this, [this](const QString& changed) {
        if (changed == origin_) {
            refresh();
        }
    });

    refresh();
    sections_->setCurrentItem(items_.front());
}

const QString& GuildSettings::origin() const noexcept
{
    return origin_;
}

void GuildSettings::add_page(const QString& name, GuildPage* page)
{
    auto* item = new QListWidgetItem { name, sections_ };
    item->setSizeHint({ 0, 30 });

    items_.push_back(item);
    page_list_.push_back(page);
    pages_->addWidget(page);
}

void GuildSettings::refresh()
{
    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr) {
        return;
    }

    setWindowTitle(tr("%1 — Guild Settings").arg(guild->name()));
    side_name_->setText(guild->name());
    side_origin_->setText(origin_);

    if (!guild->state) {
        return;
    }

    const core::GuildState& state = *guild->state;

    for (std::size_t index = 0; index < items_.size(); ++index) {
        bool allowed = NEEDS.at(index) == nullptr || state.permissions.*NEEDS.at(index);
        QListWidgetItem* item = items_[index];

        item->setFlags(allowed ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags);
        item->setToolTip(allowed ? QString { } : needs_text(NEEDS.at(index)));

        if (!allowed && sections_->currentItem() == item) {
            sections_->setCurrentItem(items_.front());
        }

        page_list_[index]->set_state(guild->state);
    }
}

} // namespace binguschat::ui
