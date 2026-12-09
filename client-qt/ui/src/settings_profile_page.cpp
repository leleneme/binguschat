// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"
#include "settings_common.hpp"

#include "quick.hpp"

#include <QFileDialog>
#include <QPointer>
#include <QQuickView>
#include <QWindow>

#include <algorithm>
#include <optional>
#include <utility>

namespace binguschat::ui {

namespace {

    // A dialog of widgets, shown above the settings window instead of the main window it is modal to.
    void place_above(QDialog& dialog, QWindow* window)
    {
        dialog.winId();

        if (dialog.windowHandle() != nullptr) {
            dialog.windowHandle()->setTransientParent(window);
        }
    }

} // namespace

void SettingsDialog::set_display_name_draft(const QString& text)
{
    if (text == display_name_draft_) {
        return;
    }

    display_name_draft_ = text;
    emit display_name_draft_changed();
    emit profile_changed();
}

void SettingsDialog::set_bio_draft(const QString& text)
{
    if (text == bio_draft_) {
        return;
    }

    bio_draft_ = text;
    emit bio_draft_changed();
    emit profile_changed();
}

int SettingsDialog::bio_length() const
{
    return static_cast<int>(bio_draft_.toUcs4().size());
}

bool SettingsDialog::profile_dirty() const
{
    return display_name_draft_ != account_.display_name || bio_draft_ != account_.bio;
}

bool SettingsDialog::can_remove_avatar() const
{
    return profile_request_ == 0 && !account_.avatar_file.isEmpty();
}

void SettingsDialog::set_profile_status(const QString& text, bool failed)
{
    profile_status_ = text;
    profile_failed_ = failed;
    emit profile_changed();
}

void SettingsDialog::remove_avatar()
{
    if (profile_request_ != 0) {
        return;
    }

    profile_request_ = bridge_.remove_avatar();

    if (profile_request_ != 0) {
        set_profile_status(tr("Removing…"), false);
    } else {
        set_profile_status(tr("Binguschat is busy. Try again."), true);
    }
}

void SettingsDialog::choose_avatar()
{
    if (profile_request_ != 0) {
        return;
    }

    // From the event loop, not from the window's own call: the settings can close meanwhile.
    QMetaObject::invokeMethod(
        this,
        [this] {
            QPointer<SettingsDialog> self { this };

            QFileDialog files { nullptr, tr("Choose Avatar"), { }, tr("Pictures (*.png *.jpg *.jpeg *.webp)") };
            files.setFileMode(QFileDialog::ExistingFile);
            place_above(files, view_);

            if (files.exec() != QDialog::Accepted || !self || files.selectedFiles().isEmpty()) {
                return;
            }

            auto image = read_avatar(files.selectedFiles().front());

            if (!image) {
                set_profile_status(image.error(), true);
                return;
            }

            // The user picks the square in the window; Cancel leaves the avatar as it was.
            cancel_crop();
            crop_image_ = std::move(*image);
            crop_source_ = hold_image(crop_image_);
            emit crop_changed();
        },
        Qt::QueuedConnection);
}

void SettingsDialog::apply_crop(QRectF square)
{
    if (crop_image_.isNull()) {
        return;
    }

    // Kept a whole square inside the picture, whatever rounding did.
    QRect area = square.toAlignedRect();
    int side = std::min({ area.width(), area.height(), crop_image_.width(), crop_image_.height() });
    side = std::max(1, side);
    area = { std::clamp(area.left(), 0, crop_image_.width() - side), std::clamp(area.top(), 0, crop_image_.height() - side), side, side };

    QImage cropped = crop_image_.copy(area);
    cancel_crop();

    if (profile_request_ != 0) {
        return;
    }

    auto prepared = encode_avatar(std::move(cropped));

    if (!prepared) {
        set_profile_status(prepared.error(), true);
        return;
    }

    profile_request_ = bridge_.set_avatar(prepared->image, prepared->content_type);

    if (profile_request_ != 0) {
        set_profile_status(tr("Uploading…"), false);
    } else {
        set_profile_status(tr("Binguschat is busy. Try again."), true);
    }
}

void SettingsDialog::cancel_crop()
{
    if (crop_source_.isEmpty()) {
        return;
    }

    release_image(crop_source_);
    crop_source_.clear();
    crop_image_ = { };
    emit crop_changed();
}

void SettingsDialog::save_profile()
{
    if (profile_request_ != 0) {
        return;
    }

    std::optional<QString> name;
    std::optional<QString> bio;

    if (display_name_draft_ != account_.display_name) {
        if (display_name_draft_.trimmed().isEmpty()) {
            set_profile_status(tr("A display name needs some text."), true);
            return;
        }

        name = display_name_draft_;
    }

    if (bio_draft_ != account_.bio) {
        bio = bio_draft_;
    }

    if (bio && bio->toUcs4().size() > MAX_BIO) {
        set_profile_status(tr("About Me can have at most %1 characters.").arg(MAX_BIO), true);
        return;
    }

    profile_request_ = bridge_.update_profile(name, bio);

    if (profile_request_ != 0) {
        set_profile_status(tr("Saving…"), false);
    } else {
        set_profile_status(tr("Binguschat is busy. Try again."), true);
    }
}

void SettingsDialog::reset_profile()
{
    display_name_draft_ = account_.display_name;
    bio_draft_ = account_.bio;
    emit display_name_draft_changed();
    emit bio_draft_changed();
    emit profile_changed();
}

} // namespace binguschat::ui
