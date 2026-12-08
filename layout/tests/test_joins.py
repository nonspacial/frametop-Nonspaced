"""Panels joined in VR (edge snapping, #20; layout/ft_joins.py): ft-screens' `ft-layout join` kept in
the layout file, a desktop screen's join by its number and a remote display's by its id; a profile
saved with joins and snap points opens with them again (sent to ft-screens as `join`); a preset joins
none; capture takes ft-screens' joins as they are. The layout file is in a temp folder; ft-screens is
faked.

  python3 layout/tests/test_joins.py
"""
import importlib.util
import json
import pathlib
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
import ft_joins  # noqa: E402


def load_layout_module():
    path = pathlib.Path(__file__).resolve().parents[1] / "ft_layout.py"
    spec = importlib.util.spec_from_file_location("joins_layout", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def fresh(tmp):
    """The module loaded afresh (its functions as they were), its files in `tmp`."""
    module = load_layout_module()
    module.CONF_PATH = str(tmp / "frametop.conf")  # none: the screens backend
    module.LAYOUT_PATH = str(tmp / "layout.json")
    module.ANCHOR_PATH = str(tmp / "anchor.json")
    module.STREAMS_ONLY_PATH = str(tmp / "streams-only")
    module.log = lambda *a: None
    return module


class FakeScreens:
    """ft-screens with every screen up, a head pose, and its joins; what it's asked is recorded."""

    def __init__(self, count, joins=""):
        self.count, self.joins, self.asked = count, joins, []

    def ask(self, text, timeout=10.0):
        self.asked.append(text)
        if text == "screens":
            return "ok " + str(self.count) + "".join(f" {i + 1}:1" for i in range(self.count))
        if text == "head":
            return "ok 0.0 1.6 0.0 0.0"
        if text == "joins":
            return f"ok {self.joins} glow - kde -"
        if text.startswith("get "):
            return "ok 0 1.6 -2  1 0 0  0 1 0  0 0 1  1.6 0.9 0.000 none"
        return "ok"


def layout_with_remote():
    return {"mode": "custom",
            "screens": [{"size": [1920, 1080], "pos": [0, 0, -2], "face": [0, 0], "roll": 0},
                        {"size": [1920, 1080], "pos": [1.7, 0, -2], "face": [-40, 0], "roll": 0},
                        {"size": [1920, 1080], "pos": [0, 1, -2], "face": [0, 20], "roll": 0}],
            "hosts": [{"name": "desk", "address": "192.0.2.20",
                       "displays": [{"id": "desk-oled", "client": "frametop-1", "app": "primary", "screen": 101,
                                     "pos": [-1.7, 0, -2], "face": [40, 0], "roll": 0}]}]}


class Joins(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.m = fresh(pathlib.Path(self.tmp.name))
        self.patch = mock.patch.object(ft_joins, "L", self.m)   # (ft_joins' ft_layout: this one)
        self.patch.start()

    def tearDown(self):
        self.patch.stop()
        self.tmp.cleanup()

    def saved(self):
        return json.loads(pathlib.Path(self.m.LAYOUT_PATH).read_text())

    def test_parse(self):
        self.assertEqual(ft_joins.parse(["2", "1", "right", "top", "3", "none"]), [(2, (1, "right", "top")), (3, None)])
        self.assertEqual(ft_joins.parse(["101", "2", "below", "left"]), [(101, (2, "below", "left"))])
        for bad in ([], ["2"], ["2", "1", "right"], ["2", "1", "right", "left"], ["2", "1", "above", "top"],
                    ["2", "2", "right", "top"], ["x", "none"], ["2", "1", "beside", "top"]):
            with self.assertRaises(RuntimeError, msg=bad):
                ft_joins.parse(bad)

    def test_ft_screens_join_is_kept_in_the_file(self):
        self.m.save_layout(layout_with_remote())
        ft_joins.command(["2", "1", "right", "top", "3", "1", "above", "left", "101", "1", "left", "centre"])
        saved = self.saved()
        self.assertEqual(saved["screens"][1]["join"], {"to": 1, "rel": "right", "point": "top"})
        self.assertEqual(saved["screens"][2]["join"], {"to": 1, "rel": "above", "point": "left"})
        self.assertEqual(saved["hosts"][0]["displays"][0]["join"], {"to": 1, "rel": "left", "point": "centre"})
        # one joined to the remote display: by its id
        ft_joins.command(["1", "101", "right", "bottom"])
        self.assertEqual(self.saved()["screens"][0]["join"], {"to": "desk-oled", "rel": "right", "point": "bottom"})
        ft_joins.command(["2", "none"])
        self.assertNotIn("join", self.saved()["screens"][1])
        with self.assertRaises(RuntimeError):
            ft_joins.command(["7", "1", "right", "top"])   # no such panel

    def test_a_profile_opens_with_its_joins_and_snap_points(self):
        lay = layout_with_remote()
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "top"}
        lay["screens"][2]["join"] = {"to": 1, "rel": "above", "point": "left"}
        lay["hosts"][0]["displays"][0]["join"] = {"to": 1, "rel": "left", "point": "bottom"}
        self.m.save_layout(lay)
        layout = self.m.load_layout()
        self.m.save_named(layout, "Work")
        self.m.save_layout(layout)
        # moved and let go elsewhere since: the joins changed
        ft_joins.command(["2", "none", "3", "2", "above", "centre", "101", "none"])
        self.assertNotIn("join", self.saved()["screens"][1])
        layout = self.m.load_layout()
        self.m.use_named(layout, "Work")
        self.m.save_layout(layout)
        saved = self.saved()
        self.assertEqual(saved["screens"][1]["join"], {"to": 1, "rel": "right", "point": "top"})
        self.assertEqual(saved["screens"][2]["join"], {"to": 1, "rel": "above", "point": "left"})
        self.assertEqual(saved["hosts"][0]["displays"][0]["join"], {"to": 1, "rel": "left", "point": "bottom"})
        # ...and ft-screens is given them as the profile's panels are placed
        screens = FakeScreens(3)
        self.m.screens_socket = lambda: screens
        self.m.start_remotes = lambda *a, **k: None
        self.m.place_remote = lambda *a, **k: None
        self.m.apply_screens()
        joins = [a for a in screens.asked if a.startswith("join ")]
        self.assertEqual(joins, ["join 1 none", "join 2 1 right top", "join 3 1 above left", "join 101 1 left bottom"])

    def test_a_profile_from_before_joins_has_none(self):
        lay = layout_with_remote()
        lay["layouts"] = {"Old": [{k: v for k, v in s.items()} for s in lay["screens"]]}
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "top"}
        self.m.save_layout(lay)
        layout = self.m.load_layout()
        self.m.use_named(layout, "Old")
        self.assertNotIn("join", layout["screens"][1])

    def test_a_preset_joins_none(self):
        lay = layout_with_remote()
        lay["mode"] = "preset"
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "top"}
        self.m.save_layout(lay)
        screens = FakeScreens(3)
        self.m.screens_socket = lambda: screens
        self.m.start_remotes = lambda *a, **k: None
        self.m.place_remotes = lambda *a, **k: 0
        self.m.apply_screens()
        self.assertEqual([a for a in screens.asked if a.startswith("join ")], ["join 1 none", "join 2 none", "join 3 none"])

    def test_a_join_to_a_panel_there_is_none_of_is_not_given(self):
        lay = layout_with_remote()
        lay["screens"][1]["join"] = {"to": "gone-display", "rel": "right", "point": "top"}
        self.assertEqual(ft_joins.told(lay, 2, lay["screens"][1], 3), "join 2 none")
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "left"}   # not a side snap point
        self.assertEqual(ft_joins.told(lay, 2, lay["screens"][1], 3), "join 2 none")

    def test_capture_takes_ft_screens_joins(self):
        lay = layout_with_remote()
        lay["screens"][0]["join"] = {"to": 2, "rel": "left", "point": "top"}   # stale
        ft_joins.capture(FakeScreens(3, "2:1:right:bottom 101:3:below:right"), lay, 3)
        self.assertNotIn("join", lay["screens"][0])
        self.assertEqual(lay["screens"][1]["join"], {"to": 1, "rel": "right", "point": "bottom"})
        self.assertEqual(lay["hosts"][0]["displays"][0]["join"], {"to": 3, "rel": "below", "point": "right"})
        before = json.loads(json.dumps(lay))

        class Old(FakeScreens):
            def ask(self, text, timeout=10.0):
                if text == "joins":
                    raise RuntimeError("error unknown command")
                return super().ask(text, timeout)
        ft_joins.capture(Old(3), lay, 3)   # an ft-screens from before joins: left as they are
        self.assertEqual(lay, before)

    def test_a_swap_re_points_the_joins_in_one_run(self):
        """Screen 2 dropped on the remote display's middle (#21, screens/panelswap.h): each takes the
        other's joins, and ft-screens tells ft-layout once, every changed panel in one `join` run."""
        lay = layout_with_remote()
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "top"}
        lay["screens"][2]["join"] = {"to": 2, "rel": "above", "point": "left"}
        lay["hosts"][0]["displays"][0]["join"] = {"to": 1, "rel": "left", "point": "centre"}
        self.m.save_layout(lay)
        ft_joins.command(["2", "1", "left", "centre", "3", "101", "above", "left", "101", "1", "right", "top"])
        saved = self.saved()
        self.assertEqual(saved["screens"][1]["join"], {"to": 1, "rel": "left", "point": "centre"})
        self.assertEqual(saved["screens"][2]["join"], {"to": "desk-oled", "rel": "above", "point": "left"})
        self.assertEqual(saved["hosts"][0]["displays"][0]["join"], {"to": 1, "rel": "right", "point": "top"})
        # a profile saved after it opens with the swapped joins, and the Frame's KDE layout gets the
        # desktop screens' (screen 3's is to the PC's display now: not the Frame's)
        layout = self.m.load_layout()
        self.assertEqual(ft_joins.told(layout, 3, layout["screens"][2], 3), "join 3 101 above left")
        self.assertEqual(ft_joins.kde_joins(layout, None, 3), {1: (0, "left", "centre")})
        # one that lost its join in the swap (its partner had none): `N none` in the same run
        ft_joins.command(["2", "none", "101", "1", "left", "centre"])
        self.assertNotIn("join", self.saved()["screens"][1])
        self.assertEqual(self.saved()["hosts"][0]["displays"][0]["join"], {"to": 1, "rel": "left", "point": "centre"})

    def test_a_resize_breaks_the_joins_that_no_longer_hold_in_one_run(self):
        """Screen 2 resized (#22, screens/joinslide.h): the row above it had no room to ride along, so
        screen 3's join to it broke; ft-screens tells ft-layout once (`join 3 none`), the joins that slid
        and still hold are left as they are, and the Frame's KDE layout follows the ones left."""
        lay = layout_with_remote()
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "centre"}
        lay["screens"][2]["join"] = {"to": 2, "rel": "above", "point": "left"}
        self.m.save_layout(lay)
        ft_joins.command(["3", "none"])
        saved = self.saved()
        self.assertNotIn("join", saved["screens"][2])
        self.assertEqual(saved["screens"][1]["join"], {"to": 1, "rel": "right", "point": "centre"})
        self.assertEqual(ft_joins.kde_joins(self.m.load_layout(), None, 3), {1: (0, "right", "centre")})

    def test_a_resize_and_the_join_it_breaks_keep_both_in_either_order(self):
        """Astra F6: one resize that breaks a join starts two ft-layout runs, screen-size and join, each
        saving the screens' list whole. Each holds the panels' lock from its load to its save, so whichever
        loads first, neither puts the other's change back."""
        import threading
        import time
        import ft_screensize
        self.m.LOCK_PATH = str(pathlib.Path(self.tmp.name) / "lock")
        real_load = self.m.load_layout
        for first in ("join", "size"):
            lay = layout_with_remote()
            lay["screens"][2]["join"] = {"to": 2, "rel": "above", "point": "left"}
            self.m.save_layout(lay)
            loads, loaded = {}, threading.Event()

            def load():
                me = threading.current_thread().name
                loads[me] = loads.get(me, 0) + 1
                layout = real_load()
                # (each one's load for its edit: join's first, screen-size's second, after its count)
                if me == first and loads[me] == (1 if me == "join" else 2):
                    loaded.set()
                    time.sleep(0.3)   # the other one's whole run fits in here, were it not held off
                return layout
            runs = {"join": threading.Thread(target=ft_joins.command, args=(["3", "none"],), name="join"),
                    "size": threading.Thread(target=ft_screensize.command, args=(["2", "2560x1440", "2.0"], FakeScreens(3)),
                                             name="size")}
            with mock.patch.object(self.m, "load_layout", load), mock.patch.object(ft_screensize, "L", self.m):
                runs[first].start()
                self.assertTrue(loaded.wait(5))
                second = runs["size" if first == "join" else "join"]
                second.start()
                for t in runs.values():
                    t.join(10)
            saved = self.saved()
            self.assertEqual(saved["screens"][1]["size"], [2560, 1440], f"{first} first: the resize kept")
            self.assertNotIn("join", saved["screens"][2], f"{first} first: the broken join kept broken")

    def test_live_reads_the_joins_not_the_glow(self):
        got = ft_joins.live(FakeScreens(3, "2:1:right:top 3:1:above:centre"))
        self.assertEqual(got, {2: (1, "right", "top"), 3: (1, "above", "centre")})
        self.assertEqual(ft_joins.live(FakeScreens(3, "")), {})

    def test_kde_joins_between_desktop_screens(self):
        lay = layout_with_remote()
        lay["screens"][1]["join"] = {"to": 1, "rel": "right", "point": "top"}
        lay["screens"][2]["join"] = {"to": "desk-oled", "rel": "above", "point": "left"}   # (a PC's: not the Frame's)
        self.assertEqual(ft_joins.kde_joins(lay, None, 3), {1: (0, "right", "top")})
        self.assertEqual(ft_joins.kde_joins(lay, {3: (1, "above", "right"), 2: (101, "left", "top")}, 3), {2: (0, "above", "right")})


