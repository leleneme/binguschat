# Binguschat.Design

The design system every QML view is built from: the tokens in `Theme.qml` and the components
beside it. Views import `Binguschat.Design` and use these components. They don't style Qt Quick
items themselves, and they never name a color, a size or a duration directly.

To see every token and component in each state, in light or dark, run the gallery:

```bash
build/gcc-debug/ui/binguschat_design_gallery
```

`--light` starts it in the light theme, and `--screenshot <file>` saves the whole gallery and quits.

## Tokens

- **Colors have one job each.**
  - `accent`: the main action, and what is chosen (checked, selected, focused).
  - `danger`: ending or destroying something, and counts that need attention.
  - `alert`: something wrong or off (an error, a muted microphone).
  - `speaking`: who is talking.
  - `link` and `text_selection`: links in text, and text selected in it.
  - `mention`: a message that mentions the user, as a bar over `mention_tint`.
  - `surface`, `surface_side`, `surface_rail` and `surface_raised`: grounds, from the view,
    through the lists beside it and the guild rail at the window's edge, to what floats over them.

  A color is never used for a second job. The colors follow the application's light or dark
  theme. The application hands them over through `ThemeColors::set`, from the same tokens as the
  widgets' style sheet.
- **Text:** `small` (12), `body` (14), `heading` (16) and `title` (20), at most three on one screen.
  The weights are regular and strong (600). `Label` is plain text, so names never become markup.
  Where a name may hold emoji, the view turns it into styled text with `Emoji.markup` from the
  `Binguschat` module, which escapes it first.
- **Space** comes in steps of 4 (`space_1` to `space_6`), with more space between groups than
  inside them. **Corners:** `radius_small` for controls, rows and menus; `radius_large` for cards,
  tiles and dialogs; buttons are pills. A person beside what they wrote is `avatar` (32) wide, and a
  picture is previewed at most `preview_width` by `preview_height`.
- **Tints:** hover and press tint a control with its own ink at `hover_tint` and `press_tint`; a
  large thing, like a message, at `quiet_tint`.
- **Motion:** `quick` (120 ms) for hover and state changes, and `glide` (240 ms) for things moving
  to a new place. One moving thing at a time, and never on a timer.

## Components

| Group | Components |
| --- | --- |
| Text and icons | `Label`, `SectionLabel` (a small upper-case heading over a group), `Icon` (Feather, by name, in one color) |
| Actions | `Button` (primary, secondary, quiet, danger), `IconButton` (plain, alert, danger, overlay; `selected`) |
| Fields and choices | `TextField`, `TextArea`, `CheckBox`, `RadioButton`, `Switch`, `Slider`, `LevelSlider` (a slider over a live level, like a microphone's), `ComboBox` (its chevron turns while open; the chosen entry is checked), `SegmentedControl` (a few short choices side by side, the chosen one sliding between them) |
| Lists and people | `ListRow` (`selected`, `strong`, `danger`), `Table` (columns of text under a header, one row chosen), `Avatar` (with presence), `Badge` (calling, or `quiet`), `ScrollBar` |
| Feedback | `Banner` (info, alert, with its fix on the same line), `Spinner`, `ToolTip` |
| Navigation | `TabBar` with `TabButton` (tabs as wide as their names, the one shown underlined) |
| Surfaces | `Card`, `Dialog` with `DialogButtons`, `Menu`, `MenuItem`, `MenuSeparator`, `Divider` |
| Building blocks | `Tint` (hover and press), `FocusRing`, `FieldBackground`, `FloatingSurface`, `Elevation` |

Rules the components keep, and views keep with them:

- **One primary button per view.** Other actions are secondary or quiet.
- **An action that can't be taken stays visible.** It's not `available` and its tip says why. That
  is why buttons report `activated` rather than `clicked`: a click on an unavailable button does
  nothing.
- **Controls take keyboard focus by Tab, not by click,** so clicking a button never pulls focus out
  of the text being typed. Focus shows as the accent ring.
- **Hover only makes a control a little clearer,** and nothing needed lives only behind it.
- **Sizes:** small (28), medium (36) and large (40). List rows are 32 tall.
