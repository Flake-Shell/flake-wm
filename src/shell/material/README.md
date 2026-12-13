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

The workspace switcher loads its own button assets. Present Windows also
serves the existing D-Bus and drag-and-drop portal entry points in this mode.

## Window decorations

The Material SSD uses a 2 px primary-color outline and 12 px outer corners,
inspired by the Husky Panel preferences window. It keeps a compact top app bar,
tonal elevation, and icon buttons with a press ripple. The window menu uses the
same palette and gives each actionable row a ripple clipped to that row.
Window controls and menu actions use dynamically tinted
[Material Symbols Rounded](../../../res/README.md#material-symbols-rounded).
The split layout popup on maximize hover uses tonal cards and palette-based
hover and press feedback.
Alt+Tab, the workspace switcher, and
Present Windows retain their initial appearance.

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
then the compositor theme. Preferences are stored in the `material_shell`
section of the FlakeWM configuration.

```sh
busctl --user call cc.charofstring.FlakeWM.MaterialTheme \
  /cc/charofstring/FlakeWM/MaterialTheme cc.charofstring.FlakeWM.MaterialTheme \
  SetTheme uss 34167 expressive auto
```
