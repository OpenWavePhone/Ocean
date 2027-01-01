#!/bin/bash
# test-wayland-session.sh [GROUP...]: the Wayland session as applications see it. The real shell runs without a display, in a
# system of its own made from rootfs/, which stays as it is. The groups run at the same time; without words, all of them do.
#
# OPENWAVE_TEST_SHELL       a newly built ocean-launcher, instead of the one in rootfs/
# OPENWAVE_TEST_LIBRARIES   folders with newer libraries for it, separated by colons
# OPENWAVE_TEST_ROOTFS      another system than rootfs/, for example the one of ARM64. It goes with OPENWAVE_SDK,
#                           OPENWAVE_TARGET_TRIPLE and OPENWAVE_SYSROOT.
# OPENWAVE_TEST_PICTURE     a file for a picture of the screen, as PPM
#
# This needs user namespaces and, for a system of another architecture, an emulator in binfmt_misc. It doesn't cover DRM, a GPU,
# Android's hardware, SELinux, Landlock, seccomp and the real appd.
here=$(cd "$(dirname "$0")" && pwd)
. "$here/../../../../scripts/tests/checks.sh"
rootfs=$(realpath -e "${OPENWAVE_TEST_ROOTFS:-$root/rootfs}")
groups=(protocol presentation backends restart sockets)
color=2060c0 # of the test client's window

# ---- Inside of a group's namespaces

# in_session LOG [NAME=VALUE...] COMMAND...: starts a program of the session. Its process is $started.
in_session()
{
    local log=$1 with=()
    shift
    while [[ $1 == *=* ]]; do with+=("$1"); shift; done
    env -i PATH=/usr/bin:/bin HOME=/test/home USER=root LANG=C.UTF-8 XDG_RUNTIME_DIR=/run/user/0 WAYLAND_DISPLAY=wayland-0 \
        DBUS_SYSTEM_BUS_ADDRESS=unix:path=/run/bus DBUS_SESSION_BUS_ADDRESS=unix:path=/run/bus "${with[@]}" \
        "$(command -v chroot)" "$session" "$@" >> "$log" 2>&1 &
    started=$!
}
ended() { ! kill -0 "$1" 2> /dev/null; }
within() { patience=$1 until_true "${@:2}"; } # SECONDS COMMAND...

# client MODE...: starts the test client, and client.log gets what it says
client()
{
    : > client.log
    in_session client.log "${client_settings[@]}" /test/client "$@"
}
# client_ends CODE MODE...
client_ends()
{
    local code=0
    client "${@:2}"
    within 60 ended "$started" || kill -9 "$started"
    wait "$started" || code=$?
    cat client.log
    same "$code" "$1"
}
client_settings=()

# shown MODE: starts a client, and appd tells the shell that it is an application, so its window comes to the front
shown()
{
    client "$1"
    register org.openwave.qa.client "$started"
    within 40 holds client.log activated=1
}
register() { echo "$1 $2" > "$session/test/apps.new" && mv "$session/test/apps.new" "$session/test/apps"; }
shell_lives() { ! ended "$shell_process" || { tail -n 20 shell.log; return 1; }; }

bind() # FOLDER: of rootfs/, which can't be changed there
{
    if [[ -L $rootfs/$1 ]]; then
        cp -P "$rootfs/$1" "$session/$1"
    elif [[ -d $rootfs/$1 ]]; then
        mkdir -p "$session/$1"
        mount --bind "$rootfs/$1" "$session/$1"
        mount -o remount,bind,ro "$session/$1"
    fi
}

