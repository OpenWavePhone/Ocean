#!/usr/bin/env python3
"""Stand in for appd, far enough for OceanShell to present a test client's window.

Applications and their process IDs are read from /test/apps.json ({appId: pid}); a new entry is announced
with ApplicationStarted, as appd does after a launch. Method calls are recorded in the output.
"""
import json
import os
import warnings

from gi.repository import Gio, GLib

NAME = 'org.openwave.Applications'
PATH = '/org/openwave/Applications'
INTERFACE = 'org.openwave.Applications1'
INTROSPECTION = f'''<node><interface name="{INTERFACE}">
  <method name="RegisterShell"/>
  <method name="SetSessionReady"><arg type="b" direction="in"/><arg type="b" direction="out"/></method>
  <method name="ListApplications"><arg type="aa{{sv}}" direction="out"/></method>
  <method name="GetRunningApplications"><arg type="aa{{sv}}" direction="out"/></method>
  <signal name="ApplicationStarted"><arg type="s"/><arg type="u"/></signal>
</interface></node>'''

announced = {}


def applications():
    try:
        with open('/test/apps.json') as file:
            return json.load(file)
    except OSError:
        return {}


def method(connection, sender, path, interface, name, parameters, invocation):
    print('call', name, parameters.unpack(), flush=True)
    if name == 'RegisterShell':
        invocation.return_value(None)
    elif name == 'SetSessionReady':
        invocation.return_value(GLib.Variant('(b)', (parameters.unpack()[0],)))
    else:
        running = name == 'GetRunningApplications'
        rows = [{'appId': GLib.Variant('s', app), 'name': GLib.Variant('s', app),
                 'launchable': GLib.Variant('b', True), 'pid': GLib.Variant('u', pid if running else 0)}
                for app, pid in applications().items()]
        invocation.return_value(GLib.Variant('(aa{sv})', (rows,)))


def announce(connection):
    for app, pid in applications().items():
        if announced.get(app) != pid:
            announced[app] = pid
            connection.emit_signal(None, PATH, INTERFACE, 'ApplicationStarted', GLib.Variant('(su)', (app, pid)))
    return True


def main():
    warnings.filterwarnings('ignore', category=DeprecationWarning)
    connection = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    node = Gio.DBusNodeInfo.new_for_xml(INTROSPECTION)
    connection.register_object(PATH, node.interfaces[0], method, None, None)
    loop = GLib.MainLoop()
    Gio.bus_own_name_on_connection(connection, NAME, Gio.BusNameOwnerFlags.NONE,
                                   lambda *_: print('ready', flush=True), lambda *_: loop.quit())
    GLib.timeout_add(300, announce, connection)
    loop.run()


if __name__ == '__main__':
    main()
