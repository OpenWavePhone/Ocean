# Ocean lock screen

Ocean owns the lock controller in the compositor process. `LockController` keeps the authoritative state in C++, and `LockScreen.qml` is a presentation layer above the launcher and Wayland application surfaces. While locked, Ocean disables surface input, navigation gestures, keyboard shortcuts, Quick Menu access, and prompt presentation. Existing application processes and surfaces remain alive behind the lock layer.

The controller atomically records `locked` in `/run/openwave/ocean-lock-state` with owner-only permissions. A launcher restart in the same boot therefore restores the locked state; an invalid state file also fails closed. `/run` is temporary storage, so this first version does not claim to provide secure boot-time locking. The lock is requested from the Quick Menu or the power key. The screen-off state is a dimmed layout drawn by Ocean; it does not switch the display off or suspend. In the current image `/run/openwave` is writable only by root, so Ocean cannot write the state file: each lock logs a persistence error and a launcher restart does not restore the lock.

The current completion flow is development-only, although the screen now reads **Swipe up to unlock**. A sufficiently long upward swipe from the lower screen starts the development-only unlock path. It is not credential authentication and must not be represented as a secure device lock. A future credential backend must authenticate in a trusted service, protect a password hash, throttle attempts, and only then authorize the controller to clear the session lock.

Ocean reuses its wallpaper, status indicators, time source, and Reduce Motion preference, and draws the clock in Source Sans Pro. Battery percentage and charging state come from the Quick Menu system object; nothing is shown when no battery is reported. The safe-area inputs are exposed on the reusable QML component and default to the existing 70-pixel status region.

The lock screen is one sheet: the wallpaper, the shading, the clock and the status indicators. Nothing on it moves while it is locked. An upward drag that starts in the lower part of the screen moves the whole sheet with the finger, uncovering the running home screen or application underneath. A short drag returns it; a long or fast one finishes the slide once the controller authorizes the unlock. Reduce Motion fades the sheet instead of moving it. Input stays blocked until the controller clears the lock.

The reviewed Plasma Mobile reference at commit `79d525dba45e` includes lock-screen integration through a Wayland lock-screen overlay client extension. That client-side mechanism is not used here: application clients must not be able to request or remove OpenWave's lock. OpenWave instead places the trusted UI in its own compositor and gates application-surface input in the same process.

The Plasma review informed only the trusted-overlay ownership boundary; no upstream animation implementation was copied.

## Phone keys

`PhoneKeys` filters key events before Wayland clients see them. F8 is Power, F7 Volume up and F6 Volume down; hardware volume and power keys act the same. On machines with an ACPI power button the hardware power key is left to `acpid`, which keeps the virtual machine's shut-down command working.

| Key | Screen on | Screen off |
| --- | --- | --- |
| Power, short | screen off and lock | wake to the lock screen |
| Power, held 0.8 s | power menu | wake and show the power menu |
| Volume | volume panel, repeats while held | changes only while audio is playing |
| Power + Volume down | screenshot | nothing |

In the power menu (`PowerMenu.qml`) the volume keys move one stop and never choose; releasing the handle on a stop chooses; a short Power press closes it. Restart and Power off call `powerd` directly, without a second confirmation.

The shell cannot write user files. It sends a screenshot to `openwave-portal` (`SaveScreenshot`), which accepts a PNG of at most 16 MiB from the registered shell backend only, chooses the file name itself and writes it to `Pictures/Screenshots`. This needs no SELinux rule beyond what the portal already has.

Key timing tests (screenshot saving is covered by `userspace/daemons/openwave-portal/tests/run_contract.py`):

```sh
cmake -S OceanLauncher/OceanLauncher/tests/phonekeys \
  -B out/phonekeys-host -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/c++ -DCMAKE_PREFIX_PATH="$PWD/toolchain"
cmake --build out/phonekeys-host
ctest --test-dir out/phonekeys-host --output-on-failure
```

## Validation

Run the focused UI tests with:

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  toolchain/bin/qmltestrunner -input OceanLauncher/OceanLauncher/tests/tst_lock_screen.qml
```

Build and run the controller persistence tests with the host Qt toolchain:

```sh
cmake -S OceanLauncher/OceanLauncher/tests/lockcontroller \
  -B out/lockcontroller-host -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/c++
cmake --build out/lockcontroller-host
ctest --test-dir out/lockcontroller-host --output-on-failure
```

In QEMU at 544x960, choosing Lock in Quick Menu shows the dimmed lock screen, and swiping up unlocks it and goes back to Home. SELinux was enforcing and logged no denials.

The tests above check that the lock survives a restart of the shell. Restarting the whole guest while it is locked has not been tried yet.

Three portal and prompt tests in the QML test folder need the `OpenWave.Fonts` module and fail to load on a computer without it.
