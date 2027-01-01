# Wayland session

OceanShell is the Wayland compositor of OpenWave, either on its own or [on top of phoc](#on-top-of-phoc). Native applications see an ordinary Wayland session and need no knowledge of HALF, Android or the display hardware.

The shell shows its picture through phoc, through DRM/KMS, through Android's hardware composer, inside another Wayland session, or not at all (headless). **The Android output has not run from this tree yet**: only an earlier experiment with the same parts has. See [Android's hardware composer](#androids-hardware-composer).

## Architecture

```
application (Qt, GTK, SDL, ...)
   |  Wayland socket, linked by appd to /run/openwave/wayland-0 for sandboxed applications
OceanShell (QtWaylandCompositor, its own process)
   |  Qt platform plugin, chosen by DisplayBackend
   +-- drm       eglfs_kms: DRM/KMS, GBM and Mesa; also QEMU's virtio-gpu
   +-- android   hwcomposer plugin: libhybris and Android's composer service, HIDL 2.x or AIDL Composer3
   +-- nested    a window in another Wayland session
   +-- phoc      the shell of phoc, which draws the applications instead
   +-- headless  no output, software rendering

halfd           separate process: lists displays, does not present frames
```

### Assessment

| Part | Before this work | Now |
| --- | --- | --- |
| Compositor | OceanShell on QtWaylandCompositor, already separate from `halfd` | reused; wlroots would have duplicated the shell's window handling and Qt integration |
| Protocols | `wl_compositor`, `wl_subcompositor`, `wl_shm`, `wl_seat`, `wl_output`, `xdg_wm_base`, viewporter, fractional scale, layer shell, text input, data device | unchanged |
| Fullscreen | a fullscreen request was answered with "maximized" | real fullscreen state, status bar hidden |
| Display backend | whatever the service's environment said | the same by default, or chosen by `OPENWAVE_DISPLAY_BACKEND` |
| Socket name | `wayland-0`, fixed in the shell and in appd | configurable for both |
| Application environment | Qt variables and `WAYLAND_DISPLAY` | also `XDG_SESSION_TYPE`, `GDK_BACKEND`, `SDL_VIDEODRIVER` |
| HALF displays | connectors with their preferred mode | also all modes, power state and connector type; Composer3 services are recognised |
| Android presentation | none | the `android` backend, in images built for it; software-drawn applications |

The sandbox is unchanged. appd still links only the compositor's socket into `/run/openwave`, and the Landlock, seccomp and main SELinux rules were not touched. Images with the Android output add one SELinux extension, [below](#selinux).

## Build

The shell and appd are built by the existing GN targets. The Android output is an extra group, see [below](#androids-hardware-composer).

```sh
out/gn/gn gen out/openwave-x86_64
ninja -C out/openwave-x86_64
```

See `build/README.md` for the sysroot modes: the applications, the daemons and the SDK are built only with `openwave_sysroot_mode = "build"`.

## Configuration

### `OPENWAVE_DISPLAY_BACKEND` (shell)

| Value | Effect |
| --- | --- |
| not set | the environment decides; an image without phoc keeps `eglfs_kms` with `/etc/openwave/kms.json` |
| `auto` | `nested` in a running Wayland session, otherwise `drm` with a connected connector, otherwise `android` with a composer client library, otherwise an error |
| `drm` | `eglfs` with `eglfs_kms` |
| `android` | Android's hardware composer; needs `LD_LIBRARY_PATH=/usr/lib64/hybris` from the service |
| `nested` | a window in the session named by `WAYLAND_DISPLAY`; software rendering without a render node |
| `phoc` | the shell of a running [phoc](#on-top-of-phoc), whose socket `WAYLAND_DISPLAY` names. Images with phoc set this |
| `headless` | no output, software rendering |

`auto` never picks `headless`, because the session would look healthy on a dark screen. It doesn't pick `phoc` either. Without any display the shell exits and logs the reason.

### `OPENWAVE_WAYLAND_SOCKET` (shell and appd)

The socket's file name in `XDG_RUNTIME_DIR`, `wayland-0` by default: at most 64 characters, no `/`. The shell refuses to start with an invalid name; appd falls back to `wayland-0`. Three things to know:

- Set it to the same value for the shell and for appd. Otherwise appd never sees the session become ready.
- `com.openwave.keyboard.service` has `WAYLAND_DISPLAY=wayland-0` written in it and must be changed too.
- A nested shell whose parent already uses `wayland-0` takes `wayland-openwave` on its own.

Sandboxed applications always find the socket at `/run/openwave/wayland-0`, whatever its name is in the session.

### What appd gives applications

`XDG_SESSION_TYPE`, `QT_QPA_PLATFORM`, `GDK_BACKEND` and `SDL_VIDEODRIVER` are `wayland`. `WAYLAND_DISPLAY` is the full path of the actual socket.

## Fullscreen

An application that asks for fullscreen gets the whole screen, and the status bar is hidden while it is in front. The Quick Menu's handle at the top centre stays on top and keeps its touches, so the user can always leave. Waydroid windows stay maximized, because Android draws its own status bar area.

## On top of phoc

[phoc](https://gitlab.gnome.org/World/Phosh/phoc) is the compositor of Phosh, and a part of Ocean. It lies in the shell's own folder, `/System/Applications/com.openwave.shell`, with its libraries and settings. phoc opens the display, reads the touchscreen and draws the applications. OceanShell is an ordinary program that lies over them: home screen, status bar, quick menu, lock screen, questions and keyboard.

Images use phoc unless they are built with `openwave_phoc = false` or for Android's hardware composer, which phoc can't draw to. The shell then draws the applications itself. **phoc was only tried in a virtual ARM64 phone so far.**

```
applications --- wayland-0 (opened by OceanShell, restricted) ---+
OceanShell ----- wayland-phoc -----------------------------------+--- phoc --- DRM/KMS
openwave-keyboard --- wayland-ocean --- OceanShell
```

`phoc/PhocLink` is the client side. It is a library of its own, because the headers of a protocol's client and server sides don't go together.

| Task | Protocol |
| --- | --- |
| Lie over everything, and leave room for the status bar and the keyboard | `zwlr_layer_shell_v1` |
| Know, activate and close windows | `zwlr_foreign_toplevel_manager_v1` |
| A still picture of a window, for the transitions and behind the blurred menus; the side buttons | `phosh_private` |
| Write into text fields | `zwp_input_method_v2`, and `zwp_virtual_keyboard_v1` for Backspace, Enter and Back |
| Screenshots | `zwlr_screencopy_manager_v1` |
| Turn the screen | `zwlr_output_manager_v1` |
| The applications' socket | `wp_security_context_manager_v1` |

Where an application is in front, the shell's window is transparent and takes no touches, except at its handles. Applications connect to `wayland-0` as always, so appd needs no change. phoc knows that socket as restricted and hides from it everything only a shell should do: pictures of the screen, made-up key presses, the list of windows and layers.

What it needs, all of it in `phoc/` of this repository and installed together with phoc:

- `openwave-phoc.service`, which starts phoc with `--socket wayland-phoc --no-xwayland` and `WLR_BACKENDS=drm,libinput`. `PHOC_DEBUG=ignore-state` keeps phoc from remembering a turned screen until the next start.
- `phoc.ini` with `fit=384x683`, half of what the shell is designed for. phoc then works out the scale from the screen (`1.4` for 544x960). `fit` is OpenWave's addition; with a phoc without `patches/phoc/scale-to-fit.patch`, set `scale` to twice the shell's scale instead.
- For `openwave-ocean.service`: `OPENWAVE_DISPLAY_BACKEND=phoc`, `WAYLAND_DISPLAY=wayland-phoc`, and `Wants=` and `After=` phoc's service.
- For `com.openwave.keyboard.service`: `WAYLAND_DISPLAY=wayland-ocean`.
- For `waydroid.service`, if Android is used: `OPENWAVE_DISPLAY_BACKEND=phoc`.
- For `bin/phoc` in the shell's folder: the shell's SELinux label, because it opens the screen and the input devices in the shell's place.
- `patches/qt/qtbase-text-input-v3-field.patch`. Without it, the keyboard opens in applications that have no text field.
- `patches/phoc/touch-any-screen.patch`, for screens phoc doesn't count as built in, such as HDMI or a virtual machine's. Without it, touches land in the wrong place there once the screen is turned.

### Turning the screen

Without phoc, Ocean turns its own picture and the windows in it. With phoc, Ocean asks phoc to turn the whole screen, and phoc gives every window its new size. phoc covers the screen until they have all redrawn, so there is no turning animation, only a short fade.

- The dock and the application drawer stay at the bottom edge of the phone, as without phoc.
- The lock screen and Android are always upright.
- After Ocean restarts, and after the lock screen or Android closes, the screen follows the sensor again. Without a sensor it goes back to upright.
- Which way is upright is noted in `$XDG_RUNTIME_DIR/ocean-upright` at the first start, because phoc keeps the screen turned when only Ocean restarts.

An application should choose its text size by the shorter side of its window, not by the height. Otherwise everything shrinks when the phone is turned or the keyboard opens.

### What is different from the shell on its own

- Floating panels don't work.
- The cards of recent applications show only the name and the icon, not what the application puts on its card.
- An application is recognised by the name its window gives itself, because phoc doesn't tell which process a window belongs to.
- While the keyboard is open, applications get a smaller window instead of being pushed up. On a turned screen that leaves room for only one or two rows.
- The keyboard gives no automatic capitals or suggestions.
- F6 to F8 work as side buttons only with OpenWave's phoc, which has a patch for them. With another phoc they go to the application in front. The real buttons always work.

### Android

Android is one ordinary window without a border, named `Waydroid`, and phoc treats it like any other. Ocean only asks appd which Android application is in it, for the cards and the status bar.

`userspace/waydroid/configure_windows.py` reads the resolution of the connected screen before Waydroid starts, and writes the size of the window into Waydroid's configuration (`persist.waydroid.width` and `persist.waydroid.height`): the screen without the status bar, divided by phoc's scale, which it works out the same way. It does this only with `OPENWAVE_DISPLAY_BACKEND=phoc`. Without phoc the size stays empty, so that the window follows the shell when the screen turns. With phoc the size is fixed, so Ocean keeps the screen upright while Android is in front.

The on-screen keyboard lies over Android's window instead of making it smaller. Android gets the text and the keyboard's height through appd, as without phoc.

This was tried with a stand-in for Waydroid's window, not with Waydroid itself.

## Tests

`tests/wayland-session` runs the real shell without a display in a temporary root, with `rootfs/` mounted read-only. It needs a built `rootfs/`, the SDK in `toolchain/`, and unprivileged user namespaces.

```sh
cd OceanLauncher/OceanLauncher/tests/wayland-session
OPENWAVE_TEST_SHELL=BUILD/ocean-launcher OPENWAVE_TEST_LIBRARIES=SDK/usr/lib64 ./test-wayland-session.sh
```

Without the two variables it tests the shell already in `rootfs/`. It always checks how the display backend and the socket are chosen, and then these groups, all at the same time. Append the names of groups to run only those.

| Group | Covers |
| --- | --- |
| `protocol` | socket, globals, buffers, frame callbacks, invalid requests, several clients, a killed client |
| `presentation` | pixels on the screen, pointer, keyboard and touch, fullscreen |
| `backends` | nested, headless, and the error without a display |
| `restart` | a restarted compositor accepts new clients |
| `sockets` | a custom socket name; appd's real socket publication with an isolated client |

`wayland-test-client.c` is a small client using only libwayland and xdg-shell. It also works by hand in any Wayland session: `wayland-test-client globals` or `wayland-test-client window`.

The tests use a stand-in for appd (`fake-appd.c`), and `screen.c` for the mouse, the keyboard, the finger and the picture. They do not cover DRM/KMS, a GPU, Android's hardware composer (only that the backend is selected or refused correctly), SELinux, Landlock, seccomp, or HALF being lost and coming back.

## Debugging

| Symptom | Look at |
| --- | --- |
| Which backend was chosen | the shell's log line `Ocean display backend: ...` (only when the variable is set) |
| The shell exits at once | the same line with the reason |
| Applications never start | `Ocean startup: compositor socket missing or wrong owner`; compare the socket name in both services |
| Which protocols are offered | `wayland-test-client globals` |
| What one application says | start it with `WAYLAND_DEBUG=1` |
| Which displays HALF sees | `halfctl` with the `display` subsystem; see the HALF README |
| Ocean Browser shows its controls but no page | `EGL_EXT_device_drm not available`: its web engine needs a DRM device |

## Android's hardware composer

### How it works

The shell draws with the device's own OpenGL ES driver into Android buffers, and the `hwcomposer` Qt plugin hands each finished picture to the device's composer service with its fences. The composer shows it as one layer. Applications are not involved: they connect to the same Wayland socket and draw in software through `wl_shm`.

| Part | Source | Installed as |
| --- | --- | --- |
| libhybris, which loads Android libraries into a glibc process | `third_party/libhybris`, `patches/libhybris` | `/usr/lib64/hybris`, apart from Mesa because `libEGL.so.1` and `libGLESv2.so.2` have the same names |
| Android headers | `third_party/android-headers` | build only |
| Qt platform plugin | `third_party/qt6-qpa-hwcomposer-plugin`, `patches/qt6-qpa-hwcomposer-plugin` | `/usr/plugins/platforms/libhwcomposer.so` |
| Service settings | `config/display/android-display.conf` | drop-in for `openwave-ocean.service` |
| `libhwc2_compat_layer.so` and a libhybris-aware `libc.so` and `libdl.so` | **not in this tree**: built with the device's Android version | `/usr/lib64/hybris/android`, or Android's `/system/lib64` |

The last row is what makes one shell work with every composer version: that library is built with the device's Android and speaks whatever HIDL or AIDL composer it has. For Android 14, the bionic patches are in the `halium-14.0` branch of [Halium/hybris-patches](https://github.com/Halium/hybris-patches). The compat library comes from an Android build with those patches; neither is published here.

### Build

```sh
out/gn/gn gen out/openwave-android --args='openwave_sysroot_mode="build" openwave_android_display=true'
ninja -C out/openwave-android android_display
```

The build computer needs `autoconf`, `automake`, `libtool` and `pkgconf` for libhybris.

### Settings for one device

Put them in `/etc/openwave/display.env`, one `NAME=value` per line:

| Name | Use |
| --- | --- |
| `QT_SCALE_FACTOR` | interface size; the experiment used `1.3235` on 720x1280 to get the shell's usual width of 544 |
| `QT_QPA_GENERIC_PLUGINS` | `evdevtouch:/dev/input/eventN,evdevkeyboard`, if the shell picks the wrong touchscreen; it takes the first direct-touch device. Without `evdevkeyboard`, the power and volume buttons do nothing |
| `HYBRIS_LD_LIBRARY_PATH` | other directories for Android's libraries |
| `HYBRIS_LOGGING_LEVEL=debug` | what libhybris loads |

The shell removes `LD_LIBRARY_PATH` from its environment when it starts, so programs it starts get the ordinary libraries.

### SELinux

`userspace/security/selinux/android-display` is a policy extension on top of HALF's. It lets the shell, but no application, call the services in HALF's Android runtime over Binder, load libraries from the Android images without being able to change them, and use the vendor's GPU device (`/dev/kgsl-3d0`, `/dev/mali*`). That device has its own type, `openwave_android_gpu_t`, because sandboxed applications may use `openwave_gpu_t`. Name the directory when building an image with HALF:

```sh
OPENWAVE_POLICY_EXTENSIONS=$PWD/userspace/security/selinux/android-display \
  bash userspace/half/integration/openwave.sh image NEW_IMAGE
```

The rules follow from the design and pass the policy tests. The memory rule was also tried on OpenWave's ARM64 kernel in a virtual machine with SELinux enforcing: only HALF's Android services could open the heap and get a buffer, writing and other calls were refused, and without the extension they were refused too. The other rules have not run on a device, so the first start may log denials that need another rule.

The extension also lets the graphics allocator and composer do their work:

- open `/dev/dma_heap/system` and `system-uncached` read-only and ask for a buffer, which is the only call these devices have;
- use the vendor's GPU device, and `/dev/dri`, where Cuttlefish's allocator gets its buffers.

HALF runs all its Android services in one domain, `openwave_half_guest_t`, so these permissions reach every one of them. The main policy keeps the heap closed: only domains in the attribute `openwave_dma_heap_allocator` may open it, that attribute is empty without this extension, and applications can never be in it.

### What the experiment showed

The experiment of 2026-12-19 used the same libhybris and plugin on an x86_64 Cuttlefish device. OceanShell ran at 720x1280, and a Qt test window at 52 to 60 frames per second with touch. OpenWave's SELinux policy was not active there, and the kernel had no Landlock, so sandboxed applications (Calculator, Photos, Browser) were refused.

### What is still missing

1. **The graphics services.** HALF's Android runtime can pass devices to Android and start any service named in its `android.conf` (see "Android backend" in `userspace/half/README.md`), but no configuration names a composer or an allocator yet, because the names differ per device. Vendor services packaged as `.apex` files, as in Android 14 for Cuttlefish, cannot be started: the runtime mounts only the unpacked APEXes of the system image.
2. **A way to the vendor's files.** HALF mounts Android's system and vendor images in its own mount namespace and publishes its Binder devices under `/run/openwave/half-android/dev`. The shell needs to see both where Android's libraries expect them.
3. **Accelerated applications.** libhybris offers `EGL_WL_bind_wayland_display` itself when it is built with `--enable-wayland`, as it is here, and the shell selects that path. Applications still load Mesa, which cannot use the device's driver, so they draw in software. They would need libhybris and the vendor's libraries inside their sandbox. None of this has been tested.
4. **Ocean Browser's web engine**, which needs a DRM device.
5. **Several displays, hotplug and rotation.** The plugin drives the primary display only.
