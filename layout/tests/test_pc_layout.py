"""A KDE PC's layout following VR (ft_pclayout, ft-layout's senders; #19): what Frametop sends a
PC on POST /api/frametop/layout for the user's setup, and when it sends it. The PC (its answers
to GET /api/frametop/monitors) and ft-screens are stand-ins; no headset, no PC.

  python3 layout/tests/test_pc_layout.py
"""
import importlib.util
import math
import pathlib
import sys
import tempfile
import unittest

LAYOUT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(LAYOUT.parent / "conf"))
sys.path.insert(0, str(LAYOUT))
import ft_hostapi  # noqa: E402
import ft_hostmonitors as hm  # noqa: E402
import ft_pclayout  # noqa: E402

EYE = (0.0, 1.2, 0.0)
UHD = {"width": 3840, "height": 2160, "refresh_mhz": 60000}
FHD = {"width": 1920, "height": 1080, "refresh_mhz": 60000}

# The user's panels (issue #15): the Samsung (DP-2) left, the S90D (HDMI-A-1, the primary) ahead,
# one virtual monitor right and one above the S90D. (degrees right, metres up, metres wide)
PLACES = {"pc-dp2": (-37.5, 0.0, 0.96), "pc-s90d": (0.0, 0.0, 1.536), "pc-v1": (36.0, 0.0, 1.13), "pc-v2": (0.0, 0.95, 1.13)}


def pc(monitors=True):
    return {"name": "PC", "address": "192.0.2.7", "monitors": monitors, "displays": [
        {"id": "pc-dp2", "client": "frametop-pc-1", "app": "display:DP-2", "size": [1920, 1080], "screen": 101},
        {"id": "pc-s90d", "client": "frametop-pc-2", "app": "display:HDMI-A-1", "size": [3840, 2160], "screen": 102},
        {"id": "pc-v1", "client": "frametop-pc-3", "app": "monitor", "size": [3840, 2160], "screen": 103},
        {"id": "pc-v2", "client": "frametop-pc-4", "app": "monitor", "size": [3840, 2160], "screen": 104}]}


def answer():
    """The PC's GET /api/frametop/monitors (KDE): DP-2 1920x1080 at 1, HDMI-A-1 3840x2160 at 1.25
    (3072x1728 logical, the primary), where its desk layout has them; Frametop's two virtual
    monitors at 1.7 (2259x1271 logical)."""
    return {"backend": "kscreen", "others_off": True, "monitors": [
                {"id": "DP-2", "on": True, "primary": False, "mode": FHD, "modes": [FHD], "scale": 1.0,
                 "position": {"x": 0, "y": 226}},
                {"id": "HDMI-A-1", "on": True, "primary": True, "mode": UHD, "modes": [UHD], "scale": 1.25,
                 "position": {"x": 1920, "y": 0}}],
            "virtual_outputs": [{"id": "Virtual-1", "on": True, "scale": 1.7}, {"id": "Virtual-2", "on": True, "scale": 1.7}],
            "frametop_clients": {"scale_percent": 0, "clients": {
                "frametop-pc-3": {"output": "Virtual-1", "retained_scale": 1.7},
                "frametop-pc-4": {"output": "Virtual-2", "retained_scale": 1.7}}}}


def get_reply(display_id):
    """ft-screens' "get" of a panel at PLACES[display_id], 2 m from EYE, facing it."""
    across, up, metres = PLACES[display_id]
    size = next(d["size"] for d in pc()["displays"] if d["id"] == display_id)
    a = math.radians(across)
    c = (EYE[0] + 2 * math.sin(a), EYE[1] + up, EYE[2] - 2 * math.cos(a))
    nums = [*c, math.cos(a), 0, math.sin(a), 0, 1, 0, -math.sin(a), 0, math.cos(a), metres, metres * size[1] / size[0], 0]
    return "ok " + " ".join(f"{v:.6f}" for v in nums) + " none"


