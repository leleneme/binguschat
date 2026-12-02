// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "avatar.hpp"
#include "notifications.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace binguschat::ui {

namespace {

    // Sidebar rows with room at the sides, and the selection inset from the edges, like the main
    // window's channel list.
    class InsetDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem inset = option;
            inset.rect.adjust(8, 1, -8, -1);
            inset.rect.setLeft(inset.rect.left() + 4);
            QStyledItemDelegate::paint(painter, inset, index);
        }
    };

} // namespace

SettingsDialog::SettingsDialog(Bridge& bridge, VoiceStore& voice, const AccountInfo& account, ThemeMode theme, bool member_list, NotificationCenter* notifications,
    QWidget* parent)
    : QDialog { parent }
    , bridge_ { bridge }
    , voice_ { voice }
    , notifications_ { notifications }
{
    setWindowTitle(tr("Settings"));
    setObjectName("settings");
    resize(920, 640);
    setSizeGripEnabled(true);

    // Left: the account, then the sections, then Log Out. Like the main window's side columns.
    auto* side = new QWidget { this };
    side->setObjectName("settings_side");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(230);

    auto* who = new QWidget { side };
    side_avatar_ = new AvatarWidget { 40, who };
    side_name_ = heading({ }, who);
    side_name_->setWordWrap(false);

    auto* edit_profile = new LinkLabel { tr("Edit Profile"), who };

    auto* who_text = new QVBoxLayout;
    who_text->setSpacing(0);
    who_text->addWidget(side_name_);
    who_text->addWidget(edit_profile, 0, Qt::AlignLeft);

    auto* who_layout = new QHBoxLayout { who };
    who_layout->setContentsMargins(12, 12, 12, 8);
    who_layout->addWidget(side_avatar_);
    who_layout->addLayout(who_text, 1);

    sections_ = new QListWidget { side };
    sections_->setObjectName("sections");
    sections_->setItemDelegate(new InsetDelegate { sections_ });
    sections_->setFrameShape(QFrame::NoFrame);
    sections_->viewport()->setBackgroundRole(QPalette::Window);

    QFont section_font = sections_->font();
    section_font = bold_font(section_font);
    section_font = scaled_font(section_font, 0.8);

    auto add_caption = [&](const QString& text) {
        auto* item = new QListWidgetItem { text.toUpper(), sections_ };
        item->setFlags(Qt::NoItemFlags);
        item->setFont(section_font);
        item->setSizeHint({ 0, 30 });
    };

    auto add_section = [&](const QString& text, int value) {
        auto* item = new QListWidgetItem { text, sections_ };
        item->setData(PAGE_ROLE, value);
        item->setSizeHint({ 0, 30 });
        return item;
    };

    add_caption(tr("User Settings"));
    add_section(tr("My Account"), static_cast<int>(Page::ACCOUNT));
    add_section(tr("Profile"), static_cast<int>(Page::PROFILE));
    add_section(tr("Devices"), static_cast<int>(Page::DEVICES));
    add_caption(tr("App Settings"));
    add_section(tr("Appearance"), static_cast<int>(Page::APPEARANCE));
    add_section(tr("Notifications"), static_cast<int>(Page::NOTIFICATIONS));
    add_section(tr("Voice & Audio"), static_cast<int>(Page::VOICE));

    auto* spacer = new QListWidgetItem { sections_ };
    spacer->setFlags(Qt::NoItemFlags);
    spacer->setSizeHint({ 0, 12 });

    log_out_ = add_section(tr("Log Out"), LOG_OUT);

    auto* side_layout = new QVBoxLayout { side };
    side_layout->setContentsMargins(0, 0, 0, 0);
    side_layout->setSpacing(0);
    side_layout->addWidget(who);
    side_layout->addWidget(rule(side));
    side_layout->addWidget(sections_, 1);

    // Right: the page, on the window's content tone.
    auto* content = new QWidget { this };
    content->setAutoFillBackground(true);
    content->setBackgroundRole(QPalette::Base);

    pages_ = new QStackedWidget { content };
    pages_->addWidget(build_account_page());
    pages_->addWidget(build_profile_page());
    pages_->addWidget(build_devices_page());
    pages_->addWidget(build_appearance_page());
    pages_->addWidget(build_notifications_page());
    pages_->addWidget(build_voice_page());

    // The window's own title bar closes it (and Escape); the page needs no button of its own.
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

    apply_error_colors();

    connect(edit_profile, &LinkLabel::clicked, this, [this] { show_page(Page::PROFILE); });

    connect(sections_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* current, QListWidgetItem* previous) {
        if (current == nullptr) {
            return;
        }

        int value = current->data(PAGE_ROLE).toInt();

        // Log Out is an action: the selection goes back to the page that was showing.
        if (value == LOG_OUT) {
            QSignalBlocker blocker { sections_ };
            sections_->setCurrentItem(previous);
            confirm_sign_out();
            return;
        }

        pages_->setCurrentIndex(value);
        update_meter();

        if (static_cast<Page>(value) == Page::VOICE) {
            load_devices();
        }

        if (static_cast<Page>(value) == Page::DEVICES && sessions_request_ == 0) {
            load_sessions();
        }
    });

    connect(&bridge_, &Bridge::sessions_listed, this, [this](quint64 request, const QList<IdSessionRow>& sessions) {
        if (request == sessions_request_) {
            sessions_request_ = 0;
            show_sessions(sessions);
        }
    });

    connect(&bridge_, &Bridge::account_action_done, this, [this](quint64 request, const QString&, bool) {
        if (request != 0 && request == profile_request_) {
            profile_request_ = 0;
            profile_status_->setText(tr("Saved."));
            update_profile_buttons();
        } else if (request != 0 && request == end_request_) {
            end_request_ = 0;
            load_sessions();
        }
    });

    connect(&bridge_, &Bridge::account_action_failed, this, [this](quint64 request, const QString& message) {
        if (request != 0 && request == profile_request_) {
            profile_request_ = 0;
            profile_status_->setText(message);
            update_profile_buttons();
        } else if (request != 0 && (request == sessions_request_ || request == end_request_)) {
            sessions_request_ = 0;
            end_request_ = 0;
            sessions_status_->setText(message);
            sessions_status_->show();
        }
    });

    // Appearance follows the dialog's choices right away, like the View menu.
    QAbstractButton* selected = themes_->button(static_cast<int>(theme));

    if (selected != nullptr) {
        selected->setChecked(true);
    }

    member_list_->setChecked(member_list);

    connect(themes_, &QButtonGroup::idClicked, this, [this](int id) { emit theme_chosen(static_cast<ThemeMode>(id)); });
    connect(member_list_, &QCheckBox::toggled, this, &SettingsDialog::member_list_chosen);

    set_account(account);
    show_page(Page::ACCOUNT);
}

