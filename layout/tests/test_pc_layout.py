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
from unittest import mock

LAYOUT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(LAYOUT.parent / "conf"))
sys.path.insert(0, str(LAYOUT))
import ft_hostapi  # noqa: E402
import ft_hostmonitors as hm  # noqa: E402
import ft_pclayout  # noqa: E402

SEQ = 1000
KEY = "PC.36f780fd"   # ft-layout's name for the PC in ft-screens' `centre` (ft_layout.pc_key): "PC" and its hash

EYE = (0.0, 1.2, 0.0)
UHD = {"width": 3840, "height": 2160, "refresh_mhz": 60000}
FHD = {"width": 1920, "height": 1080, "refresh_mhz": 60000}

# The user's panels (issue #15): the Samsung (DP-2) left, the S90D (HDMI-A-1, the primary) ahead,
# one virtual monitor right and one above the S90D. (degrees right, metres up, metres wide)
PLACES = {"pc-dp2": (-37.5, 0.0, 0.96), "pc-s90d": (0.0, 0.0, 1.536), "pc-v1": (36.0, 0.0, 1.13), "pc-v2": (0.0, 0.95, 1.13)}


def pc(monitors=True):
    return {"name": "PC", "address": "192.0.2.7", "monitors": monitors, "backend": "kscreen", "displays": [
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
            "virtual_outputs": [{"id": "Virtual-1", "on": True, "scale": 1.7, "mode": UHD},
                                {"id": "Virtual-2", "on": True, "scale": 1.7, "mode": UHD}],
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
    """ft-screens: the head at EYE facing ahead, and each remote panel where PLACES has it once
    it's placed (`placed`: screen numbers; None, all of them)."""
    def __init__(self, events, gets=True):
        self.events, self.gets, self.placed, self.told, self.words = events, gets, None, [], []
        self.running, self.refuse = [], set()   # (the remote screens ft-screens has; the asks it refuses)

    def ask(self, text, timeout=10.0):
        words = text.split()
        if text == "head":
            return f"ok {EYE[0]} {EYE[1]} {EYE[2]} 0"
        if text == "remotes":
            return f"ok {len(self.running)} " + " ".join(f"{n}:c:live:1x1" for n in self.running)
        if words[0] == "get":
            ids = {d["screen"]: d["id"] for d in pc()["displays"]}
            if not self.gets or int(words[1]) not in ids or (self.placed is not None and int(words[1]) not in self.placed):
                raise RuntimeError("error no such screen")
            return get_reply(ids[int(words[1])])
        if words[0] == "remote" and words[2] == "start":
            self.events.append(f"start {words[1]}")
        if words[0] == "centre":
            self.told.append(text)
        if words[0] in ("conceal", "reveal", "park") or words[:1] == ["remote"] and words[2:3] == ["stop"]:
            self.words.append(text)
            if text in self.refuse:
                raise RuntimeError("error no screen")
        return "ok"


class FakePC:
    """ft_hostapi.request for the PCs: GET answers `answer` (and `asked` keeps each GET's address
    and timeout), POSTs are kept in order with the rest. `during_post` runs inside each POST."""
    def __init__(self, events, reply=None):
        self.events, self.reply, self.posted, self.asked, self.during_post = events, reply or answer(), [], [], None
        self.status = 200   # the GET's (0: the PC didn't answer)
        self.post_timeouts = []   # each layout POST's
        self.busy = 0   # this many layout POSTs answered 503 (busy making a virtual monitor) first

    def __call__(self, address, method, path, body=None, timeout=2.0, port=0, **kw):
        if method == "GET":
            self.asked.append((address, timeout))
            return self.status, self.reply if self.status == 200 else None
        if self.during_post:
            self.during_post()
        if path == ft_pclayout.PATH:
            self.post_timeouts.append(timeout)
            if self.busy > 0:
                self.busy -= 1
                self.events.append("busy")
                return 503, {"status": False, "error": "busy: the desktop's layout is being changed"}
        self.posted.append((path, body, address))
        self.events.append("layout" if path == ft_pclayout.PATH else f"POST {path}")
        return 200, {"status": True}


def panels_for(host, unplaced=()):
    """The host's panels in the head frame, as ft_layout gives them from ft-screens (None: not placed yet)."""
    out = {}
    for d in host["displays"]:
        if d["id"] in unplaced:
            out[d["id"]] = None
            continue
        f = get_reply(d["id"]).split()[1:]
        g = {"center": tuple(map(float, f[0:3])), "x": tuple(map(float, f[3:6])), "y": tuple(map(float, f[6:9])),
             "z": tuple(map(float, f[9:12])), "metres": float(f[12]), "height": float(f[13]), "curve": 0.0, "hand": "none"}
        out[d["id"]] = ft_pclayout.head_panel(g, (EYE, 0.0))
    return out


# The user's setup as KDE shows it with the switch on: the row centred on each other, the virtual
# monitor above centred on the S90D (as kde_layout's own test of this setup has it).
USERS = {"real_monitors": True, "monitors": {"DP-2": {"x": 0, "y": 1595}, "HDMI-A-1": {"x": 1920, "y": 1271}},
         "virtual": {"frametop-pc-3": {"x": 4992, "y": 1499}, "frametop-pc-4": {"x": 2326, "y": 0}},
         "off": [], "seq": SEQ, "anchor": {"id": "HDMI-A-1", "x": 1920, "y": 1271}, "primary": "HDMI-A-1"}
DESK_ANCHOR = {"id": "HDMI-A-1", "x": 1920, "y": 0}   # the switch off: the desk frame, on the S90D


def ft_hostmonitors_id(display_id):
    """The monitor a display panel of pc() streams."""
    return hm.monitor_of(next(d for d in pc()["displays"] if d["id"] == display_id))


def unnumbered(body):
    return {k: v for k, v in body.items() if k not in ("seq", "boot")}


class WhatIsSent(unittest.TestCase):
    def body(self, host, unplaced=(), reply=None):
        return ft_pclayout.body_for(host, reply or answer(), panels_for(host, unplaced), seq=SEQ)

    def test_the_users_setup_three_in_a_row_and_one_above(self):
        self.assertEqual(self.body(pc()), USERS)

    def test_no_gaps_in_kdes_logical_units(self):
        """The S90D's 3840 at 1.25 takes 3072 and a virtual 3840 at 1.7 takes 2259: each starts
        where the one before ends, and nothing is placed left of or above 0,0."""
        b = self.body(pc())
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"], b["monitors"]["DP-2"]["x"] + 1920)
        self.assertEqual(b["virtual"]["frametop-pc-3"]["x"], b["monitors"]["HDMI-A-1"]["x"] + 3072)
        self.assertEqual(b["virtual"]["frametop-pc-4"]["y"] + 1271, b["monitors"]["HDMI-A-1"]["y"], "standing on it")
        corners = list(b["monitors"].values()) + list(b["virtual"].values())
        self.assertEqual((min(c["x"] for c in corners), min(c["y"] for c in corners)), (0, 0))

    def test_a_virtual_monitors_size_rounds_up_as_kde_does(self):
        """At 175%, 3840 x 2160 is 2194.3 x 1234.3 logical: KDE takes 2195 x 1235."""
        reply = answer()
        reply["virtual_outputs"][0]["scale"] = 1.75
        ms, _, _ = ft_pclayout.monitors(pc(), reply, panels_for(pc()))
        self.assertEqual(next(m["size"] for m in ms if m["name"] == "frametop-pc-3"), (2195, 1235))
        reply["virtual_outputs"] = []   # not made yet: the scale the PC will give it
        reply["frametop_clients"]["scale_percent"] = 175
        ms, _, _ = ft_pclayout.monitors(pc(), reply, panels_for(pc()))
        self.assertEqual(next(m["size"] for m in ms if m["name"] == "frametop-pc-3"), (2195, 1235))

    def test_with_the_switch_off_only_the_virtual_monitors_against_the_desk(self):
        """The PC keeps the Samsung at 0,226 and the S90D at 1920,0: the virtual monitors go
        against those, at the snap points they have in VR (right of the S90D at its centre, above
        it at its centre), touching. Above the S90D at y 0 is above 0: the real monitors stay, so
        KDE moves the whole desktop down if it keeps 0,0."""
        b = self.body(pc(monitors=False))
        self.assertEqual(b, {"real_monitors": False, "seq": SEQ, "anchor": DESK_ANCHOR,
                             "virtual": {"frametop-pc-3": {"x": 1920 + 3072, "y": (1728 - 1271) // 2},
                                         "frametop-pc-4": {"x": 1920 + (3072 - 2259) // 2, "y": -1271}}})

    def test_with_the_switch_off_and_the_primarys_panel_gone_still_against_its_place(self):
        """No panel for the S90D: the virtual monitors still go against where the monitors are on
        the PC, never from 0,0."""
        host = pc(monitors=False)
        host["displays"][1]["off"] = True
        b = self.body(host)
        for p in b["virtual"].values():
            self.assertNotEqual((p["x"], p["y"]), (0, 0))
        desk = [(0, 226, 1920, 1080), (1920, 0, 3072, 1728)]
        for n, p in b["virtual"].items():   # in nobody's way, the S90D's included
            r = (p["x"], p["y"], 2259, 1271)
            self.assertFalse(any(ft_pclayout._overlap(r, o) for o in desk), n)
        self.assertEqual(b["virtual"]["frametop-pc-3"]["x"], 1920 + 3072, "past the S90D, touching it")

    def test_a_monitor_without_a_connected_panel_is_off(self):
        host = pc()
        host["displays"][0]["off"] = True   # the Samsung's panel disconnected
        b = self.body(host)
        self.assertEqual(b["off"], ["DP-2"])
        self.assertNotIn("hidden", b, "no panel here isn't a hidden one: the PC keeps a real monitor on (#19)")
        self.assertNotIn("DP-2", b["monitors"])
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"], 0, "the row closes up")
        host = pc()
        del host["displays"][0]
        self.assertEqual(self.body(host)["off"], ["DP-2"], "no panel at all")

    def test_a_panel_not_placed_yet_is_unknown_not_off(self):
        """Connected but not placed yet (its stream just started): its monitor is neither placed
        nor off, so the PC leaves it as it is."""
        b = self.body(pc(), unplaced={"pc-dp2"})
        self.assertEqual(b["off"], [])
        self.assertNotIn("DP-2", b["monitors"])
        self.assertNotIn("frametop-pc-3", self.body(pc(), unplaced={"pc-v1"})["virtual"])

    def test_a_hidden_panels_monitor_goes_off(self):
        """Hiding a panel puts its monitor away (#23): a real one is off in the VR layout and the row
        closes up, a virtual one is left out (its stream stops, so the PC lets it go)."""
        host = pc()
        host["displays"][0]["hidden"] = True   # the Samsung
        host["displays"][3]["hidden"] = True   # the virtual monitor above the S90D
        b = self.body(host)
        self.assertEqual(b["off"], ["DP-2"])
        self.assertEqual(b["hidden"], ["DP-2"], "off for its hidden panel: a virtual monitor may keep the PC's desktop on")
        self.assertEqual(set(b["monitors"]), {"HDMI-A-1"})
        self.assertEqual(set(b["virtual"]), {"frametop-pc-3"})
        self.assertEqual((b["monitors"]["HDMI-A-1"]["x"], b["virtual"]["frametop-pc-3"]["x"]), (0, 3072), "the row closes up")
        self.assertEqual(b["virtual_off"], ["frametop-pc-4"], "named, so the PC turns off an output it still has")
        host["displays"][0]["hidden"] = host["displays"][3]["hidden"] = False
        self.assertEqual(self.body(host), USERS, "shown again: back as it was")

    def test_a_virtual_monitor_hidden_in_a_row_of_two_is_put_away(self):
        """The row HDMI-A-1 | Virtual-1 | Virtual-2 (Astra F1, Opus B1): Virtual-1's panel hidden. The row
        closes up, Virtual-2 taking Virtual-1's place, and Virtual-1 is named put away, so the PC turns it
        off rather than keep it on under Virtual-2; the switch off the same. Shown again, it's placed again."""
        for switch in (True, False):
            host = pc(monitors=switch)
            host["displays"] = host["displays"][1:3] + [dict(host["displays"][3])]
            host["displays"][2]["join"] = {"to": "pc-v1", "rel": "right", "point": "centre"}
            host["displays"][1]["join"] = {"to": "pc-s90d", "rel": "right", "point": "centre"}
            panels = panels_for(pc())
            v2 = dict(panels["pc-v1"])   # Virtual-2's panel right of Virtual-1's
            v2["center"] = (v2["center"][0] + 1.2, v2["center"][1], v2["center"][2])
            panels["pc-v2"] = v2
            shown = ft_pclayout.body_for(host, answer(), panels, seq=SEQ)
            self.assertNotIn("virtual_off", shown)
            host["displays"][1]["hidden"] = True
            hidden = ft_pclayout.body_for(host, answer(), panels, seq=SEQ)
            self.assertEqual(hidden["virtual_off"], ["frametop-pc-3"], f"switch {switch}")
            self.assertNotIn("frametop-pc-3", hidden["virtual"])
            self.assertEqual(hidden["virtual"]["frametop-pc-4"], shown["virtual"]["frametop-pc-3"],
                             "Virtual-2 closed up into Virtual-1's place")
            host["displays"][1]["hidden"] = False
            self.assertEqual(ft_pclayout.body_for(host, answer(), panels, seq=SEQ), shown, "shown again: as it was")

    def test_the_primary_is_named_and_handed_on_while_its_panel_is_hidden(self):
        """The layout names the PC's primary (#23): the centre panel's monitor, or while it's
        hidden, the monitor of the joined panel standing in for it, until it's shown again."""
        host = pc()
        host["displays"][1]["hidden"] = True   # the S90D, the primary
        host["displays"][0]["join"] = {"to": "pc-s90d", "rel": "left", "point": "centre"}
        self.assertEqual(self.body(host)["primary"], "DP-2")
        host["displays"][1]["hidden"] = False
        self.assertEqual(self.body(host)["primary"], "HDMI-A-1")
        v = pc()
        v["displays"][1]["hidden"] = True
        v["displays"][2]["join"] = {"to": "pc-s90d", "rel": "right", "point": "centre"}
        self.assertEqual(self.body(v)["primary"], "frametop-pc-3", "a virtual monitor's, by its client")
        self.assertNotIn("primary", self.body(pc(monitors=False)), "the switch off: the PC's own")

    def test_the_layouts_centre_is_the_desks_primary(self):
        """The PC's own primary moved on while its monitor's off (#23): the layout still goes by
        the desk layout's primary, the one centre_panel names, and stands a joined panel in for it."""
        host = pc()
        host["displays"][1]["hidden"] = True
        reply = answer()
        reply["desk"] = [dict(m) for m in reply["monitors"]]
        reply["monitors"][1].update(on=False, primary=False)
        reply["monitors"][0]["primary"] = True
        _, centre, _ = ft_pclayout.monitors(host, reply, panels_for(host))
        self.assertEqual(centre, "HDMI-A-1")
        self.assertEqual(centre, ft_hostmonitors_id(ft_pclayout.centre_panel(host, reply)[0]))

    def test_with_the_switch_off_a_hidden_real_monitor_stays(self):
        """The switch off, the real monitors are the PC's own: a hidden one's panel stays laid out as
        if shown (its stream goes on, slowly); a virtual monitor is still Frametop's, put away. Nor
        does desktopless mode's hiding put any away: the PC's windows float from those monitors."""
        host = pc(monitors=False)
        host["displays"][1]["hidden"] = True
        self.assertEqual(self.body(host), self.body(pc(monitors=False)))
        host["displays"][3]["hidden"] = True
        self.assertEqual(set(self.body(host)["virtual"]), {"frametop-pc-3"})
        mode = pc()
        for d in mode["displays"]:
            d["hidden"] = "desktopless"
        self.assertEqual(self.body(mode), USERS)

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
        self.assertEqual(ft_pclayout.body_for(host, answer(), saved, seq=SEQ), USERS)

    def test_only_to_a_kde_pc(self):
        events = []
        request = FakePC(events, dict(answer(), backend="hyprland"))
        ft_pclayout.send(pc(), lambda h: panels_for(h), [].append, request)
        self.assertEqual(request.posted, [])

    def test_the_glow_takes_the_pcs_own_layout(self):
        """A streamed PC panel dragged above the S90D: the PC's layout puts it at the S90D's
        centre, so the glow shows that snap point there (#20's data, on remote panels)."""
        host = pc()
        spot = ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2")
        self.assertEqual(spot, ("above", "pc-s90d", "centre"))
        self.assertIsNone(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-dp2"), "in the centre row")

    def test_with_the_switch_off_a_real_monitors_panel_shows_no_kde_snap(self):
        host = pc(monitors=False)
        host["displays"][0].update(app="display:DP-2")
        PLACE = dict(PLACES)
        with mock.patch.dict(PLACES, {"pc-dp2": (0.0, 1.0, 0.96)}):   # the Samsung's panel dragged above the S90D
            self.assertIsNone(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-dp2"), "it won't move in KDE")
            self.assertEqual(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2")[0], "above")
        self.assertEqual(PLACES, PLACE)

    def test_a_join_in_vr_is_the_snap_point_in_kde(self):
        """The virtual monitor above, snapped in VR at the S90D's left edge (edge snapping, #20):
        KDE puts it there too, and the glow says so; a proposed snap elsewhere moves the glow."""
        host = pc()
        host["displays"][3]["join"] = {"to": "pc-s90d", "rel": "above", "point": "left"}
        b = self.body(host)
        self.assertEqual(b["virtual"]["frametop-pc-4"]["x"], b["monitors"]["HDMI-A-1"]["x"], "flush with its left edge")
        # dragged: the snap the hand has now, not the one it was kept with (#20's kde-spot)
        self.assertEqual(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2", ("pc-s90d", "above", "right")),
                         ("above", "pc-s90d", "right"))
        self.assertEqual(ft_pclayout.kde_spot(host, answer(), panels_for(host), "pc-v2"), ("above", "pc-s90d", "centre"),
                         "snapped to nothing: the nearest")


class TheGlowWithTheSwitchOff(unittest.TestCase):
    """With the switch off, the glow is where the POST puts the virtual monitor (anchored_rects), not
    where the rule alone has it."""

    def setup(self, small_panel=None):
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "backend": "kscreen", "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]}]}
        big = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        small = {"width": 1000, "height": 600, "refresh_mhz": 60000}
        # the desk: BIG, the primary, and SMALL right under BIG's left end
        reply = {"backend": "kscreen", "monitors": [
            {"id": "BIG", "on": True, "primary": True, "mode": big, "scale": 1.0, "position": {"x": 0, "y": 0}},
            {"id": "SMALL", "on": True, "mode": small, "scale": 1.0, "position": {"x": 0, "y": 1500}}],
            "frametop_clients": {"scale_percent": 100, "clients": {}}}
        # the virtual monitor dragged under BIG at its left end in VR
        left = -math.degrees(math.atan(1.0 / 2))
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "va": flat(left, -1.1, 1.0, 0.6)}
        if small_panel is not None:
            host["displays"].append(dict({"id": "small", "client": "frametop-pc-2", "app": "display:SMALL",
                                          "size": [1000, 600]}, **small_panel))
            panels["small"] = flat(50.0, 0.0, 1.0, 0.6)   # beside BIG in VR: the switch off leaves it at its desk place
        return host, reply, panels

    def test_the_glow_names_the_monitor_its_on_after_the_push(self):
        host, reply, panels = self.setup()
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 0, "y": 2100}}, "past SMALL, which is in the way")
        host["monitors"] = True   # (the rule's own: under BIG, at its left)
        self.assertEqual(ft_pclayout.kde_spot(host, reply, panels, "va"), ("below", "big", "left"))
        host["monitors"] = False
        self.assertIsNone(ft_pclayout.kde_spot(host, reply, panels, "va"),
                          "under SMALL in KDE, which has no panel here: no glow, not BIG's")

    def test_on_a_monitor_with_a_shown_panel_it_glows_there(self):
        host, reply, panels = self.setup({})
        self.assertEqual(ft_pclayout.kde_spot(host, reply, panels, "va"), ("below", "small", "left"))
        host, reply, panels = self.setup({"hidden": True})
        self.assertIsNone(ft_pclayout.kde_spot(host, reply, panels, "va"), "its panel hidden: nothing to glow on")


class TheStreamsRoute(unittest.TestCase):
    """A PC reached through its Steam Link dongle: its GET and POSTs go where its streams go (ft-stream's
    Route), with the token and pin of its own address."""

    def setUp(self):
        hm._routes.clear()
        self.addCleanup(hm._routes.clear)
        self.addCleanup(setattr, hm, "answers", hm.answers)
        self.up = {"10.35.78.20"}   # the dongle answers; the home network's address doesn't
        hm.answers = lambda address, port, timeout: address in self.up
        self.calls = []

    def request(self, address, method, path, body=None, timeout=2.0, port=0, token_address=None, **kw):
        self.calls.append((method, address, token_address))
        if address == "192.0.2.7":
            return 0, None   # unreachable
        return (200, answer()) if method == "GET" else (200, {"status": True})

    def host(self, route):
        h = pc()
        h.update(route=route, direct=["10.35.78.20"])
        return h

    def test_route_dongle_with_only_the_direct_address_up(self):
        ft_pclayout.send(self.host("dongle"), lambda h: panels_for(h), [].append, self.request)
        self.assertEqual(self.calls, [("GET", "10.35.78.20", "192.0.2.7"), ("POST", "10.35.78.20", "192.0.2.7")])
        self.calls.clear()
        hm.sync(self.host("dongle"), [].append, self.request)
        self.assertEqual({c for c in self.calls}, {("GET", "10.35.78.20", "192.0.2.7"), ("POST", "10.35.78.20", "192.0.2.7")})

    def test_auto_takes_the_dongle_while_it_answers_and_network_never(self):
        ft_pclayout.send(self.host("auto"), lambda h: panels_for(h), [].append, self.request)
        self.assertEqual([c[1] for c in self.calls], ["10.35.78.20", "10.35.78.20"])
        self.calls.clear()
        hm._routes.clear()
        self.up = set()
        ft_pclayout.send(self.host("auto"), lambda h: panels_for(h), [].append, self.request)
        self.assertEqual(self.calls, [("GET", "192.0.2.7", "192.0.2.7")], "its dongle down: its own address")
        self.calls.clear()
        self.up = {"10.35.78.20"}
        ft_pclayout.send(self.host("network"), lambda h: panels_for(h), [].append, self.request)
        self.assertEqual([c[1] for c in self.calls], ["192.0.2.7"])

    def test_route_dongle_with_its_dongle_down_asks_nothing(self):
        self.up = set()
        ft_pclayout.send(self.host("dongle"), lambda h: panels_for(h), [].append, self.request)
        self.assertEqual(self.calls, [])


def flat(across, up, w, h, d=2.0):
    """ft-screens' "get" (head frame) of a flat panel facing the eye at the origin, w x h metres."""
    a = math.radians(across)
    return {"center": (d * math.sin(a), up, -d * math.cos(a)), "x": (math.cos(a), 0.0, math.sin(a)), "y": (0.0, 1.0, 0.0),
            "z": (-math.sin(a), 0.0, math.cos(a)), "metres": w, "height": h, "curve": 0.0, "hand": "none"}


class SwitchOffAndPlanSizes(unittest.TestCase):
    """The switch off against the desk layout, a monitor sized by the PC's plan, and a busy PC (#19)."""

    def test_the_switch_off_with_only_real_monitors_still_tells_the_pc(self):
        host = pc(monitors=False)
        host["displays"] = host["displays"][:2]   # the Samsung and the S90D, no virtual monitor
        b = ft_pclayout.body_for(host, answer(), panels_for(host), seq=SEQ)
        self.assertEqual(b, {"real_monitors": False, "virtual": {}, "seq": SEQ, "anchor": DESK_ANCHOR})

    def test_with_the_switch_off_against_the_desk_layout_not_where_vr_left_them(self):
        """The plan let go and the real monitors still where the VR layout put them (the GET's
        `monitors`): the virtual ones go against the recorded desk layout (its `desk`)."""
        reply = answer()
        reply["monitors"][0]["position"] = {"x": 0, "y": 1595}     # where VR left the Samsung
        reply["monitors"][1]["position"] = {"x": 1920, "y": 1271}  # and the S90D
        reply["desk"] = [{"id": "DP-2", "on": True, "position": {"x": 0, "y": 226}, "mode": FHD, "scale": 1.0},
                         {"id": "HDMI-A-1", "on": True, "primary": True, "position": {"x": 1920, "y": 0}, "mode": UHD,
                          "scale": 1.25}]
        b = ft_pclayout.body_for(pc(monitors=False), reply, panels_for(pc()), seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-3": {"x": 4992, "y": 228}, "frametop-pc-4": {"x": 2326, "y": -1271}})

    def test_a_size_the_plan_refused_uses_the_monitors_own(self):
        """A 1024 x 768 stream of the Samsung, which stayed at 1920 x 1080 (the plan couldn't make
        it smaller): the S90D starts 1920 on from it, not 1024."""
        host = pc()
        host["displays"][0]["size"] = [1024, 768]
        b = ft_pclayout.body_for(host, answer(), panels_for(host), seq=SEQ)
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"] - b["monitors"]["DP-2"]["x"], 1920)

    def test_one_not_on_yet_takes_the_plan_as_the_pc_resolved_it(self):
        reply = answer()
        reply["monitors"][0].update(on=False, mode=None, wish={"on": True, "mode": {"width": 1280, "height": 720,
                                                                                   "refresh_mhz": 60000}, "scale": None})
        b = ft_pclayout.body_for(pc(), reply, panels_for(pc()), seq=SEQ)
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"] - b["monitors"]["DP-2"]["x"], 1280)

    def test_a_row_above_with_the_switch_off_snaps_as_a_whole(self):
        """Two 1000-wide virtual monitors side by side, centred above a 3000-wide real one: KDE
        has them at 500 and 1500 along it, as the rule and the glow have them, not 1000 and 2000."""
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]},
            {"id": "vb", "client": "frametop-pc-b", "app": "monitor", "size": [1000, 600]}]}
        mode = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        reply = {"backend": "kscreen", "monitors": [{"id": "BIG", "on": True, "primary": True, "mode": mode, "scale": 1.0,
                                                     "position": {"x": 0, "y": 0}}],
                 "frametop_clients": {"scale_percent": 100, "clients": {}}}
        span = math.degrees(math.atan(0.5 / 2))   # each 1 m wide at 2 m: half its width in degrees
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "va": flat(-span, 1.1, 1.0, 0.6), "vb": flat(span, 1.1, 1.0, 0.6)}
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 500, "y": -600}, "frametop-pc-b": {"x": 1500, "y": -600}})
        host["monitors"] = True   # (the rule's own, for comparison)
        on = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(on["virtual"]["frametop-pc-a"]["x"] - on["monitors"]["BIG"]["x"], 500)

    def test_a_busy_pc_is_asked_once_more(self):
        events, said = [], []
        request = FakePC(events)
        answers = iter([(503, {"error": "the desktop's layout is being changed; try again"}), (200, {"status": True})])
        real = request.__call__

        def busy_then_ok(address, method, path, body=None, timeout=2.0, port=0, **kw):
            if method == "GET":
                return real(address, method, path, body, timeout, port)
            request.posted.append((path, body, address))
            return next(answers)
        with mock.patch.object(ft_pclayout, "BUSY_RETRY_S", 0):
            ft_pclayout.send(pc(), lambda h: panels_for(h), said.append, busy_then_ok)
        self.assertEqual(len(request.posted), 2)
        self.assertEqual(said, [], "taken the second time")


