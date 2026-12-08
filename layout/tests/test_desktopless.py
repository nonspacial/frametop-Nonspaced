"""ft-layout desktopless (docs/desktopless.md), without a headset or a host: on hides the screens
and the Linux PC's displays, floats the Frame's windows and opens the PC's as panels (shown ones
first, then by recent use, while panels are free), fanned in front; off puts everything back
and keeps where each PC app's panel was. ft-screens, ft-floatd, ft-stream and the host's API are
fakes that record."""
import importlib.util
import math
import pathlib
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parents[1]


def load_modules(tmp):
    spec = importlib.util.spec_from_file_location("desktopless_layout", HERE / "ft_layout.py")
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.CONF_PATH = str(tmp / "frametop.conf")  # none: the screens backend
    m.LAYOUT_PATH = str(tmp / "layout.json")
    sys.path.insert(0, str(HERE))
    import ft_windows
    importlib.reload(ft_windows).L = m
    import ft_desktopless
    d = importlib.reload(ft_desktopless)
    d.L = m
    d.SEEN_PATH = str(tmp / "seen.json")
    d.LOCK = str(tmp / "desktopless.lock")
    return m, d


def window(address, cls, focus, shown=False, workspace="12", app=None, width=1200, height=800):
    return {"address": address, "class": cls, "title": cls, "width": width, "height": height, "output": None,
            "workspace": workspace, "focus": focus, "shown": shown, "floating": False, "at": [0, 0], "app": app}


class Screens:
    """ft-screens: answers what desktopless asks, records the rest."""
    def __init__(self):
        self.asked = []
        self.running = set()
        self.room = 99   # panels SteamVR makes before it makes no more

    def ask(self, text):
        self.asked.append(text)
        w = text.split()
        if w[0] == "head":
            return "ok 0 1.6 0 0"
        if w[0] == "remotes":
            return f"ok {len(self.running)} " + " ".join(f"{n}:c:live:1x1" for n in sorted(self.running))
        if w[0] == "remote" and w[2] == "start":
            if int(w[1]) not in self.running and len(self.running) >= self.room:
                raise RuntimeError("error SteamVR made no panel (too many overlays?)")
            self.running.add(int(w[1]))
        if w[0] == "remote" and w[2] == "stop":
            self.running.discard(int(w[1]))
        if w[0] == "get":
            # facing you 1.3 m ahead, 0.9 m wide, 0.5 m tall
            return "ok " + " ".join(map(str, [0, 1.5, -1.3, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0.9, 0.5, 0])) + " none"
        return "ok"


