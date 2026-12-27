#!/usr/bin/env python3
"""The Wayland session as applications see it, served by the real OceanShell running headless.

    OPENWAVE_TEST_SHELL=BUILD/ocean-launcher OPENWAVE_TEST_LIBRARIES=SDK/usr/lib64 \\
        unshare -Urmnpf --mount-proc sh -c 'ip link set lo up; exec python3 test_wayland_session.py -v'

OPENWAVE_TEST_SHELL is a shell built from this tree and OPENWAVE_TEST_LIBRARIES the SDK libraries it was linked
with; without them the shell in rootfs/ is used. Each class can run at the same time as the others, in its own
namespaces: append its name to the command. rootfs/ must hold a
built system and the SDK in toolchain/ its compiler. On a host of another architecture, register an emulator
with binfmt_misc in the same namespace first.

OPENWAVE_TARGET_TRIPLE, OPENWAVE_SDK, OPENWAVE_TEST_SYSROOT and OPENWAVE_TEST_ROOTFS select another system, for
example an ARM64 one.

What this does not cover: DRM/KMS, any GPU, Android hardware, SELinux, Landlock, seccomp and the real appd.
"""
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from session import REPO, ROOTFS, SDK, SYSROOT, TRIPLE, Session, Tuio  # noqa: E402

HERE = Path(__file__).resolve().parent
CLANG = SDK / 'bin/clang'
TARGET = [f'--target={TRIPLE}', f'--sysroot={SYSROOT}', '-O1', '-Wall', '-Wextra', '-Werror']
SHELL = os.environ.get('OPENWAVE_TEST_SHELL')
# The client draws 0xff2060c0; the screen is BGRX.
CLIENT_PIXEL = bytes((0xc0, 0x60, 0x20))


def build(directory):
    scanner = shutil.which('wayland-scanner', path=f'{SDK}/bin:{os.environ["PATH"]}')
    xml = SYSROOT / 'usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml'
    subprocess.run([scanner, 'client-header', xml, directory / 'xdg-shell-client-protocol.h'], check=True)
    subprocess.run([scanner, 'private-code', xml, directory / 'xdg-shell-protocol.c'], check=True)
    client = directory / 'wayland-test-client'
    subprocess.run([CLANG, *TARGET, f'-I{directory}', HERE / 'wayland-test-client.c',
                    directory / 'xdg-shell-protocol.c', '-lwayland-client', '-o', client], check=True)
    return client


def build_publisher(directory):
    """appd's own socket publication, compiled from isolation.c."""
    source = directory / 'publish.c'
    source.write_text('#include "isolation.c"\n'
                      'int main(void)\n{\n'
                      '    Manager manager = {.runtime = "/run/user/0", .uid = 0};\n'
                      '    return appd_publish_sockets(&manager) ? 0 : 1;\n}\n')
    program = directory / 'publish'
    appd = REPO / 'userspace/daemons/appd'
    subprocess.run([CLANG, f'--target={TRIPLE}', f'--sysroot={SYSROOT}', '-O1',
                    '-ffunction-sections', '-fdata-sections', f'-I{appd}', f'-I{REPO}/userspace/security/selinux',
                    f'-I{REPO}/toolchain/include', f'-I{SYSROOT}/usr/include/glib-2.0',
                    f'-I{SYSROOT}/usr/lib64/glib-2.0/include', source, '-Wl,--gc-sections', '-lgio-2.0',
                    '-lgobject-2.0', '-lglib-2.0', '-o', program], check=True)
    return program


def pixel(picture, x, y):
    width, _, data = picture
    return data[(y * width + x) * 4:(y * width + x) * 4 + 3]


class DisplayBackendTests(unittest.TestCase):
    def test_selection(self):
        with tempfile.TemporaryDirectory() as temporary:
            program = Path(temporary) / 'display-backend-test'
            subprocess.run([SDK / 'bin/clang++', *TARGET, '-std=c++17', '-fPIC',
                            f'-I{SYSROOT}/usr/include', f'-I{SYSROOT}/usr/include/QtCore',
                            HERE / 'display-backend-test.cpp', HERE.parents[1] / 'DisplayBackend.cpp',
                            '-lQt6Core', '-o', program], check=True)
            # The system's own loader: the host's may belong to another glibc.
            loader = next(path for name in ('lib64', 'lib') for path in (ROOTFS / name).glob('ld-linux-*.so.*'))
            subprocess.run([loader, '--library-path',
                            f'{SYSROOT}/usr/lib64:{ROOTFS}/usr/lib64:{ROOTFS}/lib64', program], check=True,
                           env={**os.environ, 'QEMU_LD_PREFIX': str(ROOTFS)})