class OneFrameAndTimeouts(unittest.TestCase):
    """Every body in one frame, a plan not applied yet, a row in the way, and the POST's wait (#19)."""

    def test_frame_every_body_names_its_anchor_and_its_place_in_the_frame(self):
        """The PC writes each place relative to where the anchor is live, so KDE moving the whole
        desktop to keep 0,0 never mixes frames: with the switch on the S90D's VR place, off its
        desk place."""
        on = ft_pclayout.body_for(pc(), answer(), panels_for(pc()), seq=SEQ)
        self.assertEqual(on["anchor"], {"id": "HDMI-A-1", **on["monitors"]["HDMI-A-1"]})
        off = ft_pclayout.body_for(pc(monitors=False), answer(), panels_for(pc()), seq=SEQ)
        self.assertEqual(off["anchor"], {"id": "HDMI-A-1", "x": 1920, "y": 0})

    def test_a_plan_not_applied_yet_sizes_by_the_plan(self):
        """A cold connect: the Samsung still in its desk mode (1920 x 1080) while the plan waits for
        its first stream to make it 1280 x 720: the S90D starts 1280 on, as it will be."""
        reply = answer()
        reply["monitors"][0]["wish"] = {"on": True, "mode": {"width": 1280, "height": 720, "refresh_mhz": 60000}, "scale": None}
        b = ft_pclayout.body_for(pc(), reply, panels_for(pc()), seq=SEQ)
        self.assertEqual(b["monitors"]["HDMI-A-1"]["x"] - b["monitors"]["DP-2"]["x"], 1280)

    def test_a_row_in_the_way_moves_as_one(self):
        """Two 600-high virtual monitors above a 3000-wide desk monitor, a second real monitor in
        the right half of their way: the whole row goes up past it, keeping its places, not one
        panel at y 0 and the other at -600."""
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]},
            {"id": "vb", "client": "frametop-pc-b", "app": "monitor", "size": [1000, 600]}]}
        big = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        small = {"width": 1000, "height": 600, "refresh_mhz": 60000}
        reply = {"backend": "kscreen", "monitors": [
                     {"id": "BIG", "on": True, "primary": True, "mode": big, "scale": 1.0, "position": {"x": 0, "y": 0}},
                     {"id": "R2", "on": True, "mode": small, "scale": 1.0, "position": {"x": 1600, "y": -600}}],
                 "frametop_clients": {"scale_percent": 100, "clients": {}}}
        span = math.degrees(math.atan(0.5 / 2))
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "va": flat(-span, 1.1, 1.0, 0.6), "vb": flat(span, 1.1, 1.0, 0.6)}
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 500, "y": -1200}, "frametop-pc-b": {"x": 1500, "y": -1200}})

    def test_the_post_outwaits_the_pcs_own_wait(self):
        """The PC waits up to 10 s for its layout's turn: the POST waits longer, so a busy 503
        gets back and is retried, not lost to a timeout."""
        events = []
        request = FakePC(events)
        timeouts = []

        def record(address, method, path, body=None, timeout=2.0, port=0, **kw):
            if method == "POST":
                timeouts.append(timeout)
            return request(address, method, path, body, timeout, port)
        ft_pclayout.send(pc(), lambda h: panels_for(h), [].append, record)
        self.assertGreater(timeouts[0], 10.0 + 16.0 + 5.0, "the lease wait, the write budget and a last write")