class Desktopless(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.m, self.d = load_modules(pathlib.Path(self.tmp.name))
        self.api, self.floats = [], []
        self.scaling = False   # (the PC takes a scale for its windows)
        self.windows = [window("0x10", "slack", 3, app="slack.desktop"),
                        window("0x20", "brave", 1, shown=True, app="brave.desktop"),
                        window("0x30", "foot", 0, shown=True),
                        window("0x40", "scratch", 2, workspace="special:magic")]
        self.screens = Screens()

        def fake_request(address, method, path, body=None, timeout=2.0, port=0, **kw):
            self.api.append((method, path, body))
            if path == "/api/frametop/windows" and method == "GET":
                return 200, {"windows": self.windows, "outputs": [], "locked": False, "scaling": self.scaling}
            if path == "/api/frametop/windows/open":
                return 200, {"address": "0x99", "output": "FT-W1"}
            return 200, {"status": True}

        self.d.W.ft_hostapi.request = fake_request
        self.d.W.ft_hostapi.post_json = lambda a, p, b, timeout=20.0, port=0, **kw: fake_request(a, "POST", p, b, port=port)
        self.m.run_stream = lambda *a, timeout=60, stdin=None: (0, "paired", "")
        self.m.screens_socket = lambda: self.screens

        def fake_float(text, timeout=6.0):
            self.floats.append(text)
            return "ok 21" if text == "float all" else "ok"

        self.m.ask_float = fake_float
        self.m.streams_only = lambda: False
        self.d.start_watch = lambda: None
        self.d.stop_watch = lambda: None
        self.m.save_layout({"mode": "custom", "screens": [{}, {"hidden": True}, {}],
                            "hosts": [{"name": "linuxpc", "address": "192.0.2.30", "windows": {"port": 48989},
                                       "desktopless": True,
                                       "displays": [{"id": "linuxpc-dp-2", "client": "frametop-linuxpc-dp-2",
                                                     "app": "display:DP-2", "size": [5120, 1440]}]},
                                      {"name": "gamepc", "address": "192.0.2.40",
                                       "displays": [{"id": "gamepc-1", "client": "frametop-gamepc-1",
                                                     "app": "display:1", "size": [3840, 2160]}]}]})
        self.m.screen_count = lambda layout=None: 3
        self.m.native_count = lambda layout=None: 3

    def tearDown(self):
        sys.path.remove(str(HERE))
        self.tmp.cleanup()

    def panels(self, layout=None):
        layout = layout or self.m.load_layout()
        return [d for h in layout["hosts"] for d in h.get("displays", []) if d.get("window")]

    def test_the_fan_is_in_front_and_faces_you(self):
        poses = self.d.arc([(0.9, 0.5)] * 3)
        xs = [t["pos"][0] for t in poses]
        self.assertAlmostEqual(xs[1], 0.0, places=6)               # the middle one straight ahead
        self.assertAlmostEqual(xs[0], -xs[2], places=6)            # the others either side
        for t in poses:
            self.assertLess(t["pos"][2], 0)                        # in front
            dist = math.dist((0, 0, 0), t["pos"])
            self.assertAlmostEqual(dist, self.d.ARC_DISTANCE, delta=0.2)
            self.assertAlmostEqual(t["face"][1], self.d.ARC_PITCH)  # one row, a little below the eyes
        self.assertLess(poses[0]["face"][0] * poses[2]["face"][0], 0)  # turned towards you

    def test_a_long_fan_goes_on_in_a_row_above(self):
        poses = self.d.arc([(0.6, 0.4)] * 8)   # 5 to a row at 1.3 m
        pitches = sorted({round(t["face"][1], 3) for t in poses})
        self.assertEqual(len(pitches), 2)
        self.assertEqual(pitches[0], self.d.ARC_PITCH)
        self.assertGreater(pitches[1], pitches[0] + 17)   # (0.4 m tall: about 17.5 degrees)

    def test_shown_windows_first_then_the_most_recently_used(self):
        ranked = sorted(self.windows[:3], key=self.d.rank)
        self.assertEqual([w["address"] for w in ranked], ["0x30", "0x20", "0x10"])

    def test_on_hides_the_desktops_and_brings_every_window_out(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))
        linuxpc, gamepc = layout["hosts"]
        self.assertTrue(linuxpc["displays"][0].get("hidden"))        # the Linux PC's display: hidden
        self.assertFalse(gamepc["displays"][0].get("hidden"))       # one without a windows instance: as it was
        self.assertEqual(layout["desktopless"]["before"], {"screens": [1], "remotes": [], "hosts": ["linuxpc"]})
        for n in (1, 2, 3, 101):
            self.assertIn(f"conceal {n}", self.screens.asked)
        self.assertEqual(self.floats, ["float keep", "float all"])
        # the special workspace's window stays; the rest come out shown first, then by recent use
        self.assertEqual([d["app"] for d in self.panels(layout)], ["window:0x30", "window:0x20", "window:0x10"])
        self.assertEqual([d["key"] for d in self.panels(layout)], ["linuxpc|foot", "linuxpc|brave.desktop", "linuxpc|slack.desktop"])
        # ...and ft-screens hears each one's app: its tiles remember the app, not the window
        starts = [a for a in self.screens.asked if a.startswith("remote ") and " start " in a and "window:" in a]
        self.assertEqual([a.split()[10] for a in starts], ["key=foot", "key=brave.desktop", "key=slack.desktop"])
        # the Frame's floating panel 21 is fanned out with them
        self.assertTrue(any(a.startswith("place 21 ") for a in self.screens.asked))
        self.assertEqual(self.m.load_layout()["desktopless"]["on"], True)
        self.assertEqual(self.d.read_seen(), {"linuxpc": {"0x10", "0x20", "0x30"}})

    def test_on_opens_only_as_many_as_there_are_panels(self):
        self.m.REMOTE_MAX = 4   # 2 displays + 2 window panels
        self.d.command(["on"])
        self.assertEqual([d["app"] for d in self.panels()], ["window:0x30", "window:0x20"])

    def test_when_steamvr_makes_no_more_panels_the_rest_wait(self):
        self.screens.room = 1   # one window panel (the fake starts no display streams)
        self.d.command(["on"])
        layout = self.m.load_layout()
        self.assertEqual([d["app"] for d in self.panels(layout)], ["window:0x30"])   # no entry left for the others
        self.assertEqual(layout["desktopless"]["full"], 3)
        self.assertNotIn("0x20", self.d.read_seen()["linuxpc"])
        # one closes: the next comes out in its place
        host = layout["hosts"][0]
        self.d.W.window_close(layout, host, self.panels(layout)[0])
        self.screens.running.discard(103)
        self.d.open_windows(self.screens, (0, 1.6, 0), 0.0, self.d.read_seen())
        self.assertEqual([d["app"] for d in self.panels()], ["window:0x20"])

    def test_one_you_sent_back_stays_on_the_pc(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        host = layout["hosts"][0]
        self.d.W.window_close(layout, host, next(d for d in host["displays"] if d.get("app") == "window:0x20"))
        self.windows.append(window("0x50", "gimp", 0, shown=True))
        layout = self.m.load_layout()
        seen = self.d.read_seen()
        self.assertEqual(self.d.open_windows(self.screens, (0, 1.6, 0), 0.0, seen), 1)  # only the new one
        self.assertEqual(sorted(d["app"] for d in self.panels()), ["window:0x10", "window:0x30", "window:0x50"])

    def test_off_puts_everything_back_and_keeps_the_places(self):
        self.d.command(["on"])
        self.screens.asked.clear()
        self.api.clear()
        self.d.command(["off"])
        layout = self.m.load_layout()
        self.assertEqual(self.panels(layout), [])
        released = sorted(b["address"] for m, p, b in self.api if p == "/api/frametop/windows/release")
        self.assertEqual(released, ["0x10", "0x20", "0x30"])
        self.assertEqual([bool(s.get("hidden")) for s in layout["screens"]], [False, True, False])  # as before
        self.assertFalse(layout["hosts"][0]["displays"][0].get("hidden"))
        self.assertIn("reveal 101", self.screens.asked)
        self.assertNotIn("reveal 2", self.screens.asked)
        self.assertEqual(self.floats[-1], "dock desktopless")
        self.assertFalse(layout["desktopless"]["on"])
        self.assertEqual(sorted(layout["desktopless"]["places"]), ["linuxpc|brave.desktop", "linuxpc|foot", "linuxpc|slack.desktop"])

    def test_an_app_that_was_not_out_keeps_its_place(self):
        layout = self.m.load_layout()
        layout["desktopless"] = {"on": False, "places": {"linuxpc|gimp.desktop": [{"pos": [0, 0, -1]}]}}
        self.m.save_layout(layout)
        self.d.command(["on"])
        self.d.command(["off"])
        self.assertIn("linuxpc|gimp.desktop", self.m.load_layout()["desktopless"]["places"])

    def test_next_time_an_app_opens_where_it_was(self):
        self.d.command(["on"])
        self.d.command(["off"])
        layout = self.m.load_layout()
        layout["desktopless"]["places"]["linuxpc|slack.desktop"] = [{"pos": [1.0, 0.2, -0.8], "face": [-50, 5],
                                                                  "roll": 0, "metres": 1.5}]
        self.m.save_layout(layout)
        self.d.command(["on"])
        slack = next(d for d in self.panels() if d["app"] == "window:0x10")
        self.assertEqual((slack["pos"], slack["metres"]), ([1.0, 0.2, -0.8], 1.5))

    def profile(self, name, **kw):
        layout = self.m.load_layout()
        layout.setdefault("layouts", {})[name] = []
        layout.setdefault("profiles", {})[name] = dict(kw)
        self.m.save_layout(layout)

    def test_a_profile_keeps_whether_it_was_desktopless_and_its_pc_apps(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        profile = {}
        self.d.capture(layout, profile)
        self.assertTrue(profile["desktopless"]["on"])
        self.assertEqual(sorted(profile["desktopless"]["places"]), ["linuxpc|brave.desktop", "linuxpc|foot", "linuxpc|slack.desktop"])
        self.d.command(["off"])
        profile = {}
        self.d.capture(self.m.load_layout(), profile)
        self.assertEqual(profile["desktopless"], {"on": False})

    def test_using_a_desktopless_profile_hides_the_desktops_before_they_are_arranged(self):
        self.profile("Work", hidden=[], desktopless={"on": True, "places": {}})
        layout = self.m.load_layout()
        self.assertEqual(self.d.use_profile(layout, "Work"), "on")
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))
        self.assertTrue(layout["hosts"][0]["displays"][0].get("hidden"))
        self.assertEqual(layout["desktopless"]["before"], {"screens": [1], "remotes": [], "hosts": ["linuxpc"]})
        self.assertEqual(self.screens.asked, [])   # (nothing shown or hidden yet: the arrangement does it)

    def test_its_pc_apps_that_are_not_open_start_where_they_were(self):
        place = {"pos": [1.0, 0.2, -0.8], "face": [-50, 5], "roll": 0, "metres": 1.5}
        self.profile("Work", desktopless={"on": True, "places": {"linuxpc|gimp.desktop": [place],
                                                                 "linuxpc|slack.desktop": [place],
                                                                 "linuxpc|foot": [place]}})
        layout = self.m.load_layout()
        self.d.use_profile(layout, "Work")
        self.m.save_layout(layout)
        self.d.resume("Work", mode="on")
        opened = [b["app"] for m, p, b in self.api if p == "/api/frametop/windows/open"]
        self.assertEqual(opened, ["gimp.desktop"])   # slack is open; foot has no desktop file
        gimp = next(d for d in self.panels() if d["app"] == "window:0x99")
        self.assertEqual((gimp["key"], gimp["pos"], gimp["metres"]), ("linuxpc|gimp.desktop", [1.0, 0.2, -0.8], 1.5))
        self.assertIn("0x99", self.d.read_seen()["linuxpc"])   # (the watcher leaves it alone)

    def test_its_windows_come_out_at_their_apps_scale(self):
        self.scaling = True
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["scale"] = 1.6
        layout["hosts"][0]["windows"]["scales"] = {"foot": 1.25}
        self.m.save_layout(layout)
        self.d.command(["on"])
        self.assertEqual({d["key"]: (d["scale"], d["pc_app"]) for d in self.panels()},
                         {"linuxpc|slack.desktop": (1.6, "slack.desktop"), "linuxpc|brave.desktop": (1.6, "brave.desktop"),
                          "linuxpc|foot": (1.25, "foot")})

    def test_a_profiles_app_starts_at_its_scale(self):
        self.scaling = True
        place = {"pos": [1.0, 0.2, -0.8], "face": [-50, 5], "roll": 0, "metres": 1.5}
        self.profile("Work", desktopless={"on": True, "places": {"linuxpc|gimp.desktop": [place]}})
        layout = self.m.load_layout()
        layout["hosts"][0]["windows"]["scales"] = {"gimp.desktop": 2.0}
        self.d.use_profile(layout, "Work")
        self.m.save_layout(layout)
        self.d.resume("Work", mode="on")
        body = next(b for m, p, b in self.api if p == "/api/frametop/windows/open")
        self.assertEqual((body["app"], body["scale"]), ("gimp.desktop", 2.0))

    def test_a_windows_pcs_start_menu_apps_start_too(self):
        place = {"pos": [1.0, 0.2, -0.8], "face": [-50, 5], "roll": 0, "metres": 1.5}
        self.profile("Work", desktopless={"on": True, "places": {"linuxpc|Accessories/Paint.lnk": [place]}})
        layout = self.m.load_layout()
        self.d.use_profile(layout, "Work")
        self.m.save_layout(layout)
        self.d.resume("Work", mode="on")
        opened = [b["app"] for m, p, b in self.api if p == "/api/frametop/windows/open"]
        self.assertEqual(opened, ["Accessories/Paint.lnk"])
        paint = next(d for d in self.panels() if d["app"] == "window:0x99")
        self.assertEqual((paint["key"], paint["label"]), ("linuxpc|Accessories/Paint.lnk", "Paint"))

    def test_using_a_profile_that_was_not_desktopless_puts_the_windows_back(self):
        self.d.command(["on"])
        self.profile("Home", hidden=[3], desktopless={"on": False})
        layout = self.m.load_layout()
        self.m.use_hidden(layout, "Home")
        self.assertEqual(self.d.use_profile(layout, "Home"), "off")
        self.m.save_layout(layout)
        layout = self.m.load_layout()
        self.assertEqual(self.panels(layout), [])
        self.assertFalse(layout["desktopless"]["on"])
        self.assertEqual([bool(s.get("hidden")) for s in layout["screens"]], [False, False, True])  # the profile's
        self.assertFalse(layout["hosts"][0]["displays"][0].get("hidden"))   # (it showed before)
        self.floats.clear()
        self.d.resume("Home", mode="off")
        self.assertEqual(self.floats, ["dock desktopless"])

    def test_a_profile_saved_with_the_mode_off_leaves_floating_windows_floating(self):
        self.profile("Couch", desktopless={"on": False})
        layout = self.m.load_layout()
        mode = self.d.use_profile(layout, "Couch")
        self.assertIsNone(mode)
        self.d.resume("Couch", mode=mode)
        self.assertEqual(self.floats, [])

    def test_a_profile_saved_while_on_keeps_what_was_hidden_before(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        layout.setdefault("profiles", {})["Work"] = {"remote": {"linuxpc-dp-2": {"pos": [0, 0, -1]}}}
        self.m.capture_profile(layout, "Work")
        self.assertEqual(layout["profiles"]["Work"]["hidden"], [2])
        self.assertFalse(layout["profiles"]["Work"]["remote"]["linuxpc-dp-2"]["hidden"])
        self.m.save_layout(layout)
        self.d.command(["off"])
        layout = self.m.load_layout()
        layout["layouts"] = {"Work": []}
        self.m.use_hidden(layout, "Work")
        self.d.use_profile(layout, "Work")
        self.assertEqual(layout["desktopless"]["before"], {"screens": [1], "remotes": [], "hosts": ["linuxpc"]})

    def test_a_panel_out_before_the_mode_stays_on_the_pc_once_sent_back(self):
        layout = self.m.load_layout()
        host = layout["hosts"][0]
        self.d.W.window_add(layout, host, 48989, "0x20", "brave", (1200, 800))
        self.d.command(["on"])
        layout = self.m.load_layout()
        host = layout["hosts"][0]
        self.d.W.window_close(layout, host, next(d for d in host["displays"] if d.get("app") == "window:0x20"))
        self.assertEqual(self.d.open_windows(self.screens, (0, 1.6, 0), 0.0, self.d.read_seen()), 0)

    def test_a_second_window_of_an_app_takes_its_next_place(self):
        a = {"pos": [1.0, 0.0, -1.0], "face": [-40, 0], "roll": 0, "metres": 1.0}
        b = {"pos": [-1.0, 0.0, -1.0], "face": [40, 0], "roll": 0, "metres": 1.0}
        layout = self.m.load_layout()
        layout["desktopless"] = {"on": False, "places": {"linuxpc|foot": [a, b]}}
        self.m.save_layout(layout)
        self.d.command(["on"])
        self.windows.append(window("0x60", "foot", 0, shown=True))
        self.d.open_windows(self.screens, (0, 1.6, 0), 0.0, self.d.read_seen())
        foot = {d["app"]: d["pos"] for d in self.panels() if d.get("key") == "linuxpc|foot"}
        self.assertEqual(foot, {"window:0x30": a["pos"], "window:0x60": b["pos"]})

    def test_a_profile_from_before_desktopless_mode_keeps_the_mode(self):
        self.d.command(["on"])
        self.profile("Old", hidden=[])
        layout = self.m.load_layout()
        self.m.use_hidden(layout, "Old")     # (shows every screen)
        self.assertEqual(self.d.use_profile(layout, "Old"), "on")
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))

    def test_the_desktop_starts_desktopless_again(self):
        self.d.command(["on"])
        self.floats.clear()
        watched = []
        self.d.start_watch = lambda: watched.append(1)
        self.d.resume(wait=0)
        self.assertEqual(self.floats, ["windows", "float all"])
        self.assertEqual(watched, [1])
        self.d.command(["off"])
        self.floats.clear()
        self.d.resume(wait=0)
        self.assertEqual(self.floats, [])   # off, and no profile: nothing to do

    def test_a_pc_stays_out_by_default_and_the_frame_is_in(self):
        layout = self.m.load_layout()
        layout["hosts"][0].pop("desktopless")
        self.m.save_layout(layout)
        self.d.command(["on"])
        layout = self.m.load_layout()
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))   # the Frame: in
        self.assertFalse(layout["hosts"][0]["displays"][0].get("hidden"))  # the PC's display stays
        self.assertEqual(self.panels(layout), [])                          # and its windows stay on it
        self.assertNotIn("conceal 101", self.screens.asked)
        self.assertEqual(self.floats, ["float keep", "float all"])
        self.assertFalse(any(p == "/api/frametop/windows" for _, p, _ in self.api))

    def test_the_frame_can_stay_out(self):
        self.d.command(["frame", "off"])
        self.d.command(["on"])
        layout = self.m.load_layout()
        self.assertEqual([bool(s.get("hidden")) for s in layout["screens"]], [False, True, False])
        self.assertEqual(self.floats, [])                                  # its windows stay on the screens
        self.assertTrue(layout["hosts"][0]["displays"][0].get("hidden"))   # the PC in the mode: out as panels
        self.assertEqual(len(self.panels(layout)), 3)
        self.d.command(["off"])
        layout = self.m.load_layout()
        self.assertEqual(self.floats, [])                                  # nothing to dock
        self.assertIs(layout["desktopless"]["frame"], False)               # the switch outlasts the mode
        self.assertEqual(self.d.sources(layout)["frame"], False)

    def test_a_pc_switched_in_and_out_while_on(self):
        layout = self.m.load_layout()
        layout["hosts"][0].pop("desktopless")
        self.m.save_layout(layout)
        self.d.command(["on"])
        self.d.command(["host", "linuxpc", "on"])
        layout = self.m.load_layout()
        self.assertTrue(layout["hosts"][0]["displays"][0].get("hidden"))
        self.assertIn("conceal 101", self.screens.asked)
        self.assertEqual(len(self.panels(layout)), 3)
        self.screens.asked.clear()
        self.d.command(["host", "linuxpc", "off"])
        layout = self.m.load_layout()
        self.assertEqual(self.panels(layout), [])
        self.assertFalse(layout["hosts"][0]["displays"][0].get("hidden"))
        self.assertIn("reveal 101", self.screens.asked)
        self.assertNotIn("desktopless", layout["hosts"][0])
        self.assertIn("linuxpc|foot", layout["desktopless"]["places"])        # where its panels were, kept
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))   # the Frame: still in
        self.assertNotIn("linuxpc", self.d.read_seen())

    def test_a_pc_without_a_windows_instance_cannot_be_in(self):
        with self.assertRaises(RuntimeError):
            self.d.command(["host", "gamepc", "on"])
        self.assertEqual(self.d.sources(self.m.load_layout())["hosts"],
                         [{"name": "linuxpc", "on": True, "windows": True}, {"name": "gamepc", "on": False, "windows": False}])

    def test_the_frame_switched_out_and_in_while_on(self):
        self.d.command(["on"])
        self.floats.clear()
        self.screens.asked.clear()
        self.d.command(["frame", "off"])
        layout = self.m.load_layout()
        self.assertEqual([bool(s.get("hidden")) for s in layout["screens"]], [False, True, False])
        self.assertEqual(self.floats, ["dock desktopless"])
        self.assertIn("reveal 1", self.screens.asked)
        self.assertNotIn("reveal 2", self.screens.asked)
        self.assertTrue(layout["hosts"][0]["displays"][0].get("hidden"))   # the PC: still in
        self.floats.clear()
        self.d.command(["frame", "on"])
        layout = self.m.load_layout()
        self.assertTrue(all(s.get("hidden") for s in layout["screens"]))
        self.assertEqual(self.floats, ["float keep", "float all"])
        self.assertEqual(layout["desktopless"]["before"]["screens"], [1])
        self.assertTrue(any(a.startswith("place 21 ") for a in self.screens.asked))

    def test_off_puts_back_what_an_older_version_took(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        layout["hosts"][0].pop("desktopless")   # (before the switches: every PC with an instance was in)
        layout["desktopless"]["before"].pop("hosts")
        self.m.save_layout(layout)
        self.d.command(["host", "linuxpc", "off"])   # out already, but its panels still out: they go back
        layout = self.m.load_layout()
        self.assertEqual(self.panels(layout), [])
        self.assertFalse(layout["hosts"][0]["displays"][0].get("hidden"))
        self.d.command(["on"])
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True   # (an older version's: no marker, nor "marked")
        layout["desktopless"]["before"].pop("hosts")
        layout["desktopless"].pop("marked")
        self.m.save_layout(layout)
        self.d.command(["off"])
        self.assertFalse(self.m.load_layout()["hosts"][0]["displays"][0].get("hidden"))

    def test_a_profile_keeps_an_older_versions_held_pc_display_hidden(self):
        # on, from before the switches (linuxpc in, no "desktopless" on it): a profile that hides its display
        layout = {"screens": [{}, {}, {}],
                  "hosts": [{"name": "linuxpc", "address": "10.0.0.2", "windows": {"port": 9999},
                             "displays": [{"id": "linuxpc-1", "hidden": True}]}],
                  "desktopless": {"on": True, "places": {}, "before": {"screens": [], "remotes": ["linuxpc-1"]}},
                  "profiles": {"Normal": {"desktopless": {"on": False}, "remote": {"linuxpc-1": {"hidden": True}}}}}
        self.assertEqual(self.d.profile_before(layout, "Normal")["remotes"], ["linuxpc-1"])
        self.d.stop_watch = self.d.write_seen = lambda *a: None
        self.d.close_panels = lambda *a, **kw: None
        self.assertEqual(self.d.use_profile(layout, "Normal"), "off")
        self.assertTrue(layout["hosts"][0]["displays"][0].get("hidden"))

    def test_a_profile_saved_with_the_frame_out_keeps_its_hidden_screens(self):
        layout = {"screens": [{}, {"hidden": True}, {"hidden": True}],
                  "hosts": [{"name": "linuxpc", "address": "10.0.0.2", "windows": {"port": 9999}, "desktopless": True,
                             "displays": []}],
                  "desktopless": {"on": True, "frame": False, "places": {},
                                  "before": {"screens": [1], "remotes": [], "hosts": ["linuxpc"]}}}
        self.m.screens_socket = lambda: (_ for _ in ()).throw(RuntimeError("no screens"))
        profile = {"hidden": [2, 3], "remote": {}}
        self.d.capture(layout, profile)
        self.assertEqual(profile["hidden"], [2, 3])

    def test_its_hiding_never_puts_a_pcs_monitor_away(self):
        """The mode hides the PC's display panels but its monitors stay on (its windows float from them):
        its hiding is "desktopless", which never turns a monitor off (#23), and a panel the user had
        hidden before stays the user's; off, the mode's go and the user's stay."""
        import ft_hostmonitors
        layout = self.m.load_layout()
        layout["hosts"][0]["monitors"] = True
        layout["hosts"][0]["backend"] = "kscreen"   # (a KDE PC: the user's hiding puts a monitor away there)
        layout["hosts"][0]["displays"].append({"id": "linuxpc-hdmi", "client": "c", "app": "display:HDMI-A-1",
                                               "size": [1920, 1080], "hidden": True})
        self.m.save_layout(layout)
        self.d.command(["on"])
        host = self.m.load_layout()["hosts"][0]
        dp2, hdmi = host["displays"][0], host["displays"][1]
        self.assertTrue(dp2.get("hidden"))
        self.assertFalse(ft_hostmonitors.put_away(host, dp2))
        self.assertTrue(ft_hostmonitors.put_away(host, hdmi), "the user's own hiding")
        self.d.command(["off"])
        host = self.m.load_layout()["hosts"][0]
        self.assertFalse(host["displays"][0].get("hidden"))
        self.assertIs(host["displays"][1].get("hidden"), True)

    def test_a_panel_you_hide_during_the_mode_stays_hidden_after_it(self):
        """Astra K4: hidden by hand while the mode is on (its "hidden" the user's, true, over the mode's
        marker), a panel stays hidden when the mode goes off, and when its PC is taken out of the mode;
        only the mode's own hiding goes."""
        for leave in (["off"], ["host", "linuxpc", "off"]):
            layout = self.m.load_layout()
            layout["hosts"][0]["displays"][0].pop("hidden", None)
            layout["hosts"][0]["desktopless"] = True
            self.m.save_layout(layout)
            self.d.command(["on"])
            layout = self.m.load_layout()
            self.assertEqual(layout["hosts"][0]["displays"][0]["hidden"], "desktopless", leave)
            layout["hosts"][0]["displays"][0]["hidden"] = True   # you hide it, still in the mode
            self.m.save_layout(layout)
            self.screens.asked.clear()
            self.d.command(leave)
            self.assertIs(self.m.load_layout()["hosts"][0]["displays"][0].get("hidden"), True, leave)
            self.assertNotIn("reveal 101", self.screens.asked, leave)
            if leave != ["off"]:
                self.d.command(["off"])

    def test_opting_a_pc_in_hides_its_displays_as_the_modes(self):
        """A PC switched into the mode while it's on (#23): its displays hidden as the mode's
        ("desktopless"), so its monitors stay on; one the user had hidden stays the user's."""
        import ft_hostmonitors
        layout = self.m.load_layout()
        layout["hosts"][0].pop("desktopless")
        layout["hosts"][0]["monitors"] = True
        self.m.save_layout(layout)
        self.d.command(["on"])
        self.d.command(["host", "linuxpc", "on"])
        host = self.m.load_layout()["hosts"][0]
        self.assertEqual(host["displays"][0]["hidden"], "desktopless")
        self.assertFalse(ft_hostmonitors.put_away(host, host["displays"][0]))

    def test_an_older_layout_in_the_mode_is_migrated_before_streams_start(self):
        """Saved with the mode on by a build before the marker (#23): the mode's `hidden: true` on
        a held PC's display, not the user's (before.remotes), becomes the mode's before any stream is
        decided on, so its monitor isn't put away at startup; the user's stays."""
        layout = self.m.load_layout()
        host = layout["hosts"][0]
        host["monitors"] = True
        host["displays"].append({"id": "linuxpc-hdmi", "client": "c", "app": "display:HDMI-A-1", "size": [1920, 1080], "hidden": True})
        host["displays"][0]["hidden"] = True
        layout["desktopless"] = {"on": True, "places": {}, "before": {"screens": [], "remotes": ["linuxpc-hdmi"], "hosts": ["linuxpc"]}}
        self.m.save_layout(layout)
        self.assertTrue(self.d.migrate(layout))
        self.assertEqual([d["hidden"] for d in host["displays"]], ["desktopless", True])
        self.assertFalse(self.d.migrate(layout), "once")
        # the user hides it afterwards, still in the mode: theirs, never migrated (#23)
        host["displays"][0]["hidden"] = True
        self.assertFalse(self.d.migrate(layout))
        self.assertIs(host["displays"][0]["hidden"], True)

    def test_a_layout_made_in_the_mode_now_is_never_migrated(self):
        self.d.command(["on"])
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True   # the user's, after the mode came on
        self.assertFalse(self.d.migrate(layout))
        self.assertIs(layout["hosts"][0]["displays"][0]["hidden"], True)

    def test_the_frames_outputs_come_back_on_before_its_windows_dock(self):
        """The mode hid the Frame's screens, and a scale pass meanwhile turned their outputs off (#23):
        turning the mode off, or the Frame out of it, KWin's outputs follow, the
        shown screens' on again, before the windows dock onto them."""
        for off in (["off"], ["frame", "off"]):
            self.d.command(["on"])
            done = []
            for name in ("kwin_follow",):
                old = getattr(self.m, name)
                setattr(self.m, name, lambda: done.append("outputs"))
                self.addCleanup(setattr, self.m, name, old)
            old_dock = self.d.dock
            self.d.dock = lambda: done.append("dock")
            self.addCleanup(setattr, self.d, "dock", old_dock)
            self.d.command(off)
            self.assertEqual(done, ["outputs", "dock"], off)
            self.d.command(["frame", "on"])
            self.d.command(["off"])

    def test_on_records_the_pcs_it_holds(self):
        self.d.command(["on"])
        self.assertEqual(self.m.load_layout()["desktopless"]["before"]["hosts"], ["linuxpc"])
        self.d.command(["host", "linuxpc", "off"])
        self.assertEqual(self.m.load_layout()["desktopless"]["before"]["hosts"], [])

    def test_toggle_and_status(self):
        self.d.command(["toggle"])
        self.assertTrue(self.m.load_layout()["desktopless"]["on"])
        self.d.command(["toggle"])
        self.assertFalse(self.m.load_layout()["desktopless"]["on"])
        with self.assertRaises(RuntimeError):
            self.d.command(["sideways"])


if __name__ == "__main__":
    unittest.main()
