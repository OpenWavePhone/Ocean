# Ocean

The Qt Quick launcher and shell of [OpenWave OS](https://github.com/OpenWavePhone/openwave-os):
the home screen, app drawer, dock, recent apps, Quick Menu, lock screen and system dialogs. The
applications are drawn by [phoc](https://gitlab.gnome.org/World/Phosh/phoc), which is a part of Ocean,
or by the shell itself where phoc can't run. See [WAYLAND.md](WAYLAND.md).

The lock screen is described in [LOCKSCREEN.md](LOCKSCREEN.md).

## Building

This builds inside an [OpenWave OS](https://github.com/OpenWavePhone/openwave-os) tree, where
this repository is the `OceanLauncher/OceanLauncher` submodule. It uses the tree's SDK, build files and
shared sources, so a clone of this repository on its own does not build.

In the OpenWave OS tree, follow its `README.md` to fetch the sources and configure the
build, then build the system apps:

```sh
./build-openwave -C out/openwave userspace
```

The first build also compiles the libraries the apps need, which takes hours.
