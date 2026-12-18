# 集成的第三方库信息
## Wlroots
* **上游**: https://gitlab.freedesktop.org/wlroots/wlroots
* **标签**: `0.20.3`
* **提交ID**: `4748d7d6088bf598e8f0858f128b9d2c99f3f6e0`
* **提交日期**: Tue Dec 15 10:32:15 2026 +0100
* **拉取日期**: Fri Dec 18 00:03:02 2026 -0600
* **许可证**: [MIT License](./wlroots/LICENSE)

## Wayland
* **上游**: https://gitlab.freedesktop.org/wayland/wayland
* **标签**: `1.26.0`
* **提交ID**: `87cc8a8728a923fc57938faa81ba0e74f34ecdc7`
* **提交日期**: Thu Jul 16 17:24:51 2026 +0200
* **拉取日期**: Tue Aug 25 12:32:11 +0800
* **许可证**: [MIT License](./wayland/COPYING)
* **备注**: 此库提供`libwayland-server`的1.24+版本供Wlroots使用。GXDE OS 25（基于trixie）系统里的`libwayland-server`依旧不够新，于是我们集成了这个库。

## Mesa/libdrm
* **上游**: https://gitlab.freedesktop.org/mesa/libdrm
* **标签**: `libdrm-2.4.134`
* **提交ID**: `e984d448b8b17aab853369e6c203e53719f46de1`
* **提交日期**: Fri May 29 10:49:42 2026 +0200
* **拉取日期**: Tue Aug 25 12:55:05 +0800
* **许可证**: MIT License (详见https://gitlab.freedesktop.org/mesa/libdrm/-/commit/82f74e7a5a7403392e91352af00210ae26a81f19, 或者每个文件头部的授权信息部分)

## Pixman
* **上游**: https://gitlab.freedesktop.org/pixman/pixman
* **标签**: `pixman-0.46.4`
* **提交ID**: `9cc163c9da0fb4da430641715313d95a6ec466d9`
* **提交日期**: Sun Jul 20 12:14:02 2025 -0400
* **拉取日期**: Tue Aug 25 13:02:40 +0800
* **许可证**: [MIT License](./pixman/COPYING)

## XKBCommon
* **上游**: https://github.com/xkbcommon/libxkbcommon
* **标签**: `xkbcommon-1.8.0`
* **提交ID**: `76740e0c4583ae49675e7ba8213d31ee09aa00d2`
* **提交日期**: Thu Jan 30 13:21:00 2025 +0000
* **拉取日期**: Fri Sep 19 22:50:42 2026 -0500
* **许可证**: [MIT License](./xkbcommon/LICENSE)
* **备注**: GXDE OS 25（基于trixie）的 `libxkbcommon` 1.7.0 低于 Wlroots 0.20 所需的 `>=1.8.0`，因此将其集成作为回退。

## Wayland Protocols
* **上游**: https://gitlab.freedesktop.org/wayland/wayland-protocols
* **标签**: `1.47`
* **提交ID**: `88223018d1b578d0d8869866da66d9608e05f928`
* **提交日期**: Mon Dec 15 16:16:01 2025 +0100
* **拉取日期**: Fri Sep 19 22:50:42 2026 -0500
* **许可证**: [MIT License](./wayland-protocols/COPYING)
* **备注**: Trixie 的 `wayland-protocols` 1.44 低于 Wlroots 0.20 所需的 `>=1.47`，因此将其集成作为回退。

## Abseil
* **上游**: https://github.com/abseil/abseil-cpp/
* **标签**: `lts_2026_08_17`
* **提交ID**: `commit 2065f4ded0558c6f89fee67c8e5228feb4eb960e`
* **提交日期**: Tue Aug 18 08:53:30 2026 -0400
* **拉取日期**: Thu Sep 3 12:35:10 -0500
* **许可证**: [Apache License Version 2.0](./abseil-cpp/LICENSE)

## Material Color Utilities
* **原作者**: Material Foundation
* **原储存库**: https://github.com/material-foundation/material-color-utilities
* **Commit ID**: [`eeaf82b8e11bf20f6d8da7c76336575b69e79e01`](https://github.com/material-foundation/material-color-utilities/commit/eeaf82b8e11bf20f6d8da7c76336575b69e79e01)
* **提交日期**: Jan 20<sup>th</sup>, 2026.
* **拉取日期**: Feb 3<sup>rd</sup>, 2026.
* **许可证**: [Apache License 2.0](./material-color-utilities/LICENSE)
* **版权所有**: 2021–2025 Google LLC
