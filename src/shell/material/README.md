# Material Shell UI sources

| Directory | FlakeWM UI | Contents |
| --- | --- | --- |
| `alt_tab/` | Alt+Tab window switcher | Native compositor UI and optional QML package with its metadata and licenses |
| `workspace_switcher/` | Win+Tab and Win+S multitasking view | Workspace thumbnails, window interaction, and button assets |
| `present_windows/` | Win+A Present Windows | Window overview, filtering, and selection |
| `ssd/` | Server-side window decoration | Title bar, window buttons, borders, shadows, and resize handles |

Start FlakeWM with `--use-material-shell` to select these compositor UIs.
Both shells use the same shortcuts. Alt+Tab uses the
native C implementation. The optional QML package is available as a reference
and uses the [KWin shim](../gxde/kwin_shim).

Present Windows also serves the existing D-Bus and drag-and-drop portal
entry points in this mode.

## Window decorations

The Material SSD uses a 2 px primary-color outline and 12 px outer corners,
inspired by the Husky Panel preferences window. The title bar starts at 34
logical pixels tall, with tonal elevation and icon buttons with a press ripple.
The window menu starts at 32 logical pixels per row and clips the ripple to
the active row. Both follow the desktop font size and make room for larger text.
Their logical geometry is painted at the scale of the output displaying it.
Window controls and menu actions use dynamically tinted
[Material Symbols Rounded](../../../res/README.md#material-symbols-rounded).
The split layout popup on maximize hover uses tonal cards and palette-based
hover and press feedback.

## Alt+Tab

The switcher arranges application icons in a centered Material 3 grid.
The selected tile uses the secondary container color and a keyboard focus
outline. Alt+Tab and Alt+Shift+Tab cycle through windows, the arrow keys move
the selection, and releasing Alt or pressing Enter activates it. Escape
closes the switcher.

## Workspace switcher

Win+Tab or Win+S opens a Material 3 overview. The top tray shows each
workspace name and its live thumbnail. The active workspace has a tonal
fill and a visible outline. Click a workspace to activate it, drag the
cards to reorder them, or drag a window preview onto a workspace to move it.
The tray includes a button to add a workspace. A workspace's close button
appears on hover when there is more than one workspace.

To hide an application's window pixels from both the workspace cards and
the expanded window previews, put its exact application ID in
`security.preview_excluded_app_ids` in the FlakeWM configuration. Restart
FlakeWM to reload the policy. An exclusion stays in effect for the lifetime
of a matched window even if it changes its application ID. The rule applies
to both the workspace and Present Windows overviews. Applications still display on the desktop, and this
setting does not control screenshot or screen-sharing permissions.

## Present Windows

Win+A opens a centered grid of live window previews. The selected card has
a tonal outline, and hovering shows a close button. Type to filter by title
or application ID. Backspace edits the filter and Delete clears it. Use the
arrow keys to move between cards, Enter to activate a window, and Escape to
close the overview. Card controls and the search field use the active Material
palette and follow the output's scale.

## Theme preferences

The session bus name and interface are both
`cc.charofstring.FlakeWM.MaterialTheme`. The object path is
`/cc/charofstring/FlakeWM/MaterialTheme`.

| Member | Signature | Description |
| --- | --- | --- |
| `GetTheme` | returns `ussb` | RGB seed, variant, requested mode, effective dark flag |
| `SetTheme` | takes `uss` | Set and save the RGB seed, variant, and mode |
| `ThemeChanged` | signal `ussb` | Current values after an update, including system light/dark changes |

The RGB seed is a 24-bit `0xRRGGBB` integer. The default is `0x6750A4`.
Supported variants are `tonal-spot` (default), `content`, `expressive`,
`fidelity`, `fruit-salad`, `monochrome`, `neutral`, `rainbow`, and
`vibrant`. Use `light`, `dark`, or `auto` (default) for the mode. Auto
follows the appearance portal, then the GNOME or Deepin appearance settings,
then the compositor theme. Palette changes animate over 240 ms, including
automatic light and dark updates. The D-Bus preferences and `ThemeChanged`
signal report the new setting as soon as it is accepted. Preferences are stored in the `material_shell`
section of the FlakeWM configuration.

```sh
busctl --user call cc.charofstring.FlakeWM.MaterialTheme \
  /cc/charofstring/FlakeWM/MaterialTheme cc.charofstring.FlakeWM.MaterialTheme \
  SetTheme uss 34167 expressive auto
```