class RowsHeldByARealMonitor(unittest.TestCase):
    """With the switch off, a row a real monitor holds (#19)."""

    def test_a_row_held_by_a_real_monitor_still_clears_its_virtual_members(self):
        """A row above a 3000-wide desk monitor: a real monitor (its panel on the left, at its desk
        place 0,-600) and a virtual one beside it. The real one fixes where the row starts, but a
        second real monitor sits right where the virtual one would go (1000,-600): the virtual
        one moves up past it, not onto it."""
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "r1", "client": "frametop-pc-2", "app": "display:R1", "size": [1000, 600]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]}]}
        big = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        small = {"width": 1000, "height": 600, "refresh_mhz": 60000}
        reply = {"backend": "kscreen", "monitors": [
                     {"id": "BIG", "on": True, "primary": True, "mode": big, "scale": 1.0, "position": {"x": 0, "y": 0}},
                     {"id": "R1", "on": True, "mode": small, "scale": 1.0, "position": {"x": 0, "y": -600}},
                     {"id": "R2", "on": True, "mode": small, "scale": 1.0, "position": {"x": 1000, "y": -600}}],
                 "frametop_clients": {"scale_percent": 100, "clients": {}}}
        span = math.degrees(math.atan(0.5 / 2))
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "r1": flat(-span, 1.1, 1.0, 0.6), "va": flat(span, 1.1, 1.0, 0.6)}
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 1000, "y": -1200}})


