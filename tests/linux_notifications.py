"""Run under dbus-run-session and Xvfb with dbus-python, PyGObject and xdotool."""
from contextlib import closing
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import threading
import time

import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

import engine_smoke


WATCHER = "org.kde.StatusNotifierWatcher"
NOTICES = "org.freedesktop.Notifications"


class Tray(dbus.service.Object):
    sender = None

    @dbus.service.method(dbus.PROPERTIES_IFACE, in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        return interface == WATCHER and name == "IsStatusNotifierHostRegistered"

    @dbus.service.method(WATCHER, in_signature="s", sender_keyword="sender")
    def RegisterStatusNotifierItem(self, path, sender=None):
        self.sender = sender


class Notifications(dbus.service.Object):
    actions = None

    @dbus.service.method(NOTICES, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app, replaces, icon, summary, body, actions, hints, timeout):
        self.actions = actions
        return 42

    @dbus.service.signal(NOTICES, signature="us")
    def ActionInvoked(self, identifier, action):
        pass

    @dbus.service.signal(NOTICES, signature="uu")
    def NotificationClosed(self, identifier, reason):
        pass


def wait_for(condition, description):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        if result := condition():
            return result
        time.sleep(0.05)
    raise AssertionError(description)


def check(test, lightweight):
    root = test.dest.parent
    (root / "settings.json").write_text(json.dumps({"behavior": {
        "checkUpdates": False, "closeToTray": True, "lightweightMode": lightweight}}))
    task = dict(url=test.base + "/controlled", path=str(test.dest), gid="", state=0,
                completed=0, total=0, error="", options={"split": "1"})
    with closing(sqlite3.connect(root / "rivulo.db")) as db, db:
        db.execute("CREATE TABLE tasks(id INTEGER PRIMARY KEY AUTOINCREMENT, payload TEXT NOT NULL)")
        db.execute("INSERT INTO tasks(payload) VALUES(?)", (json.dumps(task),))

    def window():
        if app.poll() is not None:
            raise AssertionError(f"Rivulo exited with {app.returncode}")
        return subprocess.run(["xdotool", "search", "--onlyvisible", "--pid", str(app.pid)],
                              capture_output=True, text=True).stdout.strip()

    def close():
        wid = wait_for(window, "main window did not open")
        time.sleep(0.3)
        geometry = subprocess.check_output(["xdotool", "getwindowgeometry", "--shell", wid], text=True)
        width = int(dict(line.split("=") for line in geometry.splitlines())["WIDTH"])
        subprocess.run(["xdotool", "mousemove", "--window", wid, str(width - 22), "24",
                        "click", "1"], check=True)
        wait_for(lambda: not window(), "title-bar close did not hide or retire the window")

    tray.sender = notices.actions = None
    env = dict(os.environ, GDK_BACKEND="x11", RIVULO_STATE_DIR=str(root), NO_PROXY="127.0.0.1")
    env.pop("RIVULO_UI_SMOKE", None)
    args = [engine_smoke.EXE]
    if lightweight:
        # Cold launch reuses the confirmation window for the desktop. Its next
        # close must follow desktop preferences, even after dismissing a link.
        offer = root / "inbox" / "cold.manual.url"
        offer.parent.mkdir(exist_ok=True)
        offer.write_text(test.base + "/manual")
        args.append("rivulo://capture")
    app = subprocess.Popen(args, cwd=engine_smoke.ROOT, env=env)
    try:
        wait_for(lambda: tray.sender and test.requests, "tray or download did not start")
        if lightweight:
            close()
            wait_for(lambda: not offer.exists(), "manual link was not dismissed")
            (root / "activate-window").mkdir()
        close()
        test.release_body.set()
        wait_for(lambda: notices.actions is not None, "no notification")
        test.verify_file()
        if "default" not in notices.actions[::2]:
            raise AssertionError(notices.actions)
        notices.ActionInvoked(41, "default")
        notices.ActionInvoked(42, "unknown")
        time.sleep(0.2)
        if window():
            raise AssertionError("unrelated action activated the main window")
        notices.ActionInvoked(42, "default")
        notices.NotificationClosed(42, 2)
        close()
        notices.ActionInvoked(42, "default")
        time.sleep(0.2)
        if window():
            raise AssertionError("closed notification reopened the main window")
        item = bus.get_object(tray.sender, "/StatusNotifierItem", introspect=False)
        item.Activate(0, 0, dbus_interface="org.kde.StatusNotifierItem")
        close()
        menu = dbus.Interface(bus.get_object(tray.sender, "/StatusNotifierItem/Menu"),
                              "com.canonical.dbusmenu")
        _, layout = menu.GetLayout(0, 1, [])
        menu.Event(layout[2][-1][0], "clicked", dbus.Int32(0), 0)
        if app.wait(timeout=10):
            raise AssertionError("tray quit failed")
    finally:
        if app.poll() is None:
            app.terminate()
        app.wait(timeout=10)


if __name__ == "__main__":
    engine_smoke.EXE = Path(sys.argv[1]).resolve()
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    tray = Tray(dbus.service.BusName(WATCHER, bus, do_not_queue=True), "/StatusNotifierWatcher")
    notices = Notifications(dbus.service.BusName(NOTICES, bus, do_not_queue=True),
                            "/org/freedesktop/Notifications")
    loop = GLib.MainLoop()
    threading.Thread(target=loop.run, daemon=True).start()
    for mode in (False, True):
        test = engine_smoke.EngineTest()
        try:
            test.setUp()
            check(test, mode)
            print(f"Passed notification and tray activation, lightweight={mode}")
        finally:
            test.doCleanups()
    loop.quit()
