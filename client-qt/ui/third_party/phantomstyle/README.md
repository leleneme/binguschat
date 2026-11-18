# Phantom style (vendored)

Upstream: https://github.com/randrew/phantomstyle, commit
`309c97a955f6cdfb1987d1dd04c34d667e4bfce1` (2021-05-24), files from
`src/phantom/` plus the licenses. Phantom is LGPL-2.1 (it began as a rewrite of
Qt's Fusion style); `phantomcolor.cpp` includes HSLuv code under the MIT license
(`LICENSE-hsluv-c.md`).

Upstream targets Qt 5. Our changes port it to Qt 6 (6.8 or newer), following
[upstream issue #23](https://github.com/randrew/phantomstyle/issues/23); the
full diff is in `qt6-port.patch`:

- The palette swatch cache always uses `accurate_hash_qpalette`. The fast hash
  relied on `QPalette::cacheKey()` internals that changed in Qt 6.3, causing
  drawing glitches.
- `QStyleOptionProgressBar::orientation` became `State_Horizontal`.
- `QPalette::background()` became `window()`.
- `Qt::TextBypassShaping` is gone; plain `Qt::TextSingleLine` is used.
- `QStringRef` became `QStringView`, and `QStyleOptionMenuItem::tabWidth`
  became `reservedShortcutWidth`.
- `SH_ScrollBar_StopMouseOverSlider` became `SH_Slider_StopMouseOverSlider`.
- Deprecated calls replaced: `QIcon::pixmap(QWindow*, ...)`,
  `QWidget::isTopLevel()`, `QVarLengthArray::prepend`, the
  `QtPrivate::QHashCombine` default constructor, and the no-op
  `PM_DialogButtonsSeparator` case.

The upstream `.clang-format` is kept so formatting stays close to upstream and
the diff stays small.
