"""Run the real OceanShell headless in a throwaway root and talk to it.

Must run as root of a private user and mount namespace (`unshare -Urmpf --mount-proc`). rootfs/ is bind
mounted read-only; nothing outside the temporary directory is written.
"""
import json
import os
from pathlib import Path
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

REPO = Path(__file__).resolve().parents[4]
ROOTFS = Path(os.environ.get('OPENWAVE_TEST_ROOTFS', REPO / 'rootfs'))
TRIPLE = os.environ.get('OPENWAVE_TARGET_TRIPLE', 'x86_64-unknown-openwave')
SDK = Path(os.environ.get('OPENWAVE_SDK', REPO / 'toolchain'))
SYSROOT = Path(os.environ.get('OPENWAVE_TEST_SYSROOT', SDK / 'sysroot' / TRIPLE))
RUNTIME = '/run/user/0'
# Directories, separated by colons, with SDK libraries newer than those in rootfs/ for a newly built shell.
LIBRARIES = [Path(path) for path in os.environ.get('OPENWAVE_TEST_LIBRARIES', '').split(':') if path]
SHELL = '/System/Applications/com.openwave.shell/bin/ocean-launcher'


def run(*command):
    subprocess.run([str(part) for part in command], check=True)


class Session:
    def __init__(self, shell=None, client=None, platform='vnc:size=768x1366', environment=None):
        self.platform = platform
        self.extra = dict(environment or {})
        self.processes = []
        self.shell_process = None
        self.appd = None
        self.viewer = None
        # Everything lives in a tmpfs, so unmounting is the whole cleanup. Never delete recursively here:
        # the tree has bind mounts of rootfs/ in it.
        self.root = Path(tempfile.mkdtemp(prefix='openwave-wayland-'))
        run('mount', '-t', 'tmpfs', '-o', 'mode=755', 'tmpfs', self.root)
        try:
            self.populate(shell, client)
        except BaseException:
            self.close()
            raise

    def populate(self, shell, client):
        for name in ('usr', 'System', 'proc', 'sys', 'dev', 'run', 'tmp', 'etc', 'test', 'var'):
            (self.root / name).mkdir()
        for name in ('usr', 'System', 'lib', 'lib64', 'bin', 'sbin'):
            source, target = ROOTFS / name, self.root / name
            if source.is_symlink():
                target.symlink_to(os.readlink(source))
            elif source.is_dir():
                target.mkdir(exist_ok=True)
                run('mount', '--bind', source, target)
                run('mount', '-o', 'remount,bind,ro', target)
        run('mount', '--rbind', '/proc', self.root / 'proc')
        run('mount', '--rbind', '/sys', self.root / 'sys')
        (self.root / 'dev/shm').mkdir()
        run('mount', '-t', 'tmpfs', 'tmpfs', self.root / 'dev/shm')
        for node in ('null', 'zero', 'urandom', 'random'):
            (self.root / 'dev' / node).touch()
            run('mount', '--bind', f'/dev/{node}', self.root / 'dev' / node)
        shutil.copytree(ROOTFS / 'etc/fonts', self.root / 'etc/fonts', symlinks=True)
        (self.root / 'etc/passwd').write_text('root:x:0:0:root:/test/home:/bin/sh\n')
        (self.root / 'etc/group').write_text('root:x:0:\n')
        (self.root / 'etc/machine-id').write_text('0123456789abcdef0123456789abcdef\n')
        (self.root / 'run/user/0').mkdir(parents=True, mode=0o700)
        (self.root / 'run/openwave').mkdir()
        (self.root / 'test/home').mkdir()
        # Platform plugins the image does not ship, needed only to run without a display.
        platforms = self.root / 'test/plugins/platforms'
        platforms.mkdir(parents=True)
        for plugin in ('libqvnc.so', 'libqoffscreen.so'):
            shutil.copy(SYSROOT / 'usr/plugins/platforms' / plugin, platforms)
        shutil.copy(ROOTFS / 'usr/plugins/platforms/libqwayland.so', platforms)
        generic = self.root / 'test/plugins/generic'
        generic.mkdir()
        shutil.copy(SYSROOT / 'usr/plugins/generic/libqtuiotouchplugin.so', generic)
        (self.root / 'test/lib').mkdir()
        if shell:
            shutil.copy(shell, self.root / 'test/ocean-launcher')
            for directory in LIBRARIES:
                for library in directory.glob('*.so*'):
                    shutil.copy(library, self.root / 'test/lib', follow_symlinks=False)
        self.shell_path = '/test/ocean-launcher' if shell else SHELL
        if client:
            shutil.copy(client, self.root / 'test/client')
        (self.root / 'test/bus.conf').write_text(
            '<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"\n'
            ' "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">\n'
            '<busconfig><type>session</type><listen>unix:path=/run/bus</listen><auth>EXTERNAL</auth>\n'
            '<policy context="default"><allow send_destination="*" eavesdrop="true"/>\n'
            '<allow eavesdrop="true"/><allow own="*"/></policy></busconfig>\n')
        self.spawn(['/usr/bin/dbus-daemon', '--config-file=/test/bus.conf', '--nofork', '--nopidfile'], 'dbus.log')
        self.wait_for(lambda: (self.root / 'run/bus').exists(), 30, 'the D-Bus daemon')

    def environment(self, extra=None):
        values = {
            'PATH': '/usr/bin:/bin', 'HOME': '/test/home', 'USER': 'root', 'LANG': 'C.UTF-8',
            'XDG_RUNTIME_DIR': RUNTIME, 'WAYLAND_DISPLAY': 'wayland-0',
            'DBUS_SYSTEM_BUS_ADDRESS': 'unix:path=/run/bus', 'DBUS_SESSION_BUS_ADDRESS': 'unix:path=/run/bus',
        }
        values.update(extra or {})
        return values

    def spawn(self, command, log, extra=None, **options):
        path = self.root / 'test' / log
        output = open(path, 'ab')
        process = subprocess.Popen(['chroot', str(self.root), *command], env=self.environment(extra),
                                   stdout=output, stderr=subprocess.STDOUT, start_new_session=True, **options)
        output.close()
        process.log_path = path
        self.processes.append(process)
        return process

    def log(self, process):
        return process.log_path.read_text(errors='replace')

    def wait_for(self, condition, timeout, what, process=None):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if condition():
                return
            if process is not None and process.poll() is not None:
                raise AssertionError(f'{what}: the process exited with {process.returncode}\n{self.log(process)[-3000:]}')
            time.sleep(0.2)
        detail = self.log(process)[-3000:] if process is not None else ''
        raise AssertionError(f'timed out waiting for {what}\n{detail}')

    def wait_line(self, process, text, timeout=40, count=1):
        self.wait_for(lambda: self.log(process).count(text) >= count, timeout, repr(text), process)

    def start_appd(self):
        shutil.copy(Path(__file__).with_name('fake_appd.py'), self.root / 'test/fake_appd.py')
        self.appd = self.spawn(['/usr/bin/python3', '/test/fake_appd.py'], 'appd.log')
        self.wait_line(self.appd, 'ready')
        # The record the service supervisor writes, which clients check before they trust appd.
        start = Path(f'/proc/{self.appd.pid}/stat').read_text().rsplit(')', 1)[1].split()[19]
        record = self.root / 'run/openwave/appd.pid.identity'
        record.write_text(f'{self.appd.pid} 0 {start}\n')
        record.chmod(0o644)
        return self.appd

    def register_application(self, app_id, pid):
        """Tell the shell, through the stand-in appd, that a process is this application."""
        path = self.root / 'test/apps.json'
        applications = json.loads(path.read_text()) if path.exists() else {}
        applications[app_id] = pid
        (self.root / 'test/apps.tmp').write_text(json.dumps(applications))
        (self.root / 'test/apps.tmp').rename(path)

    @property
    def socket_path(self):
        return self.root / 'run/user/0' / self.extra.get('OPENWAVE_WAYLAND_SOCKET', 'wayland-0')

    def start_shell(self, timeout=240):
        extra = {
            'QT_QPA_PLATFORM': self.platform, 'QT_QPA_PLATFORM_PLUGIN_PATH': '/test/plugins/platforms',
            'QT_QUICK_BACKEND': 'software', 'XDG_CURRENT_DESKTOP': 'OpenWave',
            'LD_LIBRARY_PATH': '/test/lib',
            'QT_PLUGIN_PATH': '/test/plugins', 'QT_QPA_GENERIC_PLUGINS': 'tuiotouch',
        }
        extra.update(self.extra)
        ready_line = 'call GetRunningApplications ()'  # The shell has registered and listens.
        ready_before = self.log(self.appd).count(ready_line) if self.appd else 0
        self.shell_process = self.spawn([self.shell_path], f'shell-{len(self.processes)}.log', extra)
        self.wait_for(self.socket_path.is_socket, timeout, 'the Wayland socket', self.shell_process)
        if self.platform.startswith('vnc'):
            # A viewer stands for the display: without one the vnc platform may not render a first frame,
            # and the shell registers with appd only after it has.
            self.viewer = Vnc()
        if self.appd:
            self.wait_for(lambda: self.redraw() or self.log(self.appd).count(ready_line) > ready_before,
                          timeout, 'the shell to register with appd', self.shell_process)
        return self.shell_process

    def screenshot(self, path=None):
        picture = self.viewer.screen()
        if path:
            write_png(path, *picture)
        return picture

    def redraw(self):
        """Move the pointer in a corner, which makes the shell draw."""
        if self.viewer:
            self.viewer.nudge()
        return False

    def stop(self, process, sig=signal.SIGTERM):
        if process.poll() is None:
            os.killpg(process.pid, sig)
        try:
            process.wait(30)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGKILL)
            process.wait(30)

    def client(self, *arguments, extra=None):
        process = self.spawn(['/test/client', *arguments], f'client-{len(self.processes)}.log', extra)
        return process

    def client_output(self, *arguments, timeout=180, extra=None):
        process = self.client(*arguments, extra=extra)
        self.wait_for(lambda: process.poll() is not None, timeout, f'client {arguments}')
        return process.returncode, self.log(process)

    def close(self):
        if self.viewer:
            self.viewer.close()
            self.viewer = None
        for process in reversed(self.processes):
            self.stop(process)
        # A lazy unmount takes everything mounted below along. rmdir refuses a directory that is still mounted.
        subprocess.run(['umount', '-l', str(self.root)], check=False)
        try:
            self.root.rmdir()
        except OSError as error:
            print(f'{self.root} was left behind: {error}', file=sys.stderr)