class Screens:
    """ft-screens: the head at EYE facing ahead, and each remote panel where PLACES has it."""
    def __init__(self, events, gets=True):
        self.events, self.gets = events, gets

    def ask(self, text, timeout=10.0):
        words = text.split()
        if text == "head":
            return f"ok {EYE[0]} {EYE[1]} {EYE[2]} 0"
        if text == "remotes":
            return "ok 0"
        if words[0] == "get":
            ids = {d["screen"]: d["id"] for d in pc()["displays"]}
            if not self.gets or int(words[1]) not in ids:
                raise RuntimeError("error no such screen")
            return get_reply(ids[int(words[1])])
        if words[0] == "remote" and words[2] == "start":
            self.events.append(f"start {words[1]}")
        return "ok"


class FakePC:
    """ft_hostapi.request for the PC: GET answers `answer`, POSTs are kept in order with the rest."""
    def __init__(self, events, reply=None):
        self.events, self.reply, self.posted = events, reply or answer(), []

    def __call__(self, address, method, path, body=None, timeout=2.0, port=0, **kw):
        if method == "GET":
            return 200, self.reply
        self.posted.append((path, body))
        self.events.append("layout" if path == ft_pclayout.PATH else f"POST {path}")
        return 200, {"status": True}


def panels_for(host):
    """The host's panels in the head frame, as ft_layout gives them from ft-screens."""
    out = {}
    for d in host["displays"]:
        f = get_reply(d["id"]).split()[1:]
        g = {"center": tuple(map(float, f[0:3])), "x": tuple(map(float, f[3:6])), "y": tuple(map(float, f[6:9])),
             "z": tuple(map(float, f[9:12])), "metres": float(f[12]), "height": float(f[13]), "curve": 0.0, "hand": "none"}
        out[d["id"]] = ft_pclayout.head_panel(g, (EYE, 0.0))
    return out


# The user's setup as KDE shows it with the switch on: the row centred on each other, the virtual
# monitor above centred on the S90D (as kde_layout's own test of this setup has it).
USERS = {"monitors": {"DP-2": {"x": 0, "y": 1595}, "HDMI-A-1": {"x": 1920, "y": 1271}},
         "virtual": {"frametop-pc-3": {"x": 4992, "y": 1499}, "frametop-pc-4": {"x": 2326, "y": 0}},
         "off": []}


