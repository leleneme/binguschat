// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "settings_common.hpp"

#include <QLocale>

namespace binguschat::ui {

QString date_text(const QDateTime& time)
{
    return QLocale {}.toString(time.toLocalTime(), QLocale::ShortFormat);
}

} // namespace binguschat::ui