class Sizes(unittest.TestCase):
    """A virtual monitor's size from the PC's live output; a row held by a real monitor; each send's seq."""

    def setUp(self):
        self.host = {"name": "PC", "address": "192.0.2.7", "monitors": True, "backend": "kscreen", "displays": [
            {"id": "s90d", "client": "frametop-pc-1", "app": "display:HDMI-A-1", "size": [3840, 2160]},
            {"id": "v1", "client": "frametop-pc-v1", "app": "monitor", "size": [3840, 2160]},
            {"id": "v3", "client": "frametop-pc-v3", "app": "monitor", "size": [1920, 1080]}]}
        self.reply = {"backend": "kscreen", "monitors": [
                          {"id": "HDMI-A-1", "on": True, "primary": True, "mode": UHD, "scale": 1.25, "position": {"x": 0, "y": 0}}],
                      "virtual_outputs": [{"id": "Virtual-1", "on": True, "scale": 1.0, "mode": FHD},
                                          {"id": "Virtual-3", "on": True, "scale": 1.0, "mode": FHD}],
                      "frametop_clients": {"scale_percent": 0, "clients": {
                          "frametop-pc-v1": {"output": "Virtual-1", "retained_scale": 1.0},
                          "frametop-pc-v3": {"output": "Virtual-3", "retained_scale": 1.0}}}}
        self.panels = {"s90d": flat(0.0, 0.0, 1.536, 0.864), "v1": flat(30.0, 0.0, 1.0, 0.56), "v3": flat(55.0, 0.0, 1.0, 0.56)}

    def test_a_virtual_monitor_takes_its_live_mode_not_its_saved_size(self):
        """v1's panel was saved at 3840 x 2160, but the PC made its monitor 1920 x 1080: the virtual
        monitor beyond it starts 1920 on, with no 1920-wide gap between them in KDE."""
        b = ft_pclayout.body_for(self.host, self.reply, self.panels, seq=SEQ)
        self.assertEqual(b["virtual"]["frametop-pc-v3"]["x"] - b["virtual"]["frametop-pc-v1"]["x"], 1920)
        ms, _, _ = ft_pclayout.monitors(self.host, self.reply, self.panels)
        self.assertEqual({m["name"]: (m["size"], m["pending"]) for m in ms if m.get("virtual")},
                         {"frametop-pc-v1": ((1920, 1080), False), "frametop-pc-v3": ((1920, 1080), False)})

    def test_a_live_output_turned_a_quarter_is_tall(self):
        self.reply["virtual_outputs"][0]["sideways"] = True
        ms, _, _ = ft_pclayout.monitors(self.host, self.reply, self.panels)
        self.assertEqual(next(m["size"] for m in ms if m["name"] == "frametop-pc-v1"), (1080, 1920))

    def test_a_virtual_monitor_not_made_yet_is_sized_by_its_launch_and_pending(self):
        self.reply["virtual_outputs"] = self.reply["virtual_outputs"][1:]
        ms, _, _ = ft_pclayout.monitors(self.host, self.reply, self.panels)
        self.assertEqual(next((m["size"], m["pending"]) for m in ms if m["name"] == "frametop-pc-v1"), ((3840, 2160), True))
        self.assertEqual(ft_pclayout.pending_clients(self.host, self.reply), {"frametop-pc-v1"})

    def test_a_row_held_by_a_real_monitor_takes_both_coordinates_from_its_desk_place(self):
        """The switch off: a desk monitor 3000 x 1500 at 0,0, a real monitor 1000 x 600 at 3000,0, and in VR
        that real monitor's panel above the big one with a virtual one beside it. The row goes by where
        the real one is on the desk, both ways: the virtual one beside it at 4000,0, sharing its edge, not
        at 4000,-600 touching it only at a corner."""
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "backend": "kscreen", "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "r", "client": "frametop-pc-2", "app": "display:R", "size": [1000, 600]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]}]}
        big = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        small = {"width": 1000, "height": 600, "refresh_mhz": 60000}
        reply = {"backend": "kscreen", "monitors": [
                     {"id": "BIG", "on": True, "primary": True, "mode": big, "scale": 1.0, "position": {"x": 0, "y": 0}},
                     {"id": "R", "on": True, "mode": small, "scale": 1.0, "position": {"x": 3000, "y": 0}}],
                 "frametop_clients": {"scale_percent": 100, "clients": {}}}
        span = math.degrees(math.atan(0.5 / 2))
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "r": flat(-span, 1.1, 1.0, 0.6), "va": flat(span, 1.1, 1.0, 0.6)}
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 4000, "y": 0}})

    def test_a_virtual_monitor_moved_out_of_the_way_still_shares_an_edge(self):
        """As above, with a second real monitor (no panel here) at 4000,0, where the virtual one would go:
        it moves up past it, and sits on that monitor's top edge (a whole edge shared, so the pointer
        crosses), touching the held one only at its corner."""
        host = {"name": "PC", "address": "192.0.2.7", "monitors": False, "backend": "kscreen", "displays": [
            {"id": "big", "client": "frametop-pc-1", "app": "display:BIG", "size": [3000, 1500]},
            {"id": "r", "client": "frametop-pc-2", "app": "display:R", "size": [1000, 600]},
            {"id": "va", "client": "frametop-pc-a", "app": "monitor", "size": [1000, 600]}]}
        big = {"width": 3000, "height": 1500, "refresh_mhz": 60000}
        small = {"width": 1000, "height": 600, "refresh_mhz": 60000}
        reply = {"backend": "kscreen", "monitors": [
                     {"id": "BIG", "on": True, "primary": True, "mode": big, "scale": 1.0, "position": {"x": 0, "y": 0}},
                     {"id": "R", "on": True, "mode": small, "scale": 1.0, "position": {"x": 3000, "y": 0}},
                     {"id": "R2", "on": True, "mode": small, "scale": 1.0, "position": {"x": 4000, "y": 0}}],
                 "frametop_clients": {"scale_percent": 100, "clients": {}}}
        span = math.degrees(math.atan(0.5 / 2))
        panels = {"big": flat(0.0, 0.0, 3.0, 1.5), "r": flat(-span, 1.1, 1.0, 0.6), "va": flat(span, 1.1, 1.0, 0.6)}
        b = ft_pclayout.body_for(host, reply, panels, seq=SEQ)
        self.assertEqual(b["virtual"], {"frametop-pc-a": {"x": 4000, "y": -600}})
        self.assertTrue(ft_pclayout._touches((4000, -600, 1000, 600), (4000, 0, 1000, 600)), "on R2's top edge")
        self.assertFalse(ft_pclayout._touches((4000, -600, 1000, 600), (3000, 0, 1000, 600)), "R's corner only")

    def test_each_send_is_numbered_on_the_monotonic_clock_and_names_its_boot(self):
        """The Frame's wall clock may step back (NTP, a dead RTC); its seq counts on the monotonic clock,
        and its boot says which count it is, so a reboot's sends are never stale at the PC."""
        with tempfile.NamedTemporaryFile("w", suffix=".boot", delete=False) as f:
            f.write("6c1f0a2e-boot\n")
        self.addCleanup(pathlib.Path(f.name).unlink)
        posted = []

        def request(address, method, path, body=None, timeout=2.0, port=0, **kw):
            if method == "GET":
                return 200, answer()
            posted.append(body)
            return 200, {"layout": "written"}
        with mock.patch.object(ft_pclayout, "BOOT_ID", f.name), \
                mock.patch.object(ft_pclayout.time, "time_ns", return_value=0), \
                mock.patch.object(ft_pclayout.time, "monotonic_ns", side_effect=[5_000_000, 9_000_000]):
            ft_pclayout.send(pc(), lambda h: panels_for(h), [].append, request)
            ft_pclayout.send(pc(), lambda h: panels_for(h), [].append, request)
        self.assertEqual([b["seq"] for b in posted], [5000, 9000], "the wall clock stepped back to 0: not used")
        self.assertEqual({b["boot"] for b in posted}, {"6c1f0a2e-boot"})

    def test_a_stale_answer_is_logged(self):
        said = []

        def request(address, method, path, body=None, timeout=2.0, port=0, **kw):
            return (200, answer()) if method == "GET" else (200, {"layout": "stale"})
        ft_pclayout.send(pc(), lambda h: panels_for(h), said.append, request)
        self.assertEqual(len(said), 1)
        self.assertIn("stale", said[0])

    def test_a_virtual_only_host_is_sent_its_layout_on_its_own_instance(self):
        """A host whose only display panel is a virtual monitor's on stream port 48989: the GET and the
        POST go to that instance (its port and its own token), never the default one."""
        host = {"name": "PC", "address": "192.0.2.7", "backend": "kscreen", "displays": [
            {"id": "v", "client": "frametop-pc-3", "app": "monitor", "size": [3840, 2160], "port": 48989},
            {"id": "w", "client": "frametop-pc-w", "app": "display:DP-2", "window": True, "port": 50000}]}
        ports = []

        def request(address, method, path, body=None, timeout=2.0, port=0, **kw):
            ports.append((method, port))
            return (200, answer()) if method == "GET" else (200, {"layout": "written"})
        ft_pclayout.send(host, lambda h: {"v": panels_for(pc())["pc-v1"]}, [].append, request)
        self.assertEqual(ports, [("GET", 48989), ("POST", 48989)])


class CentrePanel(unittest.TestCase):
    """Which of a PC's panels is its centre panel (GLOSSARY.md), for ft-screens' swaps and slides (#50)."""

    def test_the_panel_of_the_pcs_primary_monitor(self):
        self.assertEqual(ft_pclayout.centre_panel(pc(), answer()), ("pc-s90d", ["pc-dp2", "pc-s90d", "pc-v1", "pc-v2"]))

    def test_no_primary_monitors_panel_here_goes_by_screen_1(self):
        host = pc()
        host["displays"][1]["off"] = True   # the S90D's panel disconnected
        self.assertEqual(ft_pclayout.centre_panel(host, answer()), (None, ["pc-dp2", "pc-v1", "pc-v2"]))
        reply = answer()
        for m in reply["monitors"]:
            m["primary"] = False
        self.assertEqual(ft_pclayout.centre_panel(pc(), reply)[0], None, "no primary on the PC")
        only_virtual = pc()
        only_virtual["displays"] = only_virtual["displays"][2:]
        self.assertEqual(ft_pclayout.centre_panel(only_virtual, answer()), (None, ["pc-v1", "pc-v2"]), "only virtual monitors")

    def test_a_hidden_primary_panel_is_still_the_centre(self):
        """Hiding the centre panel hands KDE's primary on (#23); the centre panel stays its own."""
        host = pc()
        host["displays"][1]["hidden"] = True
        self.assertEqual(ft_pclayout.centre_panel(host, answer()), ("pc-s90d", ["pc-dp2", "pc-s90d", "pc-v1", "pc-v2"]))

    def test_the_desks_primary_while_its_monitor_is_off(self):
        """Its monitor off while its panel's hidden (#23), the PC hands its primary to another: the
        centre panel is still the one of the desk layout's primary, until it's shown again."""
        host = pc()
        host["displays"][1]["hidden"] = True
        reply = answer()
        reply["desk"] = [dict(m) for m in reply["monitors"]]
        reply["monitors"][1].update(on=False, primary=False)
        reply["monitors"][0]["primary"] = True
        self.assertEqual(ft_pclayout.centre_panel(host, reply)[0], "pc-s90d")
        reply["desk"] = None   # (no desk layout recorded: as the PC has it now)
        self.assertEqual(ft_pclayout.centre_panel(host, reply)[0], "pc-dp2")

    def test_of_two_panels_of_the_primary_the_shown_one(self):
        host = pc()
        host["displays"][1]["hidden"] = True
        host["displays"].append({"id": "pc-s90d-b", "client": "frametop-pc-5", "app": "display:HDMI-A-1", "size": [1920, 1080],
                                 "screen": 105})
        self.assertEqual(ft_pclayout.centre_panel(host, answer())[0], "pc-s90d-b")


