# Ocean

The Qt Quick launcher and shell of [OpenWave OS](https://github.com/OpenWavePhone/openwave-os):
the home screen, app drawer, dock, recent apps, Quick Menu, lock screen and system dialogs, and the
compositor that shows applications.

The lock screen is described in [LOCKSCREEN.md](LOCKSCREEN.md).

## Building

This builds inside an [OpenWave OS](https://github.com/OpenWavePhone/openwave-os) tree, where
this repository is the `OceanLauncher/OceanLauncher` submodule. It uses the tree's SDK, build files and
shared sources, so a clone of this repository on its own does not build.

In the OpenWave OS tree, fetch every submodule and source at its pinned version,
then build the system apps:

```sh
ninja sync
ninja userspace
```

`sync` needs Git, curl, tar, patch, Meson, Ninja and Python 3 on the build machine.
`userspace` also needs a toolchain and target system root that are already
built. Building those from a fresh clone does not work yet.