void SettingsDialog::set_account(const AccountInfo& account)
{
    bool profile_unchanged = display_name_->text() == account_.display_name && bio_->toPlainText() == account_.bio;
    account_ = account;

    side_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    side_name_->setText(account.name());

    card_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    card_name_->setText(account.name());
    card_handle_->setText(QStringLiteral("@") + account.username);
    display_name_value_->setText(account.display_name.isEmpty() ? tr("Not set") : account.display_name);
    username_value_->setText(account.username);

    QString email = account.email.isEmpty() ? tr("None") : email_shown_ ? account.email : masked_email(account.email);

    if (!account.email.isEmpty() && (account.activation_pending || !account.email_verified)) {
        email += tr(" (not verified)");
    }

    email_value_->setText(email);
    email_reveal_->setText(email_shown_ ? tr("Hide") : tr("Show"));
    email_reveal_->setVisible(!account.email.isEmpty());
    email_edit_->setText(account.email.isEmpty() ? tr("Add") : tr("Edit"));

    profile_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    remove_avatar_->setEnabled(profile_avatar_->has_picture() || !account.avatar_file.isEmpty());

    // What the user is typing stays; an untouched form shows the account as it is now.
    if (profile_unchanged) {
        reset_profile();
    }

    update_profile_buttons();
}

void SettingsDialog::show_page(Page page)
{
    for (int row = 0; row < sections_->count(); ++row) {
        QListWidgetItem* item = sections_->item(row);

        if ((item->flags() & Qt::ItemIsSelectable) && item->data(PAGE_ROLE).toInt() == static_cast<int>(page)) {
            sections_->setCurrentItem(item);
        }
    }

    pages_->setCurrentIndex(static_cast<int>(page));
}

SettingsDialog::Page SettingsDialog::page() const
{
    return static_cast<Page>(pages_->currentIndex());
}

void SettingsDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);

    if (event->type() == QEvent::PaletteChange) {
        apply_error_colors();
    }
}

void SettingsDialog::apply_error_colors()
{
    log_out_->setForeground(error_color());

    QPalette palette = delete_account_->palette();
    palette.setColor(QPalette::ButtonText, error_color());
    delete_account_->setPalette(palette);
}

void SettingsDialog::confirm_sign_out()
{
    if (ask_to_sign_out(this)) {
        bridge_.sign_out();
    }
}

} // namespace binguschat::ui