def panel(across, height, w, h, d=2.0, hand="none"):
    """ft-screens' "get" for a flat panel facing an eye at (0, 1.2, 0), `across` degrees right."""
    import math
    a = math.radians(across)
    return {"center": (d * math.sin(a), 1.2 + height, -d * math.cos(a)), "x": (math.cos(a), 0.0, math.sin(a)),
            "y": (0.0, 1.0, 0.0), "z": (-math.sin(a), 0.0, math.cos(a)), "metres": w, "height": h, "curve": 0.0, "hand": hand}


class PanelsScreens:
    """ft-screens with made-up panels: "head", "get N", "joins"; what else it's told is recorded."""

    def __init__(self, panels, joins=""):
        self.panels, self.joins, self.told = panels, joins, []

    def ask(self, text, timeout=10.0):
        if text == "head":
            return "ok 0.0 1.2 0.0 0.0"
        if text == "joins":
            return f"ok {self.joins} glow - kde -"
        if text.startswith("get "):
            p = self.panels[int(text.split()[1]) - 1]
            nums = [*p["center"], *p["x"], *p["y"], *p["z"], p["metres"], p["height"], p["curve"]]
            return "ok " + " ".join(f"{v:.6f}" for v in nums) + f" {p['hand']}"
        self.told.append(text)
        return "ok"


