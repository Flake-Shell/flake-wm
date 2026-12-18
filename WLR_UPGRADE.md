# wlroots 0.20.2 to 0.20.3 audit

The [upstream comparison](https://gitlab.freedesktop.org/wlroots/wlroots/-/compare/0.20.2...0.20.3) contains 30 commits from `d783533489e1` to `4748d7d6088b`. Both vendored snapshots match their upstream Git trees. The 0.20.3 tree is `6ea40ae6ab03d60e688845dad6d7a64eb8c223ef`.

The range changes no public headers or protocol XML. The generated version header and pkg-config metadata report 0.20.3. The static library and include directory keep the `wlroots-0.20` series name.

| Upstream commit | Effect on flakewm |
| --- | --- |
| `9873a891` | Failed texture uploads clear the wlroots client buffer. The custom scene drops the previous image and uses the raw commit buffer for release tracking, even when the upload failed. |
| `bcebb777` | DRM fixes the HDR mastering luminance units internally. flakewm's color pipeline advertises sRGB. |
| `e802c0c5` | Pixman logs failures opening pixel data. wlroots owns this path. |
| `7c9d248a` | Pixman propagates a readback allocation failure. The capture code already handles a failed read. |
| `1d2d6d2e` | DRM keeps still-leased connectors during rescans. The compositor's lease manager already follows the backend's lease lifetime. |
| `ef814cf0` | DRM suppresses color capabilities on libliftoff. The vendored build disables libliftoff. |
| `39193364` | Vulkan rejects block formats before copying rows. flakewm uses the wlroots Vulkan texture implementation. |
| `0b4fd488` | DRM frees the device name after allocation failure. wlroots owns that allocation. |
| `11dbf97a` | DMA-BUF feedback closes its device fd on failure. Feedback callers already consume the success result. |
| `3df7ee69` | Vulkan closes a DRM fd even when its value is zero. wlroots owns the fd. |
| `c646c980` | The security-context manager unregisters its listener when registering the close event fails. The failure occurs before flakewm can see a client. |
| `ccc64566` | The security-context manager closes the received fds on listener creation failure. The protocol manager owns the fds. |
| `27624a57` | Output-state copying preserves the destination on failure. The custom scene already checks both copies in its scanout path. |
| `7d289b43` | Upstream scene scanout falls back on copy failure. The custom scene already falls back to composition. |
| `97db3842` | Upstream scene retries a failed gamma-state copy. flakewm's gamma code constructs the LUT directly in its pending output state. |
| `45cf7471` | Upstream scene avoids reusing cached single-pixel colors. flakewm draws these buffers as ordinary textures and has no equivalent color cache. |
| `fc225868` | XDG activation releases tokens on allocation failures. flakewm handles the issued tokens and their destroy events. |
| `afaddba1` | XWM reads opacity before association. Managed and override-redirect scene nodes use the cached value at association and listen for subsequent `set_opacity` events. |
| `0866c182` | Output management sends missing modes to the correct client. flakewm publishes the head configuration through the existing wlroots manager API. |
| `3ba9ab79` | Output management formats its adaptive-sync protocol error correctly. The validation is in wlroots. |
| `89da5c6c` | Output management frees a client configuration when Wayland resource creation fails. flakewm also checks its own manager, configuration, and head allocations and discards incomplete configurations. Its display-destroy listener is registered before the wlroots output and power managers are created: listeners run in registration order, and the managers assert that their signals have no listeners left. |
| `c4ee2f0f` | Pointer constraints calculate the initial effective region even for a null region resource. flakewm already reads that region when the constraint is created. |
| `5bf35375` | A null-buffer commit now clears explicit sync state. The custom scene clears its acquire point on buffer replacement and tracks release against the raw buffer for the current commit. |
| `a89cbcd3` | libliftoff populates layer acceptance on test commits. The vendored build disables libliftoff. |
| `ee497c4c` | XWM maps an already committed surface after association. flakewm installs its map listener during association and no longer maps the surface itself. It still adopts already mapped surfaces during override-redirect conversion. Under gdb, 300 X11 stress rounds hit this path 13 times: every surface was still unmapped with our listener installed, and all 13 reached the flakewm map handlers (4 managed, 9 override-redirect). |
| `681b994d` | DRM treats gamma reset as a no-op on CRTCs with no LUT and rejects real LUTs. The custom gamma path already checks the LUT size. |
| `300577f3` | `wlr_surface_synced_init` can clean up before initialization completes. flakewm's synced-state callers already handle a false return. |
| `63cc3831` | GLES2 uploads byte-aligned rows. The independent flakewm OpenGL renderer now does this for both full uploads and damage updates. |
| `10d4d4cb` | GLES2 cleans up partially created textures on EGL context failure. flakewm never creates the wlroots GLES2 renderer, so the fix is ported to its own OpenGL renderer: upload, update, DMA-BUF import, and texture invalidation fail cleanly without the EGL context. Texture destruction skips glDeleteTextures() in that case, because texture names are per context and the in-process Qt shim may own the current one. |
| `4748d7d6` | Version bump. CMake reads the version from the vendored Meson definition, and Fedora's bundled dependency metadata reports 0.20.3. |

## Validation

- `diff -rq` of `libs/wlroots` against the upstream `0.20.3` archive shows no differences.
- CTest covers the adaptation with three client tests. Each runs in an isolated headless flakewm (`tests/run-headless-client.sh`), and each fails if flakewm does not exit cleanly afterwards:
  - `scene-buffer-import` checks `9873a891` with the Pixman renderer. It runs a single failed upload, then repeats failed uploads with viewporter sources, subsurfaces, damage and NULL attaches.
  - `xwayland-association` checks `ee497c4c` and `afaddba1`. Every managed and override-redirect window must appear in `_NET_CLIENT_LIST` after it is mapped and leave it after it is unmapped. Every managed window must also become `_NET_ACTIVE_WINDOW`, which only flakewm's own map handler causes. It is skipped without Xwayland.
  - `syncobj-release` checks `5bf35375` with the OpenGL renderer: every replaced buffer, including after a NULL commit, must be released. It is skipped without a render node or explicit sync support.
- The test session bus (`tests/session-bus.conf`) activates no D-Bus services, because an activated service would inherit the environment of the live session.
- An ASan and UBSan build, with wlroots also instrumented and libwayland's `wl_list` calls interposed, ran in an isolated headless session with XWayland. It reported no errors on either renderer:
  - Pixman: 400 X11 stress rounds and 300 rounds of failed uploads. The X11 rounds covered opacity set before map, fast map and unmap, override-redirect conversion, and destroy while mapped. The failed-upload rounds included viewporter sources, subsurfaces, and NULL attaches.
  - OpenGL (`WLR_RENDER_DRM_DEVICE`): the same stress load, plus 40 rounds of `wp_linux_drm_syncobj_v1`. The syncobj rounds checked that the release point of each replaced buffer is signalled, including after a NULL commit (`5bf35375`).
- An OpenGL capture of an RGB565 buffer 129 pixels wide shows no row skew (`63cc3831`).
- LeakSanitizer found no leaks on the changed paths. The remaining reports are allocations made once at startup by Mesa EGL and GSettings.

## Sessions without an enabled output

On a virtual machine without 3D acceleration, Mesa falls back to `kms_swrast`. With the OpenGL renderer on a render node it cannot allocate any buffer, because render nodes refuse dumb buffers. Every output commit then fails and flakewm runs with no enabled output, not even the fallback. The `syncobj-release` test exposed this on such a machine. Running the clients in this state found three crashes, none caused by the upgrade itself:

- `output_manager_configure_outputs()` read the coordinate fixup config through a `wl_list_for_each` cursor that could point at the list head. It crashed at startup (inherited kywc code).
- The window positioner divided by a grid that was never computed (`SIGFPE` when an xdg toplevel maps), and looked up a positioner for a NULL output (`SIGSEGV` when an X11 window moves).
- `DestroyTexture()` destroyed the EGL image after releasing the EGL context, a regression in `45e8b9a1`. libepoxy resolves `eglDestroyImageKHR` from the current display on its first call and aborts when nothing is current.

New CTest cases: `no-output-xdg` and `no-output-xwayland` (renderer `noalloc`, skipped without Mesa's `kms_swrast`), and `syncobj-release-fallback` (only the fallback output). `syncobj-release` is skipped when the render node cannot allocate buffers. A mutant of each fix makes at least one of these tests fail.

The ASan and UBSan build then ran every client with 0, 1 and 2 headless outputs on Pixman, OpenGL and OpenGL through `kms_swrast` (36 runs). It reported no errors and flakewm never crashed. Only the full `scene-buffer-import` run times out through `kms_swrast`, because it waits for frame callbacks that no output can send. Its `--no-output` mode covers that case.

Still unvalidated: valgrind (not installed on the test machine), the Vulkan renderer, real DRM/KMS hardware (gamma `681b994d`, leases `1d2d6d2e`), and libliftoff, which is disabled in the vendored build.