class WhatIsSent(unittest.TestCase):
    def test_the_users_setup_three_in_a_row_and_one_above(self):
        self.assertEqual(ft_pclayout.body_for(pc(), answer(), panels_for(pc())), USERS)

    def test_no_gaps_in_kdes_logical_units(self):
        """The S90D's 3840 at 1.25 takes 3072 and a virtual 3840 at 1.7 takes 2259: each starts
        where the one before ends."""
        b = ft_pclayout.body_for(pc(), answer(), panels_for(pc()))
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"], b["monitors"]["DP-2"]["x"] + 1920)
        self.assertEqual(b["virtual"]["frametop-pc-3"]["x"], b["monitors"]["HDMI-A-1"]["x"] + 3072)
        self.assertEqual(b["virtual"]["frametop-pc-4"]["y"] + 1271, b["monitors"]["HDMI-A-1"]["y"], "standing on it")

    def test_with_the_switch_off_only_the_virtual_monitors(self):
        """The PC keeps its real monitors where its desk layout has them: the virtual ones keep
        their place from the S90D's, put on its desk place (1920,0)."""
        host = pc(monitors=False)
        b = ft_pclayout.body_for(host, answer(), panels_for(host))
        self.assertEqual(b, {"virtual": {"frametop-pc-3": {"x": 4992, "y": 1499 - 1271},
                                         "frametop-pc-4": {"x": 2326, "y": 0 - 1271}}})

    def test_a_monitor_without_a_shown_panel_is_off(self):
        host = pc()
        host["displays"][0]["off"] = True   # the Samsung's panel disconnected
        b = ft_pclayout.body_for(host, answer(), panels_for(host))
        self.assertEqual(b["off"], ["DP-2"])
        self.assertNotIn("DP-2", b["monitors"])
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"], 0, "the row closes up")
        host = pc()
        host["displays"][0]["hidden"] = True   # hidden: off too
        self.assertEqual(ft_pclayout.body_for(host, answer(), panels_for(host))["off"], ["DP-2"])

    def test_a_monitor_with_no_panel_at_all_is_off(self):
        host = pc()
        del host["displays"][0]
        b = ft_pclayout.body_for(host, answer(), panels_for(host))
        self.assertEqual(b["off"], ["DP-2"])

    def test_a_virtual_monitors_scale_as_the_pc_gives_it(self):
        a = answer()
        self.assertEqual(ft_pclayout.virtual_scale(a, "frametop-pc-3", 3840, 2160), 1.7, "its output's, while on")
        a["virtual_outputs"] = []
        self.assertEqual(ft_pclayout.virtual_scale(a, "frametop-pc-3", 3840, 2160), 1.7, "gone: the one it had last")
        a["frametop_clients"]["scale_percent"] = 150
        self.assertEqual(ft_pclayout.virtual_scale(a, "frametop-pc-3", 3840, 2160), 1.5, "the setting's")
        a["frametop_clients"]["scale_percent"] = -1
        self.assertEqual(ft_pclayout.virtual_scale(a, "frametop-pc-3", 3840, 2160), 2.5, "automatic: 864 on the short edge")
        self.assertEqual(ft_pclayout.virtual_scale({}, "x", 1920, 1080), 1.0)

    def test_from_where_the_layout_file_keeps_the_panels(self):
        """ft-screens without them (streams not started yet): their saved places give the same."""
        host = pc()
        for d in host["displays"]:
            across, up, metres = PLACES[d["id"]]
            a = math.radians(across)
            d.update(pos=[2 * math.sin(a), up, -2 * math.cos(a)], face=[-across, 0.0], roll=0.0, metres=metres)
        saved = {d["id"]: ft_pclayout.saved_panel(d, (d["metres"], d["metres"] * d["size"][1] / d["size"][0]))
                 for d in host["displays"]}
        self.assertEqual(ft_pclayout.body_for(host, answer(), saved), USERS)

    def test_only_to_a_kde_pc(self):
        events = []
        reply = dict(answer(), backend="hyprland")
        request = FakePC(events, reply)
        ft_pclayout.send(pc(), lambda h: panels_for(h), [].append, request)
        self.assertEqual(request.posted, [])

    def test_the_glow_takes_the_pcs_own_layout(self):
        """A streamed PC panel dragged above the S90D: the PC's layout puts it at the S90D's
        centre, so the glow shows that snap point there (#20's data, on remote panels)."""
        host = pc()
        spot = ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2")
        self.assertEqual(spot, ("above", "pc-s90d", "centre"))
        self.assertIsNone(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-dp2"), "in the centre row")

    def test_a_join_in_vr_is_the_snap_point_in_kde(self):
        """The virtual monitor above, snapped in VR at the S90D's left edge (edge snapping, #20):
        KDE puts it there too, and the glow says so; a proposed snap elsewhere moves the glow."""
        host = pc()
        host["displays"][3]["join"] = {"to": "pc-s90d", "rel": "above", "point": "left"}
        b = ft_pclayout.body_for(host, answer(), panels_for(host))
        self.assertEqual(b["virtual"]["frametop-pc-4"]["x"], b["monitors"]["HDMI-A-1"]["x"], "flush with its left edge")
        # dragged: the snap the hand has now, not the one it was kept with (#20's kde-spot)
        self.assertEqual(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2", ("pc-s90d", "above", "right")),
                         ("above", "pc-s90d", "right"))
        self.assertEqual(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2"), ("above", "pc-s90d", "centre"),
                         "snapped to nothing: the nearest")


class WhenItIsSent(unittest.TestCase):
    """ft-layout's senders, with ft-screens and the PC as stand-ins."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        spec = importlib.util.spec_from_file_location("pc_layout_layout", LAYOUT / "ft_layout.py")
        self.m = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = self.m   # (remote away hands itself to ft_remoteaway by its name)
        self.addCleanup(sys.modules.pop, spec.name, None)
        spec.loader.exec_module(self.m)
        self.m.CONF_PATH = str(pathlib.Path(self.tmp.name) / "frametop.conf")
        self.m.LAYOUT_PATH = str(pathlib.Path(self.tmp.name) / "layout.json")
        self.m.save_layout({"hosts": [pc()]})
        self.events, self.said = [], []
        self.m.log = lambda *a: self.said.append(" ".join(str(x) for x in a))
        self.pc = FakePC(self.events)
        self.addCleanup(setattr, ft_hostapi, "request", ft_hostapi.request)
        ft_hostapi.request = self.pc
        self.addCleanup(setattr, hm, "sync_all", hm.sync_all)
        hm.sync_all = lambda hosts, log, request=None: self.events.append("plans") or set()
        self.screens = Screens(self.events)
        self.m.screens_socket = lambda: self.screens
        self.m.place_remotes = lambda *a, **kw: None

    def sent(self):
        return [body for path, body in self.pc.posted if path == ft_pclayout.PATH]

    def test_a_remote_panels_drop(self):
        """ft-screens runs `ft-layout remote pc-layout` once a PC panel's move has settled."""
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.sent(), [USERS])
        self.assertEqual(self.events, ["layout"], "the layout alone: no plan, no stream")

    def test_the_headset_back_on_sends_it_before_the_streams_start(self):
        ra = sys.modules.get("ft_remoteaway") or importlib.import_module("ft_remoteaway")
        self.addCleanup(setattr, ra, "LOCK", ra.LOCK)
        ra.LOCK = str(pathlib.Path(self.tmp.name) / "away.lock")
        self.screens.gets = False   # the streams stopped: their places from the layout file
        layout = self.m.load_layout()
        for d in layout["hosts"][0]["displays"]:
            across, up, metres = PLACES[d["id"]]
            a = math.radians(across)
            d.update(pos=[2 * math.sin(a), up, -2 * math.cos(a)], face=[-across, 0.0], roll=0.0, metres=metres)
        self.m.save_layout(layout)
        self.m.remote_command(["away", "off"])
        self.assertEqual(self.events[:2], ["plans", "layout"])
        self.assertEqual(self.events[2:], [f"start {n}" for n in (101, 102, 103, 104)], "then the streams")
        self.assertEqual(self.sent(), [USERS])

    def test_connect_sends_it_after_the_plan_and_before_the_stream(self):
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["off"] = True
        self.m.save_layout(layout)
        self.m.remote_command(["connect", "pc-dp2"])
        self.assertEqual(self.events, ["plans", "layout", "start 101"])
        self.assertEqual(self.sent(), [USERS])

    def test_a_profile_or_desktop_start_sends_it(self):
        self.m.start_remotes(self.screens, self.m.load_layout())
        self.assertEqual(self.events[:2], ["plans", "layout"])
        self.assertEqual(self.events[2:6], [f"start {n}" for n in (101, 102, 103, 104)], self.events)

    def test_the_glow_is_asked_of_the_pc_for_a_dragged_pc_panel(self):
        """ft-screens asks `remote pc-spot` as it asks kde-spot for a desktop screen, and gets the
        answer in kde-spot's words: the S90D (102) under the virtual monitor (104) at its centre."""
        asked = []
        ask = self.screens.ask
        self.screens.ask = lambda text, timeout=10.0: asked.append(text) or ask(text, timeout)
        pose = get_reply("pc-v2").split()[1:13]
        c, x, y, z = pose[0:3], pose[3:6], pose[6:9], pose[9:12]
        rows = [x[0], y[0], z[0], c[0], x[1], y[1], z[1], c[1], x[2], y[2], z[2], c[2]]
        self.m.remote_command(["pc-spot", "104", *rows, "gen", "7"])
        self.assertEqual(asked[-1], "kdespot 104 102 above centre gen 7")
        self.m.remote_command(["pc-spot", "104", *rows, "102", "above", "right", "gen", "8"])
        self.assertEqual(asked[-1], "kdespot 104 102 above right gen 8")

    def test_a_pc_that_doesnt_answer_holds_up_nothing(self):
        ft_hostapi.request = lambda *a, **kw: (0, None)   # no token, or no answer
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.events, [])
        self.assertEqual(self.said, [])


if __name__ == "__main__":
    unittest.main()
