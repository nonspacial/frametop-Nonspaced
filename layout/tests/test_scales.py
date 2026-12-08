"""Nested output scaling: host notification, delayed KWin updates and target positions."""
import contextlib
import copy
import importlib.util
import io
import os
import fcntl
import pathlib
import signal
import subprocess
import tempfile
import time
import unittest
from unittest.mock import Mock, patch

ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Scales(unittest.TestCase):
    def setUp(self):
        self.m = load_module("scale_layout", ROOT / "layout/ft_layout.py")
        self.layout = {"screens": [{"size": [3840, 2160], "metres": 2, "scale": 2},
                                   {"size": [1920, 1080], "metres": 1.5, "scale": 1.5}]}

    def test_screen_args(self):
        self.layout["screens"].insert(0, {"size": [1920, 1080], "metres": 1, "scale": 1})
        self.assertEqual(self.m.screen_args(self.layout),
                         "--screen 1920x1080@1.000 --screen 3840x2160@2.000x2 --screen 1920x1080@1.500x1.5")

    def test_mode_size_uses_current_mode_and_preserves_rotation(self):
        o = {"currentModeId": "current", "rotation": 2,
             "modes": [{"id": "other", "size": {"width": 640, "height": 480}},
                       {"id": "current", "size": {"width": 3840, "height": 2160}}],
             "size": {"width": 2160, "height": 3840}}
        self.assertEqual(self.m.mode_size(o), (2160, 3840))
        o["modes"] = []
        self.assertEqual(self.m.mode_size(o), (2160, 3840))

    def apply(self, backend="screens", updates=True):
        """apply_scales with kscreen-doctor showing the new scale once it's asked for (updates,
        KWin up to 6.5) or 1 throughout (KWin 6.6: a nested output's stored setting)."""
        self.layout["screens"][1]["scale"] = 1
        old = [{"id": 1, "name": "WL-0", "enabled": True, "scale": 1, "priority": 1,
                "size": {"width": 3840, "height": 2160}, "pos": {"x": 0, "y": 0}},
               {"id": 2, "name": "WL-1", "enabled": True, "scale": 1,
                "size": {"width": 1920, "height": 1080}, "pos": {"x": 3840, "y": 0}}]
        new = copy.deepcopy(old)
        new[0]["scale"] = 2
        events = []
        calls = []

        def outputs(env):
            calls.append(env)
            events.append("outputs")
            return new if updates and len(calls) >= 2 else old

        def doctor(args, **kwargs):
            events.append(args)

        sock = Mock()
        sock.ask.side_effect = lambda cmd: events.append(cmd) or "ok"
        with patch.object(self.m, "backend", return_value=backend), \
             patch.object(self.m, "nested_env", return_value={"WAYLAND_DISPLAY": "test"}), \
             patch.object(self.m, "load_layout", return_value=self.layout), \
             patch.object(self.m, "screens_socket", return_value=sock), \
             patch.object(self.m, "primary_screen", return_value=0), \
             patch.object(self.m, "arrangement", return_value={0: (0, 0), 1: (1920, 0)}), \
             patch.object(self.m, "outputs", side_effect=outputs), \
             patch.object(self.m.subprocess, "run", side_effect=doctor), \
             patch.object(self.m.time, "sleep") as sleep:
            result = self.m.apply_scales()
        return result, events, calls, sleep

    def test_host_scale_before_doctor(self):
        result, events, calls, sleep = self.apply()
        doctor_index = next(i for i, e in enumerate(events) if isinstance(e, list))
        self.assertLess(events.index("scale 1 2"), doctor_index)
        self.assertIn("output.1.scale.2", result)
        self.assertIn("output.2.position.1920,0", result)
        self.assertEqual(len(calls), 2)  # before kscreen-doctor's changes, and after
        sleep.assert_not_called()

    def test_host_keeps_layout_scale_whatever_kscreen_shows(self):
        # "scale 1 1" from the 1 that KWin 6.6 shows would put a 200% screen back at 100%.
        for updates in (True, False):
            with self.subTest(updates=updates):
                result, events, calls, sleep = self.apply(updates=updates)
                self.assertEqual([e for e in events if isinstance(e, str) and e.startswith("scale ")],
                                 ["scale 1 2", "scale 2 1"])
                self.assertIn("output.2.position.1920,0", result)  # by the layout's scale too
                self.assertEqual(len(calls), 2)
                sleep.assert_not_called()

    def test_kwin_scales_are_the_layouts(self):
        with patch.object(self.m, "backend", return_value="screens"):
            self.assertEqual(self.m.kwin_scales(self.layout), {"WL-0": 2.0, "WL-1": 1.5})
        with patch.object(self.m, "backend", return_value="gamescope"):
            self.assertEqual(self.m.kwin_scales(self.layout), {})

    def test_remote_view_by_layout_scale(self):
        # KWin 6.6 shows a 200% screen as 3840x2160 at scale 1: logically it is 1920x1080.
        shown = [{"id": 1, "name": "WL-0", "enabled": True, "scale": 1, "priority": 1,
                  "size": {"width": 3840, "height": 2160}, "pos": {"x": 0, "y": 0}}]
        with patch.object(self.m, "backend", return_value="screens"), \
             patch.object(self.m, "nested_env", return_value={"WAYLAND_DISPLAY": "test"}), \
             patch.object(self.m, "load_layout", return_value={"screens": self.layout["screens"][:1]}), \
             patch.object(self.m, "outputs", return_value=shown):
            self.assertEqual(self.m.remote_view(), "0 0 1920 1080 1920 1080")

    def test_gamescope_does_not_notify_host(self):
        _, events, calls, sleep = self.apply(backend="gamescope")
        self.assertFalse(any(isinstance(e, str) and e.startswith("scale ") for e in events))
        self.assertEqual(len(calls), 2)
        sleep.assert_not_called()