class NoRealMonitorAndTheReference(unittest.TestCase):
    """A KDE PC with no real monitor (council round 4, K2), and a PC's wall read from Screen 1 when its
    primary has no panel here (K3)."""

    def test_a_pc_with_no_real_monitor_places_its_virtual_ones(self):
        """Read fine, with only virtual outputs: the virtual monitors go as the rule lays them out, a
        virtual one anchoring them, whatever the switch; never an empty `virtual`."""
        reply = answer()
        reply["monitors"], reply["desk"] = [], []
        bodies = {}
        for switch in (True, False):
            host = pc(monitors=switch)
            host["displays"] = host["displays"][2:]   # its two virtual monitors only
            bodies[switch] = ft_pclayout.body_for(host, reply, panels_for(host), seq=SEQ)
            self.assertEqual(set(bodies[switch]["virtual"]), {"frametop-pc-3", "frametop-pc-4"}, f"switch {switch}")
            self.assertNotIn("anchor", bodies[switch], "no real monitor to anchor on: the PC ties it to a virtual one")
        self.assertEqual(bodies[False]["virtual"], bodies[True]["virtual"], "the rule's places either way")
        v1, v2 = (bodies[False]["virtual"][c] for c in ("frametop-pc-3", "frametop-pc-4"))
        self.assertEqual(v2["y"] + 1271, v1["y"], "Virtual-2 standing on Virtual-1's row")

    def test_virtual_panels_only_go_left_to_right_from_screen_1_whatever_their_order(self):
        """Only virtual panels on a PC (its primary has none here): the wall is read from Screen 1's pose,
        so the order KDE gets doesn't hang on which panel comes first in the layout file."""
        import itertools
        reply = answer()
        host = pc()
        host["displays"] = [dict(d) for d in host["displays"][2:]] + [
            {"id": "pc-v3", "client": "frametop-pc-5", "app": "monitor", "size": [3840, 2160], "screen": 105}]
        reply["virtual_outputs"].append({"id": "Virtual-3", "on": True, "scale": 1.7, "mode": UHD})
        reply["frametop_clients"]["clients"]["frametop-pc-5"] = {"output": "Virtual-3", "retained_scale": 1.7}
        # spread round you: which one leads moves the seam behind it, and with it the order
        panels = {"pc-v1": flat(-150.0, 0.0, 1.13, 0.64), "pc-v2": flat(-30.0, 0.0, 1.13, 0.64), "pc-v3": flat(90.0, 0.0, 1.13, 0.64)}
        screen_1 = flat(0.0, 0.0, 1.0, 0.56)
        seen = set()
        for order in itertools.permutations(host["displays"]):
            h = dict(host, displays=list(order))
            b = ft_pclayout.body_for(h, reply, panels, seq=SEQ, reference=screen_1)
            left_to_right = sorted(b["virtual"], key=lambda c: b["virtual"][c]["x"])
            seen.add(tuple(left_to_right))
        self.assertEqual(seen, {("frametop-pc-3", "frametop-pc-4", "frametop-pc-5")}, "from Screen 1: left, ahead-left, right")


