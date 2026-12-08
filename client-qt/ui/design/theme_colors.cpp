// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "theme_colors.hpp"

#include <QList>

namespace binguschat::ui {

namespace {

    ThemeTokens tokens;
    bool dark_scheme = false;
    QList<ThemeColors*> instances;

} // namespace

ThemeColors::ThemeColors(QObject* parent)
    : QObject { parent }
{
    instances.push_back(this);
}

ThemeColors::~ThemeColors()
{
    instances.removeOne(this);
}

void ThemeColors::set(const ThemeTokens& theme, bool dark)
{
    tokens = theme;
    dark_scheme = dark;

    for (ThemeColors* colors : std::as_const(instances)) {
        emit colors->changed();
    }
}

const ThemeTokens& ThemeColors::current()
{
    return tokens;
}

bool ThemeColors::dark()
{
    return dark_scheme;
}

} // namespace binguschat::ui
