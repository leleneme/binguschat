// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "avatar.hpp"
#include "avatar_cropper.hpp"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <optional>

namespace binguschat::ui {

QWidget* SettingsDialog::build_profile_page()
{
    auto* content = new QWidget { this };

    profile_avatar_ = new AvatarWidget { 80, content };
    profile_avatar_->setObjectName("profile_avatar");

    auto* change_avatar = new QPushButton { tr("Change Avatar…"), content };
    change_avatar->setObjectName("change_avatar");
    remove_avatar_ = new QPushButton { tr("Remove Avatar"), content };
    remove_avatar_->setObjectName("remove_avatar");

    auto* avatar_buttons = new QVBoxLayout;
    avatar_buttons->addStretch();
    avatar_buttons->addWidget(change_avatar);
    avatar_buttons->addWidget(remove_avatar_);
    avatar_buttons->addStretch();

    auto* avatar_row = new QHBoxLayout;
    avatar_row->setSpacing(16);
    avatar_row->addWidget(profile_avatar_);
    avatar_row->addLayout(avatar_buttons);
    avatar_row->addStretch();

    display_name_ = new QLineEdit { content };
    display_name_->setObjectName("display_name");
    display_name_->setMaxLength(MAX_DISPLAY_NAME);

    bio_ = new QPlainTextEdit { content };
    bio_->setObjectName("bio");
    bio_->setTabChangesFocus(true);
    bio_->setFixedHeight(bio_->fontMetrics().lineSpacing() * 5 + 12);

    bio_count_ = muted_label({ }, content);
    bio_count_->setAlignment(Qt::AlignRight);

    profile_status_ = muted_label({ }, content);
    profile_status_->setObjectName("profile_status");

    reset_profile_ = new QPushButton { tr("Reset"), content };
    save_profile_ = new QPushButton { tr("Save Changes"), content };
    save_profile_->setObjectName("save_profile");
    save_profile_->setDefault(true);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(profile_status_, 1);
    buttons->addWidget(reset_profile_);
    buttons->addWidget(save_profile_);

    auto* layout = new QVBoxLayout { content };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(caption(tr("Avatar"), content));
    layout->addLayout(avatar_row);
    layout->addSpacing(8);
    layout->addWidget(caption(tr("Display Name"), content));
    layout->addWidget(display_name_);
    layout->addSpacing(8);
    layout->addWidget(caption(tr("About Me"), content));
    layout->addWidget(bio_);
    layout->addWidget(bio_count_);
    layout->addSpacing(8);
    layout->addLayout(buttons);

    connect(change_avatar, &QPushButton::clicked, this, &SettingsDialog::choose_avatar);

    connect(remove_avatar_, &QPushButton::clicked, this, [this] {
        if (profile_request_ != 0) {
            return;
        }

        profile_request_ = bridge_.remove_avatar();
        profile_status_->setText(profile_request_ != 0 ? tr("Removing…") : tr("Binguschat is busy. Try again."));
        update_profile_buttons();
    });

    connect(display_name_, &QLineEdit::textChanged, this, &SettingsDialog::update_profile_buttons);
    connect(bio_, &QPlainTextEdit::textChanged, this, &SettingsDialog::update_profile_buttons);
    connect(reset_profile_, &QPushButton::clicked, this, &SettingsDialog::reset_profile);
    connect(save_profile_, &QPushButton::clicked, this, &SettingsDialog::save_profile);

    return titled_page(tr("Profile"), content, this);
}

void SettingsDialog::choose_avatar()
{
    if (profile_request_ != 0) {
        return;
    }

    QString path = QFileDialog::getOpenFileName(this, tr("Choose Avatar"), { }, tr("Pictures (*.png *.jpg *.jpeg *.webp)"));

    if (path.isEmpty()) {
        return;
    }

    auto image = read_avatar(path);

    if (!image) {
        profile_status_->setText(image.error());
        return;
    }

    // The user picks the square; Cancel leaves the avatar as it was.
    Child cropper { new AvatarCropDialog { std::move(*image), this } };

    if (cropper.exec() != QDialog::Accepted) {
        return;
    }

    auto prepared = encode_avatar(cropper->cropped());

    if (!prepared) {
        profile_status_->setText(prepared.error());
        return;
    }

    profile_request_ = bridge_.set_avatar(prepared->image, prepared->content_type);
    profile_status_->setText(profile_request_ != 0 ? tr("Uploading…") : tr("Binguschat is busy. Try again."));
    update_profile_buttons();
}

void SettingsDialog::save_profile()
{
    if (profile_request_ != 0) {
        return;
    }

    std::optional<QString> name;
    std::optional<QString> bio;

    if (display_name_->text() != account_.display_name) {
        if (display_name_->text().trimmed().isEmpty()) {
            profile_status_->setText(tr("A display name needs some text."));
            return;
        }

        name = display_name_->text();
    }

    if (bio_->toPlainText() != account_.bio) {
        bio = bio_->toPlainText();
    }

    if (bio && bio->toUcs4().size() > MAX_BIO) {
        profile_status_->setText(tr("About Me can have at most %1 characters.").arg(MAX_BIO));
        return;
    }

    profile_request_ = bridge_.update_profile(name, bio);
    profile_status_->setText(profile_request_ != 0 ? tr("Saving…") : tr("Binguschat is busy. Try again."));
    update_profile_buttons();
}

void SettingsDialog::reset_profile()
{
    QSignalBlocker name_blocker { display_name_ };
    QSignalBlocker bio_blocker { bio_ };
    display_name_->setText(account_.display_name);
    bio_->setPlainText(account_.bio);
    update_profile_buttons();
}

void SettingsDialog::update_profile_buttons()
{
    bool changed = display_name_->text() != account_.display_name || bio_->toPlainText() != account_.bio;
    bool busy = profile_request_ != 0;

    save_profile_->setEnabled(changed && !busy);
    reset_profile_->setEnabled(changed && !busy);
    remove_avatar_->setEnabled(!busy && profile_avatar_->has_picture());

    auto length = static_cast<int>(bio_->toPlainText().toUcs4().size());
    bio_count_->setText(QStringLiteral("%1 / %2").arg(length).arg(MAX_BIO));
}

} // namespace binguschat::ui