class ShellSession(unittest.TestCase):
    environment = {'OPENWAVE_TRUSTED_SHELL': '1'}

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='openwave-client-')
        cls.client_binary = build(Path(cls.temporary.name))
        cls.session = Session(shell=SHELL, client=cls.client_binary, environment=cls.environment)
        try:
            cls.session.start_appd()
            cls.session.start_shell()
        except BaseException:
            cls.session.close()
            raise

    @classmethod
    def tearDownClass(cls):
        cls.session.close()
        cls.temporary.cleanup()

    def tearDown(self):
        for process in self.session.processes:
            if process not in (self.session.appd, self.session.shell_process, self.session.processes[0]):
                self.session.stop(process, signal.SIGKILL)

    def shown(self, mode='hold', app='org.openwave.qa.client'):
        """A client whose window the shell has put in front."""
        client = self.session.client(mode)
        self.session.register_application(app, client.pid)
        self.session.wait_line(client, 'activated=1', 40)
        time.sleep(3)
        return client

    def settled(self, x, y):
        """The screen once the client is opaque at this point, or after 20 seconds: windows fade in."""
        deadline = time.monotonic() + 20
        while True:
            picture = self.session.screenshot()
            if pixel(picture, x, y) == CLIENT_PIXEL or time.monotonic() > deadline:
                return picture
            time.sleep(0.5)

    def assert_alive(self):
        self.assertIsNone(self.session.shell_process.poll(), self.session.log(self.session.shell_process)[-3000:])


class ProtocolTests(ShellSession):
    def test_socket_and_globals(self):
        self.assertTrue(self.session.socket_path.is_socket())
        code, output = self.session.client_output('globals')
        self.assertEqual(code, 0, output)
        for interface in ('wl_compositor', 'wl_subcompositor', 'wl_shm', 'wl_output', 'wl_seat', 'xdg_wm_base'):
            self.assertIn(f'global {interface} ', output)
        self.assertIn('seat pointer=1 keyboard=1 touch=1', output)
        self.assertIn('output-mode ', output)

    def test_frames_releases_and_destruction(self):
        code, output = self.session.client_output('window', '10')
        self.assertEqual(code, 0, output)
        self.assertIn('frames 11 ', output)
        self.assertIn('destroyed', output)

    def test_invalid_requests_end_only_that_client(self):
        for mode in ('bad-pool', 'bad-buffer'):
            code, output = self.session.client_output(mode)
            self.assertEqual(code, 0, output)
            self.assertIn('protocol-error', output)
            self.assert_alive()
        code, output = self.session.client_output('window', '3')
        self.assertEqual(code, 0, output)

    def test_several_clients_and_one_that_is_killed(self):
        clients = [self.session.client('hold') for _ in range(3)]
        for client in clients:
            self.session.wait_line(client, 'presented', 180)
        self.session.stop(clients[1], signal.SIGKILL)
        code, output = self.session.client_output('window', '3')
        self.assertEqual(code, 0, output)
        self.assertIsNone(clients[0].poll())
        self.assertIsNone(clients[2].poll())
        self.assert_alive()


class PresentationTests(ShellSession):
    def test_screen_and_input(self):
        client = self.shown()
        self.settled(384, 700)
        picture = self.session.screenshot(os.environ.get('OPENWAVE_TEST_SCREENSHOT'))
        self.assertEqual(pixel(picture, 384, 700), CLIENT_PIXEL)

        self.session.viewer.click(300, 500)
        self.session.wait_line(client, 'pointer-button 272 0')
        self.assertIn('pointer-enter 300 430', self.session.log(client))  # Below the 70 pixel status bar.
        self.session.viewer.key(ord('a'))
        self.session.wait_line(client, 'keyboard-key 30 0')

        touchscreen = Tuio(768, 1366)
        self.addCleanup(touchscreen.socket.close)
        touchscreen.tap(200, 900)
        self.session.wait_line(client, 'touch-up')
        self.assertRegex(self.session.log(client), r'touch-down \d+ 200 830')

    def test_fullscreen_covers_the_status_bar(self):
        client = self.shown('fullscreen')
        self.assertIn('configure 768x1366 maximized=0 fullscreen=1 activated=1', self.session.log(client))
        picture = self.settled(384, 700)
        for x in [*range(0, 290, 10), *range(480, 768, 10)]:  # All but the Quick Menu's handle in the middle.
            for y in (20, 35, 50):
                self.assertEqual(pixel(picture, x, y), CLIENT_PIXEL, (x, y))
        self.session.viewer.click(100, 30)
        self.session.wait_line(client, 'pointer-button 272 0')
        self.assertIn('pointer-motion 100 30', self.session.log(client))
        self.session.wait_line(client, 'resized 768x1296')
        self.assertIn('configure 768x1296 maximized=1 fullscreen=0 activated=1', self.session.log(client))


