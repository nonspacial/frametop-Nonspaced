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


if __name__ == "__main__":
    unittest.main()
