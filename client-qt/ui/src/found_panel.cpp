// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "found_panel.hpp"

namespace binguschat::ui {

FoundPanel::FoundPanel(QString title, QString icon, bool floating, QObject* parent)
    : QObject { parent }
    , title_ { std::move(title) }
    , icon_ { std::move(icon) }
    , floating_ { floating }
{
}

void FoundPanel::set_detail(const QString& detail)
{
    if (detail != detail_) {
        detail_ = detail;
        emit changed();
    }
}

void FoundPanel::set_status(const QString& status)
{
    if (status != status_) {
        status_ = status;
        emit changed();
    }
}

} // namespace binguschat::ui