@unittest.skipUnless(SHELL, 'the shell in rootfs/ may predate OPENWAVE_DISPLAY_BACKEND')
class BackendTests(ShellSession):
    def second_shell(self, backend, **extra):
        # The environment the image's service sets; the backend has to override the platform.
        return self.session.spawn(['/test/ocean-launcher'], f'second-{backend}.log', {
            'QT_QPA_PLATFORM': 'eglfs', 'QT_QPA_EGLFS_INTEGRATION': 'eglfs_kms', 'QSG_RHI_BACKEND': 'opengl',
            'QT_PLUGIN_PATH': '/test/plugins', 'QT_QPA_PLATFORM_PLUGIN_PATH': '/test/plugins/platforms',
            'LD_LIBRARY_PATH': '/test/lib', 'OPENWAVE_DISPLAY_BACKEND': backend, **extra})

    def serves(self, shell, name):
        socket_path = self.session.root / 'run/user/0' / name
        self.session.wait_for(socket_path.is_socket, 40, name, shell)
        code, output = self.session.client_output('window', '3', timeout=60, extra={'WAYLAND_DISPLAY': name})
        self.assertEqual(code, 0, output + self.session.log(shell)[-2000:])
        self.assertIsNone(shell.poll())

    def test_nested_in_another_session(self):
        shell = self.second_shell('auto')
        self.session.register_application('org.openwave.qa.nested', shell.pid)
        self.serves(shell, 'wayland-openwave')
        self.assertIn('Ocean display backend: nested', self.session.log(shell))
        # It is an ordinary window of the outer shell.
        outer = self.session.shell_process
        self.session.wait_line(outer, "Ocean presenting the application's first frame")

    def test_headless(self):
        shell = self.second_shell('headless', OPENWAVE_WAYLAND_SOCKET='wayland-headless')
        self.serves(shell, 'wayland-headless')
        self.assertIn('Ocean display backend: headless', self.session.log(shell))

    def test_no_display_is_an_error(self):
        # Hide this host's own display, if it has one.
        drm = self.session.root / 'sys/class/drm'
        if drm.is_dir():
            subprocess.run(['mount', '-t', 'tmpfs', 'tmpfs', drm], check=True)
        shell = self.second_shell('auto', WAYLAND_DISPLAY='', OPENWAVE_WAYLAND_SOCKET='wayland-none')
        self.assertEqual(shell.wait(40), 1)
        self.assertIn('no connected DRM display', self.session.log(shell))


class RestartTests(ShellSession):
    def test_compositor_restart(self):
        client = self.shown()
        self.session.viewer.close()
        self.session.viewer = None
        self.session.stop(self.session.shell_process, signal.SIGKILL)
        self.session.wait_line(client, 'disconnected')
        self.session.start_shell()
        code, output = self.session.client_output('window', '3')
        self.assertEqual(code, 0, output)


class SocketTests(ShellSession):
    environment = {'OPENWAVE_TRUSTED_SHELL': '1', 'OPENWAVE_WAYLAND_SOCKET': 'wayland-7'}

    def test_configured_socket_name(self):
        if not SHELL:
            self.skipTest('the shell in rootfs/ may predate OPENWAVE_WAYLAND_SOCKET')
        self.assertTrue((self.session.root / 'run/user/0/wayland-7').is_socket())
        self.assertFalse((self.session.root / 'run/user/0/wayland-0').exists())
        code, output = self.session.client_output('window', '3', extra={'WAYLAND_DISPLAY': 'wayland-7'})
        self.assertEqual(code, 0, output)

    def test_published_socket_alone_is_enough_for_an_isolated_client(self):
        """appd's publication, then mount and network namespaces holding only that socket and the libraries.
        This is not appd's sandbox: no Landlock, seccomp or SELinux."""
        root = self.session.root
        publisher = build_publisher(Path(self.temporary.name))
        (root / 'test/publish').write_bytes(publisher.read_bytes())
        (root / 'test/publish').chmod(0o755)
        bus = socket.socket(socket.AF_UNIX)  # The publication also covers the session bus.
        bus.bind(str(root / 'run/user/0/bus'))
        self.addCleanup(bus.close)
        process = self.session.spawn(['/test/publish'], 'publish.log', {'OPENWAVE_WAYLAND_SOCKET': 'wayland-7'})
        self.assertEqual(process.wait(120), 0, self.session.log(process))

        jail = Path(self.temporary.name) / 'jail'
        jail.mkdir()
        script = f'''set -e
            mount -t tmpfs tmpfs {jail}
            cd {jail}
            mkdir usr lib lib64 test dev run run/openwave
            mount --bind {ROOTFS}/usr usr
            mount --bind {ROOTFS}/lib lib
            mount --bind {ROOTFS}/lib64 lib64
            cp {self.client_binary} test/client
            : > run/openwave/wayland-0
            mount --bind {root}/run/openwave/wayland-0 run/openwave/wayland-0
            exec chroot . /test/client "$@"'''
        environment = {'WAYLAND_DISPLAY': '/run/openwave/wayland-0', 'XDG_RUNTIME_DIR': '/run/openwave/none'}
        result = subprocess.run(['unshare', '--mount', '--net', '--ipc', 'sh', '-c', script, 'sh', 'window', '3'],
                                env={**environment, 'PATH': '/usr/bin:/bin',
                                     'QEMU_LD_PREFIX': os.environ.get('QEMU_LD_PREFIX', ''),
                                     'LD_LIBRARY_PATH': ''},
                                capture_output=True, text=True, timeout=300)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('destroyed', result.stdout)


if __name__ == '__main__':
    unittest.main()
