# Resources List
## Icons
### Material Symbols Rounded

The SVGs in `icons/` are Google Material Symbols Rounded exports.
Google LLC distributes Material Symbols under [Apache License 2.0](icons/LICENSE).
See the [Material Symbols guide](https://developers.google.com/fonts/docs/material_symbols)
and [upstream project](https://github.com/google/material-design-icons).

| FlakeWM SVG basename | Upstream symbol |
| --- | --- |
| `material_symbol_always_on_top` | `keep` |
| `material_symbol_always_on_visible_workspace` | `workspaces` |
| `material_symbol_check` | `check` |
| `material_symbol_close` | `close` |
| `material_symbol_maximize` | `keyboard_double_arrow_up` |
| `material_symbol_minimize` | `minimize` |
| `material_symbol_move` | `tab_move` |
| `material_symbol_move_workspace_left` | `arrow_right_alt` |
| `material_symbol_move_workspace_right` | `arrow_left_alt` |
| `material_symbol_normalize_window` | `keyboard_double_arrow_down` |
| `material_symbol_resize` | `resize` |

The immutable SVG assets are embedded in FlakeWM. The renderer masks the
SVG alpha with the current Material Shell foreground color and selects
the workspace arrow by its drawn direction. The installation includes a
copy of the SVG license as `flakewm/material/LICENSE.material-symbols`
under the platform's data directory.