make_session()
{
    local name folder
    mount -t tmpfs -o mode=755 tmpfs "$session"
    mkdir -p "$session"/{proc,sys,dev/shm,run/{openwave,user/0},tmp,etc,var,test/{home,lib,plugins/{platforms,generic}}}
    chmod 700 "$session/run/user/0"
    for name in usr System lib lib64 bin sbin; do bind "$name"; done
    mount --rbind /proc "$session/proc"
    mount --rbind /sys "$session/sys"
    mount -t tmpfs tmpfs "$session/dev/shm"
    for name in null zero urandom random; do
        : > "$session/dev/$name"
        mount --bind "/dev/$name" "$session/dev/$name"
    done
    cp -a "$rootfs/etc/fonts" "$session/etc/fonts"
    put "$session/etc/passwd" $'root:x:0:0:root:/test/home:/bin/sh\n'
    put "$session/etc/group" $'root:x:0:\n'
    put "$session/etc/machine-id" $'0123456789abcdef0123456789abcdef\n'
    # Without a display the shell needs plugins that rootfs/ doesn't have.
    cp "$OPENWAVE_SYSROOT"/usr/plugins/platforms/{libqvnc,libqoffscreen}.so "$rootfs/usr/plugins/platforms/libqwayland.so" "$session/test/plugins/platforms"
    cp "$OPENWAVE_SYSROOT/usr/plugins/generic/libqtuiotouchplugin.so" "$session/test/plugins/generic"
    cp "$programs"/{client,fake-appd,publish} "$session/test"
    shell=/System/Applications/com.openwave.shell/bin/ocean-launcher
    if [[ -n ${OPENWAVE_TEST_SHELL:-} ]]; then
        cp "$OPENWAVE_TEST_SHELL" "$session/test/ocean-launcher"
        shell=/test/ocean-launcher
        while read -rd : folder; do
            [[ -z $folder ]] || cp -P "$folder"/*.so* "$session/test/lib"
        done <<< "${OPENWAVE_TEST_LIBRARIES:-}:"
    fi
    put "$session/test/bus.conf" '<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:path=/run/bus</listen><listen>unix:path=/run/user/0/bus</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>'
    in_session bus.log /usr/bin/dbus-daemon --config-file=/test/bus.conf --nofork --nopidfile
    until_true test -S "$session/run/bus"
    in_session appd.log /test/fake-appd
    until_true holds appd.log ready
    # Programs look here whether they talk to the real appd: its process, user and start time.
    local stat
    read -r stat < "/proc/$started/stat"
    read -ra stat <<< "${stat##*) }"
    put "$session/run/openwave/appd.pid.identity" "$started 0 ${stat[19]}"$'\n'
    chmod 644 "$session/run/openwave/appd.pid.identity"
}

# run_shell LOG [NAME=VALUE...]: the shell with the libraries and plugins of the test
run_shell()
{
    in_session "$1" LD_LIBRARY_PATH=/test/lib QT_PLUGIN_PATH=/test/plugins QT_QPA_PLATFORM_PLUGIN_PATH=/test/plugins/platforms \
        QT_QUICK_BACKEND=software XDG_CURRENT_DESKTOP=OpenWave "${@:2}" "$shell"
}
# start_shell [NAME=VALUE...]: and waits until it listens, which is when it asks appd for the applications
start_shell()
{
    local i before
    before=$(grep -c 'call GetRunningApplications' appd.log || true)
    run_shell shell.log QT_QPA_PLATFORM=vnc:size=768x1366 QT_QPA_GENERIC_PLUGINS=tuiotouch OPENWAVE_TRUSTED_SHELL=1 "$@"
    shell_process=$started
    for ((i = 0; i < 300; i++)); do
        [[ $(grep -c 'call GetRunningApplications' appd.log) == "$before" ]] || return 0
        ! ended "$shell_process" || break
        "$programs/screen" nudge 2> /dev/null || true
        sleep 0.2
    done
    echo "FAIL the shell doesn't start"
    tail -n 30 shell.log
    exit 1
}

protocol()
{
    local name clients=()
    start_shell
    check "the socket is there" test -S "$session/run/user/0/wayland-0"
    check "tells a client what there is" client_ends 0 globals
    for name in wl_compositor wl_subcompositor wl_shm wl_output wl_seat xdg_wm_base; do check "has $name" holds client.log "global $name "; done
    check "has a mouse, a keyboard and a touchscreen" holds client.log "seat pointer=1 keyboard=1 touch=1"
    check "tells the size of the screen" holds client.log "output-mode "
    check "shows a window" client_ends 0 window 10
    check "gives a time to draw for every picture" holds client.log "frames 11 "
    check "the window can go away" holds client.log destroyed
    for name in bad-pool bad-buffer; do
        check "$name: ends the client" client_ends 0 "$name"
        check "$name: tells it why" holds client.log protocol-error
        check "$name: the shell lives" shell_lives
    done
    check "another client still works" client_ends 0 window 3
    for name in 1 2 3; do
        in_session "client-$name.log" /test/client hold
        clients+=("$started")
    done
    for name in 1 2 3; do check "client $name of three has a window" within 60 holds "client-$name.log" presented; done
    stop_hard "${clients[1]}"
    check "one of three was killed: another client still works" client_ends 0 window 3
    check "one of three was killed: the first lives" not ended "${clients[0]}"
    check "one of three was killed: the third lives" not ended "${clients[2]}"
    check "one of three was killed: the shell lives" shell_lives
}
stop_hard() { kill -9 "$@"; wait "$@" 2> /dev/null || true; }

presentation()
{
    local x y places=()
    start_shell
    check "a window comes to the front" shown hold
    check "it is on the screen" "$programs/screen" shows $color 384 700
    [[ -z ${OPENWAVE_TEST_PICTURE:-} ]] || "$programs/screen" save "$OPENWAVE_TEST_PICTURE"
    sleep 2 # until it stands still
    "$programs/screen" click 300 500
    check "the mouse: a click" within 20 holds client.log "pointer-button 272 0"
    check "the mouse: its place, below the status bar of 70 pixels" holds client.log "pointer-enter 300 430"
    "$programs/screen" key 97
    check "the keyboard: a key" within 20 holds client.log "keyboard-key 30 0"
    "$programs/screen" tap 200 900
    check "the touchscreen: a tap" within 20 holds client.log touch-up
    check "the touchscreen: its place" grep -qE 'touch-down [0-9]+ 200 830' client.log
    stop_hard "$started"

    check "fullscreen: a window comes to the front" shown fullscreen
    check "fullscreen: has the size of the screen" holds client.log "configure 768x1366 maximized=0 fullscreen=1 activated=1"
    for y in 20 35 50; do # All but the handle of the quick menu in the middle
        for x in {0..280..10} {480..760..10}; do places+=("$x" "$y"); done
    done
    check "fullscreen: covers the status bar" "$programs/screen" shows $color 384 700 "${places[@]}"
    sleep 2
    "$programs/screen" click 100 30
    check "fullscreen: gets a click at the top" within 20 holds client.log "pointer-button 272 0"
    check "fullscreen: and its place" holds client.log "pointer-motion 100 30"
    check "fullscreen: gets smaller when it asks for it" within 20 holds client.log "resized 768x1296"
    check "fullscreen: is an ordinary window then" holds client.log "configure 768x1296 maximized=1 fullscreen=0 activated=1"
    stop_hard "$started"
}

backends()
{
    # These three are set in the real system. The chosen backend must not care.
    local eglfs=(QT_QPA_PLATFORM=eglfs QT_QPA_EGLFS_INTEGRATION=eglfs_kms QSG_RHI_BACKEND=opengl) second code=0
    start_shell
    run_shell nested.log "${eglfs[@]}" QT_QUICK_BACKEND= OPENWAVE_DISPLAY_BACKEND=auto
    second=$started
    register org.openwave.qa.nested "$second"
    check "nested: has a socket of its own" within 40 test -S "$session/run/user/0/wayland-openwave"
    client_settings=(WAYLAND_DISPLAY=wayland-openwave)
    check "nested: shows a window" client_ends 0 window 3
    check "nested: says that it is nested" holds nested.log "Ocean display backend: nested"
    check "nested: lives" not ended "$second"
    check "nested: is a window of the first shell" within 40 holds shell.log "Ocean presenting the application's first frame"

    run_shell headless.log "${eglfs[@]}" QT_QUICK_BACKEND= OPENWAVE_DISPLAY_BACKEND=headless OPENWAVE_WAYLAND_SOCKET=wayland-headless
    second=$started
    check "headless: has the socket of its settings" within 40 test -S "$session/run/user/0/wayland-headless"
    client_settings=(WAYLAND_DISPLAY=wayland-headless)
    check "headless: shows a window" client_ends 0 window 3
    check "headless: says that it is headless" holds headless.log "Ocean display backend: headless"
    check "headless: lives" not ended "$second"

    [[ ! -d $session/sys/class/drm ]] || mount -t tmpfs tmpfs "$session/sys/class/drm" # hides the display of this computer
    run_shell none.log "${eglfs[@]}" QT_QUICK_BACKEND= OPENWAVE_DISPLAY_BACKEND=auto WAYLAND_DISPLAY= OPENWAVE_WAYLAND_SOCKET=wayland-none
    second=$started
    check "without a display: the shell ends" within 40 ended "$second"
    wait "$second" || code=$?
    check "without a display: that is a failure" same "$code" 1
    check "without a display: says why" holds none.log "no connected DRM display"
}

restart()
{
    start_shell
    check "a window comes to the front" shown hold
    stop_hard "$shell_process"
    check "the client notices that the shell is gone" within 20 holds client.log disconnected
    start_shell
    check "the new shell shows a window" client_ends 0 window 3
}

# What appd gives to an application, as far as this goes without its Landlock, seccomp and SELinux: no network, and of the
# session only the published socket
isolated_client()
{
    mkdir jail
    WAYLAND_DISPLAY=/run/openwave/wayland-0 XDG_RUNTIME_DIR=/run/openwave/none timeout 60 unshare --mount --net --ipc bash -ec '
        mount -t tmpfs tmpfs "$1"
        cd "$1"
        mkdir -p usr lib lib64 dev test run/openwave
        for name in usr lib lib64; do
            if [[ -L $2/$name ]]; then rmdir "$name"; cp -P "$2/$name" .; else mount --bind "$2/$name" "$name"; fi
        done
        cp "$3" test/client
        : > run/openwave/wayland-0
        mount --bind "$4" run/openwave/wayland-0
        exec "$(command -v chroot)" . /test/client window 3' - "$work/jail" "$rootfs" "$programs/client" "$session/run/openwave/wayland-0" > jail.log 2>&1 \
        || { cat jail.log; return 1; }
    holds jail.log destroyed
}
sockets()
{
    local code=0
    start_shell OPENWAVE_WAYLAND_SOCKET=wayland-7
    check "the socket has the name of the settings" test -S "$session/run/user/0/wayland-7"
    check "there is none with the usual name" absent "$session/run/user/0/wayland-0"
    client_settings=(WAYLAND_DISPLAY=wayland-7)
    check "shows a window" client_ends 0 window 3
    in_session publish.log OPENWAVE_WAYLAND_SOCKET=wayland-7 /test/publish
    wait "$started" || code=$?
    check "appd publishes the socket" same "$code$(cat publish.log)" 0
    check "the published socket is enough for an isolated client" isolated_client
}

if [[ ${1:-} == --inside ]]; then
    session=$3 programs=$4
    ip link set lo up
    make_session
    "$2"
    finish
    exit
fi

# ---- Outside: compiles the programs and starts the groups

(($# == 0)) || groups=("$@")
for group in "${groups[@]}"; do
    [[ " protocol presentation backends restart sockets " == *" $group "* ]] || { echo "There is no group $group."; exit 1; }
done
. "$root/scripts/tests/target.sh"
ocean=$root/OceanLauncher/OceanLauncher strict=(-Wall -Wextra -Werror)
compile display-backend "" "${strict[@]}" -std=c++17 -fPIC -I "$sysroot/usr/include" -I "$sysroot/usr/include/QtCore" \
    "$here/display-backend-test.cpp" "$ocean/DisplayBackend.cpp" -lQt6Core &
waiting=($!)
compile screen "" "${strict[@]}" "$here/screen.c" &
waiting+=($!)
for_image=yes compile fake-appd gio-2.0 "${strict[@]}" "$here/fake-appd.c" &
waiting+=($!)
scanner=$(PATH=$sdk/bin:$PATH command -v wayland-scanner)
for part in "client-header xdg-shell-client-protocol.h" "private-code xdg-shell-protocol.c"; do
    "$scanner" ${part% *} "$sysroot/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml" "${part#* }"
done
for_image=yes compile client wayland-client "${strict[@]}" -I "$work" "$here/wayland-test-client.c" xdg-shell-protocol.c &
waiting+=($!)
# The function of appd that publishes the sockets for applications
cat > publish.c <<'END'
#include "isolation.c"
int main(void)
{
    Manager manager = {.runtime = "/run/user/0", .uid = 0};
    return appd_publish_sockets(&manager) ? 0 : 1;
}
END
for_image=yes compile publish "gio-2.0 gio-unix-2.0" -I "$root/userspace/daemons/appd" -I "$root/userspace/security/selinux" publish.c &
waiting+=($!)
for process in "${waiting[@]}"; do wait "$process"; done

check "chooses the display backend" ./display-backend
export OPENWAVE_SYSROOT=$sysroot
for group in "${groups[@]}"; do
    mkdir "session-$group"
    unshare -Urmnpf --mount-proc bash "$here/test-wayland-session.sh" --inside "$group" "$work/session-$group" "$work" > "$group.out" 2>&1 < /dev/null &
done
wait
for group in "${groups[@]}"; do
    last=$(tail -n 1 "$group.out")
    if [[ $last =~ ^([0-9]+)\ passed,\ ([0-9]+)\ failed$ ]]; then
        passed=$((passed + BASH_REMATCH[1])) failures=$((failures + BASH_REMATCH[2]))
        sed -i '$d' "$group.out"
    else
        echo "FAIL $group: ended early"
        failures=$((failures + 1))
    fi
    sed "s/^FAIL /FAIL $group: /" "$group.out"
done
finish
