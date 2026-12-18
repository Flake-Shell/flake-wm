# Third Party Library Vendor Information
## Wlroots
* **Upstream**: https://gitlab.freedesktop.org/wlroots/wlroots
* **Tag**: `0.20.3`
* **Commit ID**: `4748d7d6088bf598e8f0858f128b9d2c99f3f6e0`
* **Commit date**: Tue Dec 15 10:32:15 2026 +0100
* **Clone date**: Fri Dec 18 00:03:01 2026 -0600
* **License**: [MIT License](./wlroots/LICENSE)
* **Note**: Pristine official sources, compiled without overlays or patches. The old `src/patches/wlroots/0.17` tree is an inactive historical reference. Migration status and compositor-owned adaptations are tracked in [WLR_UPGRADE.md](../WLR_UPGRADE.md); behaviour parity is not yet fully validated.

The Wayland, libdrm, Pixman, xkbcommon and wayland-protocols fallback snapshots
were imported from FlakeWM commit `5accc6dd6ba8abbfc7d554583869b14d34f78674`.
They are built only when the system dependency is too old. Selected runtime
libraries are installed in an application-private directory, not over system
libraries. See [WLR_UPGRADE.md](../WLR_UPGRADE.md) for minimum versions.

## Wayland
* **Upstream**: https://gitlab.freedesktop.org/wayland/wayland
* **Tag**: `1.26.0`
* **Commit ID**: `87cc8a8728a923fc57938faa81ba0e74f34ecdc7`
* **Commit date**: Thu Jul 16 17:24:51 2026 +0200
* **Clone date**: Tue Aug 25 12:32:11 +0800
* **License**: [MIT License](./wayland/COPYING)
* **Note**: This library provides `libwayland-server` 1.24+ for Wlroots. GXDE OS 25 (Trixie-based)'s `libwayland-server` is NOT new enough so we have to vendor it.

## Mesa/libdrm
* **Upstream**: https://gitlab.freedesktop.org/mesa/libdrm
* **Tag**: `libdrm-2.4.134`
* **Commit ID**: `e984d448b8b17aab853369e6c203e53719f46de1`
* **Commit date**: Fri May 29 10:49:42 2026 +0200
* **Clone date**: Tue Aug 25 12:55:05 +0800
* **License**: MIT License (Please refer to https://gitlab.freedesktop.org/mesa/libdrm/-/commit/82f74e7a5a7403392e91352af00210ae26a81f19, or the licensing information on each file.)

## Pixman
* **Upstream**: https://gitlab.freedesktop.org/pixman/pixman
* **Tag**: `pixman-0.46.4`
* **Commit ID**: `9cc163c9da0fb4da430641715313d95a6ec466d9`
* **Commit date**: Sun Jul 20 12:14:02 2025 -0400
* **Clone date**: Tue Aug 25 13:02:40 +0800
* **License**: [MIT License](./pixman/COPYING)

## XKBCommon
* **Upstream**: https://github.com/xkbcommon/libxkbcommon
* **Tag**: `xkbcommon-1.8.0`
* **Commit ID**: `76740e0c4583ae49675e7ba8213d31ee09aa00d2`
* **Commit date**: Thu Jan 30 13:21:00 2025 +0000
* **Clone date**: Fri Sep 19 22:50:42 2026 -0500
* **License**: [MIT License](./xkbcommon/LICENSE)
* **Note**: GXDE OS 25 (Trixie-based)'s `libxkbcommon` 1.7.0 is older than Wlroots 0.20's `>=1.8.0`, so it is vendored as a fallback.

## Wayland Protocols
* **Upstream**: https://gitlab.freedesktop.org/wayland/wayland-protocols
* **Tag**: `1.47`
* **Commit ID**: `88223018d1b578d0d8869866da66d9608e05f928`
* **Commit date**: Mon Dec 15 16:16:01 2025 +0100
* **Clone date**: Fri Sep 19 22:50:42 2026 -0500
* **License**: [MIT License](./wayland-protocols/COPYING)
* **Note**: Trixie's `wayland-protocols` 1.44 is older than Wlroots 0.20's `>=1.47`, so it is vendored as a fallback.

## Abseil
* **Upstream**: https://github.com/abseil/abseil-cpp/
* **Tag**: `lts_2026_08_17`
* **Commit ID**: `commit 2065f4ded0558c6f89fee67c8e5228feb4eb960e`
* **Commit date**: Tue Aug 18 08:53:30 2026 -0400
* **Clone date**: Thu Sep 3 12:35:10 -0500
* **License**: [Apache License Version 2.0](./abseil-cpp/LICENSE)

## Material Color Utilities
* **Author**: Material Foundation
* **Repository**: https://github.com/material-foundation/material-color-utilities
* **Commit ID**: [`eeaf82b8e11bf20f6d8da7c76336575b69e79e01`](https://github.com/material-foundation/material-color-utilities/commit/eeaf82b8e11bf20f6d8da7c76336575b69e79e01)
* **Commit date**: Jan 20<sup>th</sup>, 2026.
* **Check out date**: Feb 3<sup>rd</sup>, 2026.
* **License**: [Apache License 2.0](./material-color-utilities/LICENSE)
* **Copyright**: 2021–2025 Google LLC