class WhenItIsSent(unittest.TestCase):
    """ft-layout's senders, with ft-screens and the PCs as stand-ins."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        spec = importlib.util.spec_from_file_location("pc_layout_layout", LAYOUT / "ft_layout.py")
        self.m = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = self.m   # (remote away hands itself to ft_remoteaway by its name)
        self.addCleanup(sys.modules.pop, spec.name, None)
        spec.loader.exec_module(self.m)
        here = pathlib.Path(self.tmp.name)
        self.m.CONF_PATH = str(here / "frametop.conf")
        self.m.LAYOUT_PATH = str(here / "layout.json")
        self.m.PC_LAYOUT_LOCK = str(here / "pc-layout.lock")
        self.m.PC_SPOT_CACHE = str(here / "pc-spot.json")
        self.m.SHOWN_LOCK = str(here / "shown.lock")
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
        self.refreshed = []   # (pc-refresh runs of its own: recorded, not started)
        self.m.refresh_pc_layouts = lambda names, resized=None: self.refreshed.append(names if resized is None else (names, resized))

        self.real_place = self.m.place_remotes

        def place(sock, layout, count, eye, heading, only=None, keep_parked=False):
            if self.screens.placed is not None:
                self.screens.placed |= {n for n, _, d in self.m.remote_displays(layout) if only is None or d["id"] in only}
            self.events.append("placed")
        self.m.place_remotes = place

    def sent(self):
        return [unnumbered(body) for path, body, _ in self.pc.posted if path == ft_pclayout.PATH]

    def test_a_remote_panels_drop(self):
        """ft-screens runs `ft-layout remote pc-layout N` once a PC panel's move has settled."""
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual(self.sent(), [unnumbered(USERS)])
        self.assertEqual(self.events, ["layout"], "the layout alone: no plan, no stream")

    def test_ft_screens_is_told_the_pcs_centre_panel(self):
        """With the layout, ft-screens hears which panel is the PC's centre panel (the S90D's, 102) and
        which panels go by it, before a swap or a slide needs it (#50)."""
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual(self.screens.told, [f"centre {KEY} 102 101 102 103 104"])
        self.assertEqual(self.sent(), [unnumbered(USERS)])

    def test_a_pc_without_its_primarys_panel_is_told_screen_1(self):
        layout = {"hosts": [pc()]}
        layout["hosts"][0]["displays"][1]["off"] = True
        self.m.save_layout(layout)
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.screens.told, [f"centre {KEY} none 101 103 104"])

    def test_an_older_ft_screens_holds_up_nothing(self):
        ask = self.screens.ask

        def before_50(text, timeout=10.0):
            if text.startswith("centre"):
                raise RuntimeError("error unknown command")
            return ask(text, timeout)
        self.screens.ask = before_50
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual(self.sent(), [unnumbered(USERS)])
        self.assertTrue(any("centre" in x for x in self.said), self.said)

    def test_not_a_kde_pc_still_tells_its_centre(self):
        """The centre panel is the panel of the PC's primary whatever its desktop: swaps and slides on a
        Hyprland PC's panels go from it too, though it gets no KDE layout."""
        self.pc.reply = dict(answer(), backend="hyprland")
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual(self.screens.told, [f"centre {KEY} 102 101 102 103 104"])
        self.assertEqual(self.sent(), [])

    def test_a_pc_asleep_keeps_its_panels_centre_untold(self):
        """A PC that doesn't answer (asleep): ft-screens hears its panels but not its primary, so the
        centre it had stays, or stays unknown until a stream goes live (#50)."""
        self.pc.status = 0
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual(self.screens.told, [f"centre {KEY} keep 101 102 103 104"])
        self.assertEqual(self.sent(), [])

    def test_a_stream_going_live_asks_the_pcs_centre_again(self):
        """ft-screens runs `ft-layout remote pc-centre N` when a display panel whose PC's centre it doesn't
        know goes live (the PC awake now): the PC's primary asked and told, and nothing else sent."""
        self.m.remote_command(["pc-centre", "103"])
        self.assertEqual(self.screens.told, [f"centre {KEY} 102 101 102 103 104"])
        self.assertEqual(self.sent(), [])
        self.assertEqual(self.events, [], "no plan, no stream, no layout")

    def test_a_display_panel_set_to_another_app_leaves_its_pcs_centre(self):
        """`remote set ID app=APP` makes a display panel an app's (a regular streamed app): its PC's next
        word leaves it out, so ft-screens drops it from the PC (#50)."""
        self.m.remote_command(["set", "pc-v2", "app=Desktop"])
        self.assertEqual(self.screens.told[-1], f"centre {KEY} 102 101 102 103")

    def test_the_pcs_last_display_panel_set_to_another_app(self):
        """With no display panel of its monitors left, the PC gets no layout, but ft-screens still hears
        it has no panels, unasked."""
        layout = {"hosts": [pc()]}
        layout["hosts"][0]["displays"] = [dict(layout["hosts"][0]["displays"][3], app="Desktop")]
        self.m.save_layout(layout)
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.screens.told, [f"centre {KEY} keep"])
        self.assertEqual(self.pc.asked, [])

    def test_the_pcs_key_is_its_own_whatever_its_displays(self):
        """ft-screens knows a PC by one name, whatever displays it has left: a custom port on its
        last display, the display set to another app, or none at all (#50)."""
        host = pc()
        for d in host["displays"]:
            d["port"] = 48089
        self.assertEqual(self.m.pc_key(host), KEY)
        host["displays"] = [dict(host["displays"][0], app="Desktop")]
        self.assertEqual(self.m.pc_key(host), KEY)
        host["displays"] = []
        self.assertEqual(self.m.pc_key(host), KEY)
        other = dict(pc(), name="PC 2")
        self.assertNotEqual(self.m.pc_key(other), KEY, "another PC, another name")

    def test_the_last_display_on_a_custom_port_set_to_an_app(self):
        """Its PC's last display panel (on a custom port) set to another app: ft-screens hears the PC has
        no display panels, under the name it registered them by."""
        layout = {"hosts": [pc()]}
        layout["hosts"][0]["displays"] = [dict(layout["hosts"][0]["displays"][1], port=48089)]
        self.m.save_layout(layout)
        self.m.remote_command(["pc-layout"])
        self.assertTrue(self.screens.told[0].startswith(f"centre {KEY} "), self.screens.told)
        self.m.remote_command(["set", "pc-s90d", "app=Desktop"])
        self.assertEqual(self.screens.told[-1], f"centre {KEY} keep")

    def test_the_last_display_removed(self):
        """Its PC's last display panel removed: ft-screens hears the PC has none, so a panel made at its
        number later doesn't go by the old PC's centre."""
        layout = {"hosts": [pc()]}
        layout["hosts"][0]["displays"] = layout["hosts"][0]["displays"][1:2]
        self.m.save_layout(layout)
        self.m.run_stream = lambda *a, **kw: (0, "unpaired", "")
        with mock.patch.object(self.m.time, "sleep"):
            self.m.remote_command(["remove", "pc-s90d"])
        self.assertEqual(self.screens.told[-1], f"centre {KEY} keep")

    def test_hiding_a_monitors_panel_puts_it_away(self):
        """ft-layout hide N on the Samsung's panel (#23): the row closes up in VR (`conceal N slide`), its
        stream stops, and the PC turns the monitor off (the plan, then the layout)."""
        self.screens.running = [101, 102, 103, 104]
        self.m.set_hidden("101", True)
        self.assertEqual(self.screens.words, ["conceal 101 slide", "remote 101 stop"])
        self.assertEqual(self.events, ["layout", "plans"], "the layout that names it hidden first, then the plan (#23)")
        self.assertEqual(self.sent()[-1]["off"], ["DP-2"])
        self.assertIs(self.m.load_layout()["hosts"][0]["displays"][0]["hidden"], True)

    def test_showing_it_turns_its_monitor_on_before_its_stream(self):
        """show N (#23): the plan turns the monitor on and a layout takes it off the VR layout's
        off list, and the PC says it's on, before its stream is asked for (else the PC refuses it, 409);
        then the panel comes back where it was and its row opens out (`reveal N slide`, once its picture's
        up: ft-screens), and the layout goes again."""
        self.screens.running = [102, 103, 104]
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        asked = []
        self.addCleanup(setattr, hm, "on_of", hm.on_of)
        hm.on_of = lambda host, ids, log, request=None, **kw: (asked.append(ids), self.events.append("on?"), set(ids))[2]
        self.m.set_hidden("101", False)
        self.assertEqual(self.events, ["plans", "layout", "on?", "start 101", "placed", "layout"])
        self.assertEqual(asked, [["DP-2"]])
        self.assertEqual(self.sent()[0]["off"], [], "off the off list before its stream starts")
        self.assertEqual(self.screens.words, ["reveal 101 slide"])
        self.assertEqual(self.sent()[-1], unnumbered(USERS))

    def test_a_shows_first_layout_doesnt_wait_on_a_slow_pc(self):
        """Its first layout (off the VR layout's off list) waits for the PC SHOW_ASK_S and SHOW_POST_S,
        once, not a whole send's 35 s and its retry: the send after it's shown is a whole one."""
        self.screens.running = [102, 103, 104]
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.addCleanup(setattr, hm, "on_of", hm.on_of)
        hm.on_of = lambda host, ids, log, request=None, **kw: set(ids)
        self.m.set_hidden("101", False)
        self.assertEqual(self.pc.post_timeouts, [self.m.SHOW_POST_S, ft_pclayout.POST_TIMEOUT_S])
        self.assertEqual([t for _, t in self.pc.asked], [self.m.SHOW_ASK_S, ft_pclayout.ASK_S])
        self.assertLessEqual(self.m.SHOW_ASK_S + self.m.SHOW_POST_S, 10.0)
        self.pc.post_timeouts.clear()
        self.pc.during_post = lambda: None
        real = self.pc.__call__
        busy = []

        def slow(address, method, path, body=None, timeout=2.0, port=0, **kw):
            if method == "POST" and path == ft_pclayout.PATH and timeout < ft_pclayout.POST_TIMEOUT_S:
                busy.append(timeout)
                return 503, {"error": "busy"}
            return real(address, method, path, body, timeout, port, **kw)
        ft_hostapi.request = slow
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.m.set_hidden("101", False)
        self.assertEqual(busy, [self.m.SHOW_POST_S], "a busy PC isn't asked again: the send after the show has it")

    def test_a_show_the_pc_doesnt_confirm_stays_to_do_again(self):
        """Its monitor not on in time (#23): no stream asked for, and the display stays
        hidden in the file, its monitor off again, so the next show tries again from the start."""
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.screens.running = [102, 103, 104]
        answers = [False, True]
        self.addCleanup(setattr, hm, "on_of", hm.on_of)
        hm.on_of = lambda host, ids, log, request=None, **kw: (self.events.append("on?"), set(ids) if answers.pop(0) else set())[1]
        self.m.set_hidden("101", False)
        self.assertNotIn("start 101", self.events)
        self.assertIs(self.m.load_layout()["hosts"][0]["displays"][0]["hidden"], True)
        self.assertEqual(self.sent()[-1]["off"], ["DP-2"], "its monitor off again")
        self.assertNotIn("reveal 101 slide", self.screens.words)
        self.events.clear()
        self.m.set_hidden("101", False)
        self.assertEqual(self.events, ["plans", "layout", "on?", "start 101", "placed", "layout"])

    def test_show_all_starts_each_panel_whose_monitor_comes_on(self):
        """show all with the Samsung's and the S90D's panels hidden, the Samsung unplugged meanwhile (#23):
        the S90D, on, streams and shows; only the Samsung stays hidden, to show again."""
        layout = self.m.load_layout()
        for d in layout["hosts"][0]["displays"][:2]:
            d["hidden"] = True
        self.m.save_layout(layout)
        self.screens.running = [103, 104]
        self.pc.reply["monitors"][0]["on"] = False   # DP-2 doesn't come on
        self.addCleanup(setattr, hm, "ON_WAIT_S", hm.ON_WAIT_S)
        hm.ON_WAIT_S = 0.05
        self.m.set_hidden("all", False)
        self.assertIn("start 102", self.events)
        self.assertNotIn("start 101", self.events)
        displays = self.m.load_layout()["hosts"][0]["displays"]
        self.assertEqual([d.get("hidden") for d in displays[:2]], [True, None])
        self.assertIn("reveal 102 slide", self.screens.words)
        self.assertNotIn("reveal 101 slide", self.screens.words)

    def test_connect_and_the_switch_wait_for_a_hide_or_show(self):
        """Connect and the monitors switch read and save the layout under the hide and show lock (#23),
        so neither saves its hosts over a hide made meanwhile."""
        import fcntl
        import threading
        for args in (["connect", "pc-dp2"], ["host", "PC", "mic=on"]):
            done = []
            with open(self.m.SHOWN_LOCK, "w") as held:
                fcntl.flock(held, fcntl.LOCK_EX)
                t = threading.Thread(target=lambda: (self.m.remote_command(args), done.append(1)))
                t.start()
                t.join(0.5)
                self.assertEqual(done, [], args)
            t.join(5)
            self.assertEqual(done, [1], args)

    def test_a_drops_layout_never_lands_over_a_switch_turned_off_meanwhile(self):
        """Astra K1: a drop's pc-layout read the PC's settings (the switch on); the switch went off and sent
        its layout before the drop's took the PC layout lock; the drop's then went with real_monitors true
        and a newer seq, and the PC took the real monitors back into VR. The drop reads its host under the
        hide and show lock, which the switch holds too, so one goes wholly before the other."""
        import threading
        self.addCleanup(setattr, hm, "sync", hm.sync)
        self.addCleanup(setattr, hm, "release", hm.release)
        hm.sync = lambda host, log, request=None: None
        hm.release = lambda host, log, request=None: True
        real_load = self.m.load_layout
        switch = []

        def load():
            layout = real_load()
            if not switch:   # the drop's read: the switch turned off now, on another ft-layout
                t = threading.Thread(target=self.m.remote_command, args=(["host", "PC", "monitors=off"],))
                switch.append(t)
                t.start()
                t.join(0.5)   # done by now, unless it waits for the drop
            return layout
        self.m.load_layout = load
        self.m.remote_command(["pc-layout", "104"])
        switch[0].join(5)
        self.assertFalse(switch[0].is_alive())
        sent = [body for path, body, _ in self.pc.posted if path == ft_pclayout.PATH]
        self.assertEqual([b["real_monitors"] for b in sent], [True, False], "the drop's, then the switch's")
        self.assertLess(sent[0]["seq"], sent[1]["seq"], "the switch's is the newer: the PC ends with it")

    def test_a_refresh_reads_its_host_under_the_hide_and_show_lock(self):
        """K1 too: pc-refresh loads the host and sends it as one, so a hide or the switch can't come between."""
        import fcntl
        import threading
        done = []
        with open(self.m.SHOWN_LOCK, "w") as held:
            fcntl.flock(held, fcntl.LOCK_EX)
            t = threading.Thread(target=lambda: (self.m.pc_refresh({"PC"}), done.append(1)))
            t.start()
            t.join(0.5)
            self.assertEqual((done, self.sent()), ([], []), "waits for the hide or show under way")
        t.join(5)
        self.assertEqual(done, [1])
        self.assertEqual(self.sent(), [unnumbered(USERS)])

    def test_the_wall_is_read_from_screen_1(self):
        """K3: each send gives the rule Screen 1's pose (ft-screens' `get 1`, in the head frame), else
        straight ahead, as the reference for a PC whose primary has no panel here."""
        given = []
        real = ft_pclayout.body_for

        def body_for(host, answer, panels, seq=None, reference=None):
            given.append(reference)
            return real(host, answer, panels, seq, reference=reference)
        with mock.patch.object(ft_pclayout, "body_for", body_for):
            self.m.remote_command(["pc-layout"])
            ask = self.screens.ask
            one = "ok " + " ".join(map(str, [0.5, 1.2, -2.0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1.0, 0.56, 0])) + " none"
            self.screens.ask = lambda text, timeout=10.0: one if text == "get 1" else ask(text, timeout)
            self.m.remote_command(["pc-layout"])
        self.assertIsNone(given[0], "no Screen 1 here: none, so body_for reads from straight ahead (AHEAD)")
        self.assertEqual(tuple(round(v, 6) for v in given[1]["center"]), (0.5, 0.0, -2.0), "Screen 1, in the head frame")

    def test_hiding_on_a_pc_that_isnt_kde_only_hides(self):
        """On Hyprland or Windows, or a PC whose desktop isn't known yet, hiding a panel keeps the hide it
        had before #23: its row closes up in VR, its stream goes on (slowly) and nothing goes to the PC."""
        for backend in ("hyprland", "windows", None):
            host = pc()
            if backend:
                host["backend"] = backend
            else:
                host.pop("backend")
            self.m.save_layout({"hosts": [host]})
            self.screens.words.clear()
            self.events.clear()
            self.screens.running = [101, 102, 103, 104]
            self.m.set_hidden("101", True)
            self.assertEqual(self.screens.words, ["conceal 101 slide"], backend)
            self.assertEqual(self.events, [], backend)

    def test_a_pcs_desktop_is_learned_from_its_answer(self):
        """The PC's answer says its desktop (`backend`): kept on the host, so a hide knows a KDE PC."""
        host = pc()
        host.pop("backend")
        self.m.save_layout({"hosts": [host]})
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.m.load_layout()["hosts"][0]["backend"], "kscreen")

    def test_a_cold_show_starts_its_stream_to_turn_its_monitor_on(self):
        """No stream holds the plan on the PC (`streams` 0): showing a real monitor's panel whose monitor is
        off sends the plan and the layout, then starts its stream at once; the PC's display launch turns
        the monitor on (its hold comes first there)."""
        self.screens.running = []
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.pc.reply["streams"] = 0
        self.pc.reply["monitors"][0]["on"] = False   # DP-2 off, as the desk layout has it
        self.m.set_hidden("101", False)
        self.assertEqual(self.events[:3], ["plans", "layout", "start 101"])
        self.assertIsNone(self.m.load_layout()["hosts"][0]["displays"][0].get("hidden"))

    def test_a_live_show_waits_for_its_monitor_to_come_on(self):
        """A stream holds the plan (`streams` 1): the plan's change is applied now, so the show waits for
        the monitor to be on, and without it, it's hidden again."""
        self.screens.running = [102]
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.pc.reply["streams"] = 1
        self.pc.reply["monitors"][0]["on"] = False
        self.addCleanup(setattr, hm, "ON_WAIT_S", hm.ON_WAIT_S)
        hm.ON_WAIT_S = 0.05
        self.m.set_hidden("101", False)
        self.assertNotIn("start 101", self.events)
        self.assertIs(self.m.load_layout()["hosts"][0]["displays"][0]["hidden"], True)

    def test_a_layout_with_a_virtual_monitor_not_made_yet_goes_again_once_it_is(self):
        """Sent before the PC made Virtual-1 (sized by its stream's launch size), a refresh is asked for;
        it sends once the PC has made it, with its live size, and asks for no refresh of its own."""
        made = self.pc.reply["virtual_outputs"]
        self.pc.reply["virtual_outputs"] = made[1:]
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.refreshed, [["PC"]])
        self.pc.reply["virtual_outputs"] = made
        self.pc.posted.clear()
        self.m.pc_refresh({"PC"})
        self.assertEqual(self.sent(), [unnumbered(USERS)])
        self.assertEqual(self.refreshed, [["PC"]], "no second refresh")

    def test_a_virtual_monitor_set_to_another_size_goes_again_once_the_pc_has_resized_it(self):
        """Astra F3: Virtual-1's panel set to another size. The layout goes before its stream starts over,
        sized by the output as it still is (live, so not pending); its stream starts over and pc-refresh
        waits for the output to change, then sends it at its new size, so no gap is left. A route's own
        size the same."""
        for kv in ("size=2560x1440", "direct.size=2560x1440"):
            self.refreshed.clear()
            self.m.save_layout({"hosts": [pc()]})
            self.pc.reply = answer()
            self.m.remote_command(["set", "pc-v1", kv])
            self.assertIn((["PC"], {"PC": {"frametop-pc-3": ["Virtual-1", 3840, 2160]}}), self.refreshed, kv)
            resized = self.refreshed[-1][1]
            self.pc.posted.clear()
            self.addCleanup(setattr, self.m, "PC_REFRESH_WAIT_S", self.m.PC_REFRESH_WAIT_S)
            self.m.PC_REFRESH_WAIT_S, self.m.PC_REFRESH_STEP_S = 0.05, 0.01
            self.m.pc_refresh({"PC"}, resized)
            self.assertEqual(self.sent(), [], "the old output as it was: waited for")
            self.pc.reply["virtual_outputs"][0]["mode"] = {"width": 2560, "height": 1440, "refresh_mhz": 60000}
            self.m.pc_refresh({"PC"}, resized)
            self.assertEqual(len(self.sent()), 1, kv)
            ms, _, _ = ft_pclayout.monitors(self.m.load_layout()["hosts"][0], self.pc.reply,
                                            panels_for(self.m.load_layout()["hosts"][0]))
            self.assertEqual(next(m["size"] for m in ms if m["name"] == "frametop-pc-3"), (1506, 848), "its new size")

    def test_a_refresh_gives_up_on_a_virtual_monitor_never_made(self):
        self.pc.reply["virtual_outputs"] = []
        self.addCleanup(setattr, self.m, "PC_REFRESH_WAIT_S", self.m.PC_REFRESH_WAIT_S)
        self.m.PC_REFRESH_WAIT_S, self.m.PC_REFRESH_STEP_S = 0.05, 0.01
        self.m.pc_refresh({"PC"})
        self.assertEqual(self.sent(), [])
        self.assertTrue(any("not made" in line for line in self.said))

    def test_the_glows_kept_answer_goes_when_the_layout_changes(self):
        """The glow keeps the PC's answer for one drag (PC_SPOT_KEEP_S): a layout sent, a panel hidden or
        shown, and the switch changed each let it go, so the next glow asks the PC afresh."""
        cache = pathlib.Path(self.m.PC_SPOT_CACHE)
        self.addCleanup(setattr, hm, "sync", hm.sync)
        self.addCleanup(setattr, hm, "release", hm.release)
        hm.sync = lambda host, log, request=None: None
        hm.release = lambda host, log, request=None: True
        for why, run in (("a layout sent", lambda: self.m.remote_command(["pc-layout"])),
                         ("a hide", lambda: self.m.set_hidden("101", True)),
                         ("the switch", lambda: self.m.remote_command(["host", "PC", "monitors=off"]))):
            cache.write_text('{"192.0.2.7:0": {"at": 1e18, "answer": {}}}')
            run()
            self.assertFalse(cache.exists(), why)

    def test_hiding_a_virtual_monitors_panel_lets_it_go(self):
        self.screens.running = [101, 102, 103, 104]
        self.m.set_hidden("103", True)
        self.assertEqual(self.screens.words, ["conceal 103 slide", "remote 103 stop"])
        self.assertNotIn("frametop-pc-3", self.sent()[-1]["virtual"])

    def test_hide_all_goes_by_each_panel(self):
        """hide all (#23): a panel with nothing in ft-screens (disconnected, or put away already)
        is only saved hidden, and one ft-screens refuses doesn't stop the rest."""
        layout = self.m.load_layout()
        layout["screens"] = [{}]
        layout["hosts"][0]["displays"][0]["off"] = True        # disconnected
        layout["hosts"][0]["displays"][1]["hidden"] = True     # put away already
        self.m.save_layout(layout)
        self.screens.running = [103, 104]
        self.screens.refuse = {"conceal 103 slide"}
        self.m.set_hidden("all", True)
        self.assertEqual(self.screens.words, ["conceal 1 slide", "conceal 103 slide", "conceal 104 slide",
                                              "remote 103 stop", "remote 104 stop"])
        self.assertTrue(all(d.get("hidden") for d in self.m.load_layout()["hosts"][0]["displays"]))

    def test_hiding_with_the_switch_off_only_slides(self):
        """The switch off, a real monitor is the PC's own: its panel hides and its row closes up, its
        stream goes on (slowly) and nothing is sent."""
        self.m.save_layout({"hosts": [pc(monitors=False)]})
        self.screens.running = [101, 102, 103, 104]
        self.m.set_hidden("101", True)
        self.assertEqual(self.screens.words, ["conceal 101 slide"])
        self.assertEqual(self.events, [])

    def test_a_put_away_panel_doesnt_stream(self):
        """Hidden with its monitor put away: a profile or the desktop starting, or the headset back on,
        doesn't start its stream (the PC would refuse it: its monitor is off), and stops it if it runs."""
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.m.start_remotes_now(self.m.load_layout(), None)
        self.assertNotIn("start 101", self.events)
        self.assertIn("start 102", self.events)
        self.screens.running = [101]
        self.events.clear()
        self.m.start_remotes(self.screens, self.m.load_layout())
        self.assertIn("remote 101 stop", self.screens.words)
        self.assertNotIn("start 101", self.events)

    def test_the_headset_back_on_parks_a_put_away_panel(self):
        """The desktop started with no head pose (the headset off) left a hidden display unparked (#23):
        the headset back on parks it, keeping one ft-screens has."""
        ra = sys.modules.get("ft_remoteaway") or importlib.import_module("ft_remoteaway")
        self.addCleanup(setattr, ra, "LOCK", ra.LOCK)
        ra.LOCK = str(pathlib.Path(self.tmp.name) / "away.lock")
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.m.place_remotes = self.real_place
        self.m.remote_command(["away", "off"])
        parks = [w for w in self.screens.words if w.startswith("park 101 ")]
        self.assertTrue(parks and parks[-1].endswith(" keep"))

    def test_a_put_away_panel_keeps_its_place_and_join(self):
        """A profile or the desktop starting places a hidden display whose monitor's put away as a ghost
        (#23): `park N` where it goes, and its join, though no stream runs for it."""
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0].update(hidden=True, join={"to": "pc-s90d", "rel": "left", "point": "centre"})
        self.m.save_layout(layout)
        joined = []
        ask = self.screens.ask
        self.screens.ask = lambda text, timeout=10.0: (joined.append(text) if text.startswith("join ") else None, ask(text, timeout))[1]
        self.real_place(self.screens, self.m.load_layout(), 0, EYE, 0.0)
        parks = [w for w in self.screens.words if w.startswith("park ")]
        self.assertEqual([w.split()[1] for w in parks], ["101"])
        self.assertEqual(len(parks[0].split()), 11)   # (N, x y z, yaw pitch roll, metres height curve)
        self.assertIn("join 101 102 left centre", joined)

    def test_connecting_a_hidden_virtual_display_makes_no_monitor(self):
        """Connect on a display hidden with its monitor put away (#23): its place kept (park), no
        stream, so no virtual monitor while it's hidden."""
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][2].update(off=True, hidden=True)
        self.m.save_layout(layout)
        self.m.place_remotes = self.real_place
        self.m.remote_command(["connect", "pc-v1"])
        self.assertNotIn("start 103", self.events)
        parks = [w for w in self.screens.words if w.startswith("park 103 ")]
        self.assertTrue(parks and parks[-1].endswith(" keep"), "a place ft-screens kept this run stays")
        self.assertNotIn("frametop-pc-3", self.sent()[-1]["virtual"])

    def test_the_switch_turns_a_hidden_real_monitors_stream_on_and_off(self):
        """A real monitor's panel hidden, then the switch changed (#23): off, its monitor is the
        PC's own again, so its stream starts (still hidden); on, its monitor goes off and its stream stops."""
        self.addCleanup(setattr, hm, "sync", hm.sync)
        self.addCleanup(setattr, hm, "release", hm.release)
        hm.sync = lambda host, log, request=None: None
        hm.release = lambda host, log, request=None: True
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["hidden"] = True
        self.m.save_layout(layout)
        self.screens.running = [102, 103, 104]
        self.addCleanup(setattr, hm, "wait_on", hm.wait_on)
        hm.wait_on = lambda host, ids, log, request=None, **kw: (self.events.append(f"on? {ids} {kw.get('force')}"), True)[1]
        self.m.remote_command(["host", "PC", "monitors=off"])
        self.assertIn("start 101", self.events)
        order = [e for e in self.events if e in ("layout", "start 101") or e.startswith("on?")]
        self.assertEqual(order[:3], ["layout", "on? ['DP-2'] True", "start 101"],
                         "the switch-off layout, and the PC says it's on, before its stream")
        self.screens.running = [101, 102, 103, 104]
        self.m.remote_command(["host", "PC", "monitors=on"])
        self.assertIn("remote 101 stop", self.screens.words)

    def test_a_show_waits_for_a_profile_or_start_under_way(self):
        """Hiding and showing hold one lock with a profile's or the desktop's start (#23), so
        neither goes on from what the other left half done."""
        import fcntl
        import threading
        done = []
        with open(self.m.SHOWN_LOCK, "w") as held:
            fcntl.flock(held, fcntl.LOCK_EX)
            t = threading.Thread(target=lambda: (self.m.set_hidden("101", True), done.append(1)))
            t.start()
            t.join(0.5)
            self.assertEqual(done, [], "it waited")
        t.join(5)
        self.assertEqual(done, [1])

    def test_a_drop_goes_only_to_that_panels_pc(self):
        other = pc()
        other.update(name="Other", address="192.0.2.8")
        for k, d in enumerate(other["displays"]):
            d.update(id="o-" + d["id"], screen=111 + k)
        self.m.save_layout({"hosts": [pc(), other]})
        self.m.remote_command(["pc-layout", "104"])
        self.assertEqual([a for _, _, a in self.pc.posted], ["192.0.2.7"])

    def test_a_swap_or_slide_across_two_pcs_sends_to_each_once(self):
        """A swap, a resize's slide or a tilt moves several panels at once: ft-screens names every
        PC display panel it moved (`remote pc-layout N...`), and each of their PCs gets one layout."""
        other = pc()
        other.update(name="Other", address="192.0.2.8")
        for k, d in enumerate(other["displays"]):
            across, up, metres = PLACES[d["id"]]   # (placed: where the layout file keeps them)
            a = math.radians(across)
            d.update(id="o-" + d["id"], screen=111 + k, pos=[2 * math.sin(a), up, -2 * math.cos(a)], face=[-across, 0.0],
                     roll=0.0, metres=metres)
        self.m.save_layout({"hosts": [pc(), other]})
        self.m.remote_command(["pc-layout", "103", "104", "112"])   # two of PC's panels, one of Other's
        self.assertEqual(sorted(a for _, _, a in self.pc.posted), ["192.0.2.7", "192.0.2.8"])

    def test_sends_are_one_at_a_time_and_numbered(self):
        """Each send holds the PC layout lock for its POST, and a later one has a larger seq."""
        import fcntl
        held = []

        def try_lock():
            with open(self.m.PC_LAYOUT_LOCK, "a") as f:
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    held.append(False)
                except BlockingIOError:
                    held.append(True)
        self.pc.during_post = try_lock
        self.m.remote_command(["pc-layout"])
        self.m.remote_command(["pc-layout"])
        self.assertEqual(held, [True, True])
        seqs = [body["seq"] for _, body, _ in self.pc.posted]
        self.assertLess(seqs[0], seqs[1])

    def test_the_headset_back_on_sends_it_before_the_streams_start_and_again_once_placed(self):
        """Spec #15: the layout goes when the headset goes on, before the streams start, from the panels'
        saved places (the PC keeps it for the connect they make); once they're placed it goes again, a
        correction for any panel placed anew."""
        ra = sys.modules.get("ft_remoteaway") or importlib.import_module("ft_remoteaway")
        self.addCleanup(setattr, ra, "LOCK", ra.LOCK)
        ra.LOCK = str(pathlib.Path(self.tmp.name) / "away.lock")
        self.screens.gets = False   # the streams just started: their places from the layout file
        layout = self.m.load_layout()
        for d in layout["hosts"][0]["displays"]:
            across, up, metres = PLACES[d["id"]]
            a = math.radians(across)
            d.update(pos=[2 * math.sin(a), up, -2 * math.cos(a)], face=[-across, 0.0], roll=0.0, metres=metres)
        self.m.save_layout(layout)
        self.m.remote_command(["away", "off"])
        self.assertEqual(self.events, ["plans", "layout"] + [f"start {n}" for n in (101, 102, 103, 104)] + ["placed", "layout"])
        self.assertEqual(self.sent(), [unnumbered(USERS), unnumbered(USERS)])
        seqs = [body["seq"] for _, body, _ in self.pc.posted]
        self.assertLess(seqs[0], seqs[1], "the correction is the newer one")
        self.assertEqual([t for _, t in self.pc.asked], [ra.WAKE_ASK_S, ft_pclayout.ASK_S],
                         "Opus N1: before the streams, a PC asleep holds every PC's streams up 1 s at most")
        self.assertLessEqual(ra.WAKE_ASK_S, 1.0)

    def test_the_headset_back_on_doesnt_wait_on_a_busy_pc_before_the_streams(self):
        """Astra K5: the send before the streams waits WAKE_POST_S at most for each PC's POST and doesn't ask
        a busy one again (so one stalling PC holds no PC's streams up); the send after they're placed is a
        whole one, which asks a busy PC once more."""
        ra = sys.modules.get("ft_remoteaway") or importlib.import_module("ft_remoteaway")
        self.addCleanup(setattr, ra, "LOCK", ra.LOCK)
        ra.LOCK = str(pathlib.Path(self.tmp.name) / "away.lock")
        self.addCleanup(setattr, ft_pclayout, "BUSY_RETRY_S", ft_pclayout.BUSY_RETRY_S)
        ft_pclayout.BUSY_RETRY_S = 0.0
        self.pc.busy = 2   # the one before the streams, and the first try after
        self.m.remote_command(["away", "off"])
        self.assertEqual(self.events, ["plans", "busy"] + [f"start {n}" for n in (101, 102, 103, 104)] + ["placed", "busy", "layout"])
        self.assertEqual(self.pc.post_timeouts, [ra.WAKE_POST_S, ft_pclayout.POST_TIMEOUT_S, ft_pclayout.POST_TIMEOUT_S])
        self.assertLessEqual(ra.WAKE_POST_S, 5.0)

    def test_connect_sends_it_once_the_panel_is_placed(self):
        """The Samsung's panel connected: it has no place until it's placed, so the layout goes
        after that, with it in, never with its monitor off."""
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"][0]["off"] = True
        self.m.save_layout(layout)
        self.screens.placed = {102, 103, 104}
        self.m.remote_command(["connect", "pc-dp2"])
        self.assertEqual(self.events, ["plans", "start 101", "placed", "layout"])
        self.assertEqual(self.sent(), [unnumbered(USERS)])

    def test_a_profile_or_desktop_start_sends_it_after_placing(self):
        self.m.start_remotes_now(self.m.load_layout(), None)
        self.assertEqual(self.events[-2:], ["placed", "layout"])
        self.assertEqual(self.sent(), [unnumbered(USERS)])

    def test_the_switch_sends_it(self):
        self.addCleanup(setattr, hm, "sync", hm.sync)
        self.addCleanup(setattr, hm, "release", hm.release)
        hm.sync = lambda host, log, request=None: None
        hm.release = lambda host, log, request=None: True
        self.m.remote_command(["host", "PC", "monitors=off"])
        self.assertEqual(self.sent()[-1]["real_monitors"], False)
        self.m.remote_command(["host", "PC", "monitors=on"])
        self.assertEqual(self.sent()[-1], unnumbered(USERS))

    def test_turning_the_switch_off_with_only_real_monitors_sends_it(self):
        self.addCleanup(setattr, hm, "release", hm.release)
        hm.release = lambda host, log, request=None: True
        layout = self.m.load_layout()
        layout["hosts"][0]["displays"] = layout["hosts"][0]["displays"][:2]
        self.m.save_layout(layout)
        self.m.remote_command(["host", "PC", "monitors=off"])
        self.assertEqual(self.sent(), [{"real_monitors": False, "virtual": {}, "anchor": DESK_ANCHOR}])

    def test_a_pc_that_doesnt_answer_holds_up_nothing(self):
        ft_hostapi.request = lambda *a, **kw: (0, None)   # no token, or no answer
        self.m.remote_command(["pc-layout"])
        self.assertEqual(self.events, [])
        self.assertEqual(self.said, [])

    def rows(self, display_id):
        f = get_reply(display_id).split()[1:13]
        c, x, y, z = f[0:3], f[3:6], f[6:9], f[9:12]
        return [x[0], y[0], z[0], c[0], x[1], y[1], z[1], c[1], x[2], y[2], z[2], c[2]]

    def test_the_glow_is_asked_of_the_pc_for_a_dragged_pc_panel(self):
        """ft-screens asks `remote pc-spot` as it asks kde-spot for a desktop screen, and gets the
        answer in kde-spot's words: the S90D (102) under the virtual monitor (104) at its centre.
        One drag asks the PC once, within ft-screens' 1.5 s before it asks again."""
        asked = []
        ask = self.screens.ask
        self.screens.ask = lambda text, timeout=10.0: asked.append(text) or ask(text, timeout)
        self.m.remote_command(["pc-spot", "104", *self.rows("pc-v2"), "gen", "7"])
        self.assertEqual(asked[-1], "kdespot 104 102 above centre gen 7")
        self.m.remote_command(["pc-spot", "104", *self.rows("pc-v2"), "102", "above", "right", "gen", "8"])
        self.assertEqual(asked[-1], "kdespot 104 102 above right gen 8")
        self.assertEqual(len(self.pc.asked), 1, "the drag's second question reuses the PC's answer")
        self.assertLess(self.pc.asked[0][1], 1.5)

    def test_the_glow_shows_nothing_rather_than_fail(self):
        asked = []
        ask = self.screens.ask
        self.screens.ask = lambda text, timeout=10.0: asked.append(text) or ask(text, timeout)
        self.pc.reply = dict(answer(), backend="hyprland")
        self.m.remote_command(["pc-spot", "104", *self.rows("pc-v2"), "gen", "3"])
        self.assertEqual(asked[-1], "kdespot 104 none gen 3", "not a KDE PC")
        self.pc.reply = answer()
        self.m.PC_SPOT_CACHE = str(pathlib.Path(self.tmp.name) / "fresh.json")
        with mock.patch.object(ft_pclayout, "kde_spot", side_effect=KeyError("x")):
            self.m.remote_command(["pc-spot", "104", *self.rows("pc-v2"), "gen", "4"])
        self.assertEqual(asked[-1], "kdespot 104 none gen 4")


if __name__ == "__main__":
    unittest.main()
