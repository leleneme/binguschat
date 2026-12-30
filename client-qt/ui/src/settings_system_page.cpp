// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_dialog.hpp"

#include "voice_store.hpp"

namespace binguschat::ui {

bool SettingsDialog::hardware_encoding_supported()
{
    return core::Core::hardware_encoding_supported();
}

bool SettingsDialog::hardware_encoding() const
{
    return voice_.hardware_encoding();
}

void SettingsDialog::set_hardware_encoding(bool enabled)
{
    voice_.set_hardware_encoding(enabled);
}

} // namespace binguschat::ui