class FromTheContainer(unittest.TestCase):
    """`ft-layout scale` as ft-screens starts it: in Frametop's container, in its own user namespace,
    where the desktop's /proc/<pid>/environ can't be read and there's no kscreen-doctor (#60). The
    KWin step goes to the host then, which reads the desktop's session itself; from the host, as before.
    The trip to the host has a deadline, and one at a time (Sol, #60 S1)."""
    SESSION = (b"WAYLAND_DISPLAY=wayland-0\0XDG_RUNTIME_DIR=/run/user/1000/frametop\0"
               b"DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dbus-test\0XDG_CONFIG_HOME=/home/u/.config/frametop\0")
    SPAWN = "/usr/bin/host-spawn"
    EXEC = "/usr/bin/distrobox-host-exec"

    def setUp(self):
        self.m = load_module("scale_container_layout", ROOT / "layout/ft_layout.py")
        import fthost   # (ft_layout put conf/ on the path)
        self.fthost = fthost
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.ft_layout = str(ROOT / "layout" / "ft-layout")
        self.sessions = []   # the desktop's session as each KWin step saw it
        self.launches = []   # what was started to reach the host, or to run ft-layout again
        self.during = None   # called while the host's run is under way (another request coming in)
        self.hanging = 0     # how many of the next host runs don't answer in time
        self.apply_hook = None   # the KWin step's own work, on the host

    def frame(self, container, tools=(SPAWN, EXEC), fake_launch=True):
        """The Frame as ft-layout sees it: plasmashell (pid 4242) running the desktop, its environ
        unreadable from inside the container. `tools`: the host launchers the container has. A
        launcher runs the command on the host: ft-layout's main again, out of the container. The
        KWin step (apply_scales) notes the session it found."""
        where = {"container": container}
        real_open, real_listdir = open, os.listdir

        def fake_open(path, *args, **kwargs):
            if path == "/proc/4242/comm":
                return io.StringIO("plasmashell\n")
            if path == "/proc/4242/environ":
                if where["container"]:
                    raise PermissionError(13, "Permission denied", path)
                return io.BytesIO(self.SESSION)
            return real_open(path, *args, **kwargs)

        def popen(cmd, **kwargs):
            self.launches.append(cmd)
            proc = Mock(pid=0)
            if any(t in cmd for t in tools) and self.hanging:
                self.hanging -= 1

                def hang(timeout=None):
                    if timeout is None:   # (after its kill)
                        return -9
                    if self.during:
                        self.during()
                    raise subprocess.TimeoutExpired(cmd, timeout)
                proc.wait.side_effect = hang
            elif any(t in cmd for t in tools):
                def on_host(timeout=None):
                    if self.during:   # (another request in the container, while this one's on its way)
                        self.during()
                    where["container"] = False
                    try:
                        return self.m.main(["ft-layout", *cmd[cmd.index(self.ft_layout) + 1:]])
                    finally:
                        where["container"] = True
                proc.wait.side_effect = on_host
            else:
                proc.wait.return_value = 0
            return proc

        def apply_scales():
            env = self.m.nested_env()
            if not env:
                raise RuntimeError("the Frametop desktop isn't running")
            if self.apply_hook:
                self.apply_hook()
            self.sessions.append(env["DBUS_SESSION_BUS_ADDRESS"])
            return ["output.1.disable"]

        stack = contextlib.ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(patch.object(self.m, "open", side_effect=fake_open, create=True))
        stack.enter_context(patch.object(self.m.os, "listdir",
                                         side_effect=lambda p: ["self", "4242"] if p == "/proc" else real_listdir(p)))
        stack.enter_context(patch.object(self.fthost, "in_container", side_effect=lambda: where["container"]))
        stack.enter_context(patch.object(self.fthost.shutil, "which",
                                         side_effect=lambda name: next((t for t in tools if t.endswith("/" + name)), None)))
        lock = os.path.join(self.tmp.name, "ft-layout.lock")
        stack.enter_context(patch.object(self.m, "LOCK_PATH", lock))
        stack.enter_context(patch.object(self.m, "HOST_SCALE_PENDING", lock + ".host"))
        stack.enter_context(patch.object(self.m, "HOST_SCALE_AGAIN", lock + ".host-again"))
        stack.enter_context(patch.object(self.m, "STREAMS_ONLY_PATH", os.path.join(self.tmp.name, "streams-only")))
        stack.enter_context(patch.object(self.m, "apply_scales", side_effect=apply_scales))
        if fake_launch:
            stack.enter_context(patch.object(self.m.subprocess, "Popen", side_effect=popen))
            stack.enter_context(patch.object(self.m.os, "killpg"))   # (a fake's pid is 0: never ours)

    def scale(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = self.m.main(["ft-layout", "scale"])
        return status, out.getvalue()

    def test_scale_in_the_container_reaches_the_desktop_through_the_host(self):
        self.frame(container=True)
        status, out = self.scale()
        self.assertEqual(status, 0, out)
        self.assertEqual(self.sessions, ["unix:path=/tmp/dbus-test"])   # the desktop's own bus, found on the host
        self.assertIn("kwin: output.1.disable", out)
        self.assertNotIn("isn't running", out)
        # host-spawn itself, on the host's bus: distrobox-host-exec would download it when it wants a newer one
        self.assertEqual(self.launches, [["env", "-C", os.path.expanduser("~"),
                                          f"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/host/run/user/{os.getuid()}/bus",
                                          self.SPAWN, "--no-pty", self.ft_layout, "scale",
                                          "--within", f"{self.m.HOST_SCALE_WITHIN:g}"]])
        self.assertLess(self.m.HOST_SCALE_WITHIN, self.m.HOST_SCALE_TIMEOUT)   # (the host's ends first)

    def test_without_host_spawn_through_distrobox_host_exec(self):
        self.frame(container=True, tools=(self.EXEC,))
        status, out = self.scale()
        self.assertEqual((status, self.sessions), (0, ["unix:path=/tmp/dbus-test"]), out)
        self.assertIn(self.EXEC, self.launches[0])
        self.assertIn(f"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/{os.getuid()}/bus", self.launches[0])

    def test_scale_on_the_host_reads_the_desktop_itself(self):
        self.frame(container=False)
        status, out = self.scale()
        self.assertEqual((status, self.launches, self.sessions), (0, [], ["unix:path=/tmp/dbus-test"]))

    def test_no_host_launcher_says_so(self):
        # Plasma's up; what's missing is the way to the host (Sol, #60 S2). No loop either.
        self.frame(container=True, tools=())
        status, out = self.scale()
        self.assertEqual((status, self.launches, self.sessions), (1, [], []))
        self.assertIn("no host-spawn or distrobox-host-exec", out)
        self.assertNotIn("isn't running", out)

    def test_streams_only_has_no_kwin_to_reach(self):
        self.frame(container=True)
        open(self.m.STREAMS_ONLY_PATH, "w").close()
        status, out = self.scale()
        self.assertEqual((status, self.launches), (1, []))

    def test_a_hanging_launcher_is_ended_at_the_deadline(self):
        # distrobox-host-exec's download of host-spawn, say, with no deadline of its own: the
        # launcher and what it started end, and the log says so. Either launcher.
        for name in ("host-spawn", "distrobox-host-exec"):
            with self.subTest(launcher=name):
                folder = tempfile.mkdtemp(dir=self.tmp.name)
                launcher, child = os.path.join(folder, name), os.path.join(folder, "child")
                with open(launcher, "w") as f:
                    f.write(f"#!/bin/sh\nsleep 60 &\necho $! > {child}\nwait\n")
                os.chmod(launcher, 0o755)
                self.frame(container=True, tools=(launcher,), fake_launch=False)
                started = time.monotonic()
                with patch.object(self.m, "HOST_SCALE_TIMEOUT", 0.5):
                    status, out = self.scale()
                self.assertLess(time.monotonic() - started, 10)
                self.assertEqual(status, 1)
                self.assertIn("gave up waiting", out)
                pid = int(open(child).read())
                for _ in range(50):   # (reaped by whoever adopted it)
                    try:
                        os.kill(pid, 0)
                    except ProcessLookupError:
                        break
                    time.sleep(0.1)
                else:
                    self.fail("the launcher's child outlived the deadline")

    def test_one_trip_to_the_host_at_a_time(self):
        # Another hide, show or move while the host's run is under way: no second launch beside it,
        # one more after it.
        self.frame(container=True)
        asked = []
        def another():
            if not asked:
                asked.append(self.scale())
        self.during = another
        status, out = self.scale()
        self.assertEqual(status, 0, out)
        self.assertEqual(asked[0][0], 0)
        self.assertIn("already under way", asked[0][1])
        self.assertEqual(len(self.launches), 2)   # this one's, then the one asked for meanwhile
        self.assertEqual(len(self.sessions), 2)

    def test_the_host_run_ends_itself_at_its_deadline(self):
        # The launcher left behind doesn't end the host's run (flatpak's session helper keeps it going):
        # the host's `scale --within` ends itself, what it started, and its hold on the layout lock.
        self.frame(container=False, fake_launch=False)
        child = os.path.join(self.tmp.name, "child")
        self.apply_hook = lambda: subprocess.run(["sh", "-c", f"echo $$ > {child}; exec sleep 30"])
        handler = signal.getsignal(signal.SIGALRM)
        out = io.StringIO()
        started = time.monotonic()
        with contextlib.redirect_stdout(out):
            status = self.m.main(["ft-layout", "scale", "--within", "0.5"])
        self.assertLess(time.monotonic() - started, 5)
        self.assertEqual((status, self.sessions), (self.m.HOST_SCALE_DEADLINE_EXIT, []))
        self.assertIn("didn't finish in 0.5 s", out.getvalue())
        self.assertEqual(signal.getitimer(signal.ITIMER_REAL), (0.0, 0.0))
        self.assertEqual(signal.getsignal(signal.SIGALRM), handler)
        with open(self.m.LOCK_PATH, "w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)   # (not held: raises if it were)
        pid = int(open(child).read())
        with self.assertRaises(ProcessLookupError):
            os.kill(pid, 0)

    def test_asked_again_during_a_run_that_timed_out_still_goes(self):
        # A hide queued behind a host run that didn't answer: its pass still runs, after.
        self.frame(container=True)
        self.hanging = 1
        asked = []
        def another():
            if not asked:
                asked.append(self.scale())
        self.during = another
        status, out = self.scale()
        self.assertIn("already under way", asked[0][1])
        self.assertIn("gave up waiting", out)
        self.assertEqual((status, len(self.launches), len(self.sessions)), (0, 2, 1), out)
        self.assertFalse(os.path.exists(self.m.HOST_SCALE_AGAIN))

    def test_a_host_that_keeps_hanging_gets_one_more_try(self):
        self.frame(container=True)
        self.hanging = 99
        self.during = self.scale   # (asked again during every run)
        status, out = self.scale()
        self.assertEqual((status, len(self.launches), self.sessions), (1, 2, []), out)
        self.assertIn("dropped", out)
        self.assertFalse(os.path.exists(self.m.HOST_SCALE_AGAIN))

    def test_host_deadlines_count_like_timeouts(self):
        # The host run ending itself at --within (exit HOST_SCALE_DEADLINE_EXIT) is a timeout too: two in
        # a row, and the pass asked for during the second is dropped, said in the log (Sol, #60 round 3).
        self.frame(container=True)
        def deadline():
            raise self.m.ScaleDeadline()
        self.apply_hook = deadline
        asked = []
        def again():   # (asked again during every run; bounded, so a loop fails rather than hangs)
            asked.append(1)
            if len(asked) > 5:
                raise AssertionError("asked again without end: the host's deadlines aren't counted")
            self.scale()
        self.during = again
        status, out = self.scale()
        self.assertEqual((status, len(self.launches), self.sessions), (1, 2, []), out)
        self.assertEqual(out.count(f"didn't finish in {self.m.HOST_SCALE_WITHIN:g} s"), 2)
        self.assertIn("dropped", out)
        self.assertFalse(os.path.exists(self.m.HOST_SCALE_AGAIN))

    def test_the_host_deadline_has_its_own_exit_status(self):
        self.frame(container=False)
        self.apply_hook = lambda: (_ for _ in ()).throw(self.m.ScaleDeadline())
        with contextlib.redirect_stdout(io.StringIO()):
            status = self.m.main(["ft-layout", "scale", "--within", "80"])
        self.assertEqual(status, self.m.HOST_SCALE_DEADLINE_EXIT)
        self.assertNotIn(self.m.HOST_SCALE_DEADLINE_EXIT, (0, 1, 2))   # (ft-layout's own: done, error, usage)

    def test_follow_after_a_command_hands_on_to_a_scale_run(self):
        # kwin_follow runs under the layout lock (reset, capture, save, use, desktopless' shown_again),
        # which the host's `scale` waits for: an ft-layout scale here, started, not waited on, which
        # has the deadline and the one-at-a-time.
        self.frame(container=True)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.m.kwin_follow()
        self.assertEqual(self.launches, [[self.ft_layout, "scale"]])
        self.assertIn("kwin: on the host", out.getvalue())


class HostProtocols(unittest.TestCase):
    def test_fractional_scale_required_without_warning_string(self):
        m = load_module("scale_update_check", ROOT / "scripts/update-check.py")
        lib = b"wl_compositor isn't supported by the host compositor\0wp_fractional_scale_manager_v1\0"
        for supported in (False, True):
            with self.subTest(supported=supported):
                built = b"wl_compositor\0" + (b"wp_fractional_scale_manager_v1\0" if supported else b"")
                def read(path, mode):
                    return io.BytesIO(lib if str(path).endswith("libkwin.so.6") else built)
                # realpath stays put: on a host with KWin it follows the real libkwin.so.6 link.
                with patch.object(m.glob, "glob", return_value=["/usr/lib/libkwin.so.6"]), \
                     patch.object(m.os.path, "realpath", side_effect=lambda p: p), \
                     patch.object(m, "ft_screens_binary", return_value="/tmp/ft-screens"), \
                     patch("builtins.open", side_effect=read), patch.object(m, "report") as report:
                    m.check_kwin_host_protocols()
                self.assertEqual(report.call_args.args[0], "ok" if supported else "FAIL")
                if not supported:
                    self.assertIn("wp_fractional_scale_manager_v1", report.call_args.args[2])


if __name__ == "__main__":
    unittest.main()