def pose_of(p):
    """A get's pose as the 12 numbers ft-screens sends (a 3x4's rows)."""
    c, x, y, z = p["center"], p["x"], p["y"], p["z"]
    return [x[0], y[0], z[0], c[0], x[1], y[1], z[1], c[1], x[2], y[2], z[2], c[2]]


class KdeSpot(unittest.TestCase):
    """The edge snap's glow on the screen under a dragged one: the whole KDE layout rule, run with the
    dragged screen where it would drop (#20: a row of two over one screen snaps as one)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.m = fresh(pathlib.Path(self.tmp.name))
        self.patch = mock.patch.object(ft_joins, "L", self.m)
        self.patch.start()
        self.layout = {"screens": [{"size": [1920, 1080]}, {"size": [960, 540]}, {"size": [960, 540]}]}

    def tearDown(self):
        self.patch.stop()
        self.tmp.cleanup()

    def spot(self, panels, n, at, join=None, joins="", broken=(), gen=None):
        screens = PanelsScreens(panels, joins)
        word = ft_joins.kde_spot(screens, self.layout, n, pose_of(at), join, len(panels), broken, gen)
        self.assertEqual(screens.told, [word])
        return word

    def test_a_row_of_two_over_one_screen(self):
        a, b, c = panel(0.0, 0.0, 1.6, 0.9), panel(2.0, 0.7, 0.8, 0.45), panel(-21.0, 0.7, 0.8, 0.45)
        # Screen 2 dragged to b: alone it would go at Screen 1's centre; beside Screen 3, the row's right
        self.assertEqual(self.spot([a, b, c], 2, b), "kdespot 2 1 above right")
        self.assertEqual(self.spot([a, b, c], 3, c), "kdespot 3 1 above right")
        far = panel(-21.0, 0.7, 0.8, 0.45, hand="left")   # (Screen 3 on a wrist: Screen 2 alone)
        self.assertEqual(self.spot([a, b, far], 2, b), "kdespot 2 1 above centre")

    def test_where_it_would_drop_not_where_it_is(self):
        a, c = panel(0.0, 0.0, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9)
        b_now = panel(-45.0, 0.0, 0.8, 0.45)   # (in the centre row now)
        self.assertEqual(self.spot([a, b_now, c], 2, panel(-10.0, -0.7, 0.8, 0.45)), "kdespot 2 1 below left")
        self.assertEqual(self.spot([a, b_now, c], 2, b_now), "kdespot 2 none")

    def test_its_edge_snap_is_the_spot(self):
        a, b, c = panel(0.0, 0.0, 1.6, 0.9), panel(2.0, 0.7, 0.8, 0.45), panel(90.0, 0.0, 0.8, 0.45, hand="left")
        self.assertEqual(self.spot([a, b, c], 2, b, join=(1, "above", "left")), "kdespot 2 1 above left")

    def test_joins_to_it_that_wont_hold_there_are_broken(self):
        """(#20) Screen 1 joined above Screen 2 at its left; Screen 2 dragged right under
        Screen 1, out of snap range. ft-screens says Screen 1's join won't hold there (broken 1), so the
        preview is what KDE does after the drop, which breaks it: below, centre, not left."""
        a, c = panel(0.0, 0.0, 1.6, 0.9), panel(60.0, 0.0, 0.8, 0.45, hand="left")
        b_now, b_at = panel(-40.0, 0.0, 0.8, 0.45), panel(0.0, -0.75, 0.8, 0.45)
        self.assertEqual(self.spot([a, b_now, c], 2, b_at, joins="1:2:above:left", broken=[1]), "kdespot 2 1 below centre")
        # (kept, the join would have given its point: what the preview said before)
        self.assertEqual(self.spot([a, b_now, c], 2, b_at, joins="1:2:above:left"), "kdespot 2 1 below left")
        # only joins to the dragged screen are dropped
        self.assertEqual(self.spot([a, b_now, c], 2, b_at, joins="1:2:above:left", broken=[3]), "kdespot 2 1 below left")

    def test_the_answer_names_its_question(self):
        a, b, c = panel(0.0, 0.0, 1.6, 0.9), panel(2.0, 0.7, 0.8, 0.45), panel(90.0, 0.0, 0.8, 0.45, hand="left")
        self.assertEqual(self.spot([a, b, c], 2, b, gen=7), "kdespot 2 1 above centre gen 7")

    def test_judged_with_the_curve_it_drops_with(self):
        """(#20) ft-screens sends the radius FitCurve will give the dragged screen where it
        drops (`curve R`): the rule places it by its corners at that radius, not the one it has now."""
        a, b, c = panel(0.0, 0.0, 1.6, 0.9), panel(2.0, 0.7, 0.8, 0.45), panel(90.0, 0.0, 0.8, 0.45, hand="left")
        screens = PanelsScreens([a, b, c])
        seen = []
        real = self.m.kde_arranged
        self.m.kde_arranged = lambda sizes, layout, moved, sock: seen.append(moved[1]["curve"]) or real(sizes, layout, moved, sock)
        ft_joins.kde_spot(screens, self.layout, 2, pose_of(b), None, 3, curve=2.25)
        ft_joins.kde_spot(screens, self.layout, 2, pose_of(b), None, 3)
        self.assertEqual(seen, [2.25, 0.0])   # (none sent: the one it has)

    def test_parse(self):
        self.assertEqual(ft_joins.parse_spot(["2"] + ["0"] * 12), (2, [0.0] * 12, None, [], None, None))
        self.assertEqual(ft_joins.parse_spot(["2"] + ["0"] * 12 + ["broken", "1", "curve", "2.5", "gen", "4"])[3:], ([1], 4, 2.5))
        self.assertEqual(ft_joins.parse_spot(["2"] + ["1"] * 12 + ["1", "above", "left"])[2], (1, "above", "left"))
        self.assertEqual(ft_joins.parse_spot(["2"] + ["1"] * 12 + ["1", "above", "left", "broken", "3", "4", "gen", "9"])[2:],
                         ((1, "above", "left"), [3, 4], 9, None))
        self.assertEqual(ft_joins.parse_spot(["2"] + ["1"] * 12 + ["gen", "9", "broken", "1"])[2:], (None, [1], 9, None))
        for bad in (["2"], ["x"] + ["0"] * 12, ["2"] + ["0"] * 11 + ["y"], ["2"] + ["0"] * 12 + ["1", "above", "top"],
                    ["2"] + ["0"] * 12 + ["gen"], ["2"] + ["0"] * 12 + ["gen", "x"], ["2"] + ["0"] * 12 + ["broken", "x"], ["2"] + ["0"] * 12 + ["curve", "wide"], ["2"] + ["0"] * 12 + ["curve", "-1"],
                    ["2"] + ["0"] * 12 + ["what"]):
            with self.assertRaises(RuntimeError, msg=bad):
                ft_joins.parse_spot(bad)


if __name__ == "__main__":
    unittest.main()