class Tuio:
    """A touchscreen, spoken to Qt's tuiotouch plugin (TUIO 1.1 cursors over UDP)."""

    def __init__(self, width, height, port=3333):
        self.width, self.height, self.address = width, height, ('127.0.0.1', port)
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.frame = 0

    def send(self, cursors):
        def text(value):
            data = value.encode() + b'\0'
            return data + b'\0' * (-len(data) % 4)

        def message(tags, *values):
            body = text('/tuio/2Dcur') + text(',' + tags)
            for tag, value in zip(tags, values):
                body += text(value) if tag == 's' else struct.pack('>i' if tag == 'i' else '>f', value)
            return struct.pack('>i', len(body)) + body

        self.frame += 1
        messages = [message('s' + 'i' * len(cursors), 'alive', *cursors)]
        for identifier, (x, y) in cursors.items():
            messages.append(message('sifffff', 'set', identifier, x / self.width, y / self.height, 0.0, 0.0, 0.0))
        messages.append(message('si', 'fseq', self.frame))
        self.socket.sendto(text('#bundle') + struct.pack('>q', 1) + b''.join(messages), self.address)

    def tap(self, x, y):
        self.send({1: (x, y)})
        time.sleep(0.5)
        self.send({})


class Vnc:
    """Enough of RFB 3.8 to inject input into Qt's vnc platform and to read its screen."""

    def __init__(self, port=5900, timeout=30):
        self.timeout = timeout
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.socket = socket.create_connection(('127.0.0.1', port), timeout=timeout)
                break
            except OSError:
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.5)
        self.socket.settimeout(0.3)
        self.receive(12)
        self.socket.sendall(b'RFB 003.003\n')
        security = struct.unpack('>I', self.receive(4))[0]
        if security != 1:
            raise AssertionError(f'unexpected VNC security type {security}')
        self.socket.sendall(b'\x01')
        self.width, self.height = struct.unpack('>HH', self.receive(4))
        self.pixel_format = self.receive(16)
        self.receive(struct.unpack('>I', self.receive(4))[0])
        # Qt leaves its idea of the viewer's pixel format uninitialised until the viewer sets one.
        self.socket.sendall(b'\0\0\0\0' + self.pixel_format)
        self.socket.sendall(struct.pack('>BBHi', 2, 0, 1, 0))  # Raw pixels only.

    def receive(self, size, wake=False):
        """`wake` nudges the pointer while waiting: an idle shell may leave the rest of an answer unsent."""
        data = bytearray()
        deadline = time.monotonic() + self.timeout
        while len(data) < size:
            try:
                part = self.socket.recv(min(size - len(data), 1 << 20))
            except TimeoutError:
                if time.monotonic() > deadline:
                    raise AssertionError(f'the VNC server sent {len(data)} of {size} bytes') from None
                if wake:
                    self.nudge()
                continue
            if not part:
                raise EOFError('the VNC server closed the connection')
            data += part
        return bytes(data)

    def nudge(self):
        """Move the pointer in the corner, which makes the shell's event loop turn."""
        self.pointer(1, 1)
        self.pointer(2, 2)

    def pointer(self, x, y, buttons=0):
        self.socket.sendall(struct.pack('>BBHH', 5, buttons, x, y))

    def click(self, x, y):
        self.pointer(x, y)
        time.sleep(0.3)
        self.pointer(x, y, 1)
        time.sleep(0.3)
        self.pointer(x, y)

    def key(self, keysym):
        for down in (1, 0):
            self.socket.sendall(struct.pack('>BBHI', 4, down, 0, keysym))
            time.sleep(0.2)

    def screen(self):
        """The whole screen as (width, height, bytes of 32-bit BGRX pixels)."""
        self.socket.sendall(struct.pack('>BBHHHH', 3, 0, 0, 0, self.width, self.height))
        size = self.pixel_format[0] // 8
        pixels = bytearray(self.width * self.height * 4)
        kind, count = struct.unpack('>BxH', self.receive(4, wake=True))
        if kind != 0:
            raise AssertionError(f'unexpected VNC message {kind}')
        for _ in range(count):
            x, y, width, height, encoding = struct.unpack('>HHHHi', self.receive(12, wake=True))
            if encoding != 0:
                raise AssertionError(f'unexpected VNC encoding {encoding}')
            data = self.receive(width * height * size, wake=True)
            if size != 4:
                raise AssertionError(f'unexpected VNC pixel size {size}')
            for row in range(height):
                start = ((y + row) * self.width + x) * 4
                pixels[start:start + width * 4] = data[row * width * 4:(row + 1) * width * 4]
        return self.width, self.height, bytes(pixels)

    def close(self):
        self.socket.close()


def write_png(path, width, height, bgrx):
    import zlib
    rows = bytearray()
    for y in range(height):
        row = bgrx[y * width * 4:(y + 1) * width * 4]
        rgb = bytearray(width * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = row[2::4], row[1::4], row[0::4]
        rows.append(0)
        rows += rgb

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(bytes(rows))) + chunk(b'IEND', b''))
