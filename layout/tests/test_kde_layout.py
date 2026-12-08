"""The KDE layout rule (layout/kde_layout.py; issue #5, "The rule from VR placement to KDE layout"):
every case decided there, on made-up panels round an eye at the origin, and the Frame's own desktop
laid out by it (ft_layout.apply_scales, with ft-screens and kscreen-doctor faked).

  python3 layout/tests/test_kde_layout.py
"""
import importlib.util
import math
import pathlib
import random
import sys
import tempfile
import unittest
from unittest.mock import patch

HERE = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE))
import kde_layout  # noqa: E402

EYE = (0.0, 1.2, 0.0)


def panel(across, height, w, h, d=2.0, hand="none"):
    """ft-screens' "get" for a flat panel facing the eye: its centre `across` degrees right of
    straight ahead (-Z), `height` metres above the eye, `d` metres away, w x h metres."""
    a = math.radians(across)
    return {"center": (EYE[0] + d * math.sin(a), EYE[1] + height, EYE[2] - d * math.cos(a)),
            "x": (math.cos(a), 0.0, math.sin(a)), "y": (0.0, 1.0, 0.0), "z": (-math.sin(a), 0.0, math.cos(a)),
            "metres": w, "height": h, "curve": 0.0, "hand": hand}


def span(w, d=2.0):
    """A panel's width across the wall, in degrees."""
    return 2 * math.degrees(math.atan(w / 2 / d))


def monitor(name, size, p, hidden=False):
    return {"name": name, "size": size, "panel": p, "hidden": hidden}


def rects(result, monitors):
    sizes = {m["name"]: m["size"] for m in monitors}
    return {n: (x, y, *sizes[n]) for n, (x, y) in result["positions"].items()}


def touching(a, b):
    """Sharing a stretch of edge (not only a corner), as KWin's direction moves need."""
    ax, ay, aw, ah = a
    bx, by, bw, bh = b
    across = min(ax + aw, bx + bw) - max(ax, bx)
    up = min(ay + ah, by + bh) - max(ay, by)
    return (across > 0 and (ay + ah == by or by + bh == ay)) or (up > 0 and (ax + aw == bx or bx + bw == ax))


def problems(result, monitors):
    """What's wrong with a layout: two monitors overlapping, a gap (a monitor not touching the
    rest), the top left not at 0,0, a shown monitor other than the primary without a snap, or a
    snap the rects don't show: one above (below) must share a stretch of its neighbour's top
    (bottom) edge, its row (it and those beside it, and beside them) aligned at the snap point;
    one beside must share a stretch of its neighbour's side edge, at the snap point."""
    r = rects(result, monitors)
    names = sorted(r)
    out = []
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            ra, rb = r[a], r[b]
            if ra[0] < rb[0] + rb[2] and rb[0] < ra[0] + ra[2] and ra[1] < rb[1] + rb[3] and rb[1] < ra[1] + ra[3]:
                out.append(f"{a} overlaps {b}")
    if not names:
        return out
    seen, todo = {names[0]}, [names[0]]
    while todo:
        a = todo.pop()
        for b in names:
            if b not in seen and touching(r[a], r[b]):
                seen.add(b)
                todo.append(b)
    if seen != set(names):
        out.append(f"a gap: {sorted(set(names) - seen)} apart")
    if (min(v[0] for v in r.values()), min(v[1] for v in r.values())) != (0, 0):
        out.append("top left not at 0,0")
    snaps = result["snaps"]
    if set(snaps) != set(names) - {result["primary"]}:
        out.append(f"snaps for {sorted(snaps)}, shown {names}, primary {result['primary']}")
    for n, (rel, to, point) in snaps.items():
        if n not in r or to not in r:
            out.append(f"{n} snapped to {to}, not shown")
            continue
        (ax, ay, aw, ah), (bx, by, bw, bh) = r[n], r[to]
        if rel == "beside":
            if not ((ax + aw == bx or bx + bw == ax) and min(ay + ah, by + bh) - max(ay, by) > 0):
                out.append(f"{n} not sharing a side edge with {to}")
            if ay != {"top": by, "centre": by + (bh - ah) // 2, "bottom": by + bh - ah}[point]:
                out.append(f"{n} not at {to}'s {point}")
            continue
        if not ((ay + ah == by if rel == "above" else ay == by + bh) and min(ax + aw, bx + bw) - max(ax, bx) > 0):
            out.append(f"{n} not sharing {to}'s {'top' if rel == 'above' else 'bottom'} edge")
        row, grew = {n}, True
        while grew:
            more = {m for m, (rl, t, _) in snaps.items() if rl == "beside" and t in row and m not in row}
            more |= {snaps[m][1] for m in row if m != n and snaps[m][0] == "beside"} - row
            grew = bool(more)
            row |= more
        x0, x1 = min(r[m][0] for m in row), max(r[m][0] + r[m][2] for m in row)
        if x0 != {"left": bx, "centre": bx + (bw - (x1 - x0)) // 2, "right": bx + bw - (x1 - x0)}[point]:
            out.append(f"{n}'s row not at {to}'s {point}")
    return out


class Layouts(unittest.TestCase):
    def check(self, result, monitors):
        """problems(): none."""
        self.assertEqual(problems(result, monitors), [], f"{rects(result, monitors)} {result['snaps']}")
        return rects(result, monitors)

    def arrange(self, monitors, centre, snaps=None):
        result = kde_layout.arrange(monitors, EYE, centre, snaps)
        return result, self.check(result, monitors)


class PcSetup(Layouts):
    """The user's PC (issue #15's measurements): DP-2 1920x1080 at scale 1 and HDMI-A-1 3072x1728
    logical, the primary, as real monitors; two virtual monitors of 2259x1271 logical (3840x2160 at
    1.7). Three in a row and one above the middle."""

    def monitors(self, above_height=0.95, above_across=0.0, right_d=2.0):
        return [monitor("DP-2", (1920, 1080), panel(-37.5, 0.0, 0.96, 0.54)),
                monitor("HDMI-A-1", (3072, 1728), panel(0.0, 0.0, 1.536, 0.864)),
                monitor("Virtual-1", (2259, 1271), panel(36.0, 0.0, 1.13, 0.636, d=right_d)),
                monitor("Virtual-2", (2259, 1271), panel(above_across, above_height, 1.13, 0.636))]

    def test_three_in_a_row_and_one_above_the_middle(self):
        result, r = self.arrange(self.monitors(), "HDMI-A-1")
        # The row centred on each other (centres level in VR); the one above centred on the middle.
        self.assertEqual(result["positions"], {"DP-2": (0, 1595), "HDMI-A-1": (1920, 1271),
                                               "Virtual-1": (4992, 1499), "Virtual-2": (2326, 0)})
        self.assertEqual(result["primary"], "HDMI-A-1")
        self.assertEqual(result["off"], [])
        self.assertEqual(result["snaps"]["Virtual-2"], ("above", "HDMI-A-1", "centre"))
        self.assertEqual(result["snaps"]["DP-2"], ("beside", "HDMI-A-1", "centre"))
        # KWin's Up from the middle reaches it: it overlaps the middle across, sitting on its top.
        v2, mid = r["Virtual-2"], r["HDMI-A-1"]
        self.assertEqual(v2[1] + v2[3], mid[1])
        self.assertGreater(min(v2[0] + v2[2], mid[0] + mid[2]) - max(v2[0], mid[0]), 0)

    def test_six_metres_up_is_still_on_the_middle(self):
        result, _ = self.arrange(self.monitors(above_height=6.0), "HDMI-A-1")
        self.assertEqual(result["positions"]["Virtual-2"], (2326, 0))

    def test_distance_and_gaps_are_ignored(self):
        """A panel 5 m away with a gap before it still touches its neighbour."""
        result, r = self.arrange(self.monitors(right_d=5.0), "HDMI-A-1")
        self.assertEqual(r["Virtual-1"][0], r["HDMI-A-1"][0] + 3072)

    def test_virtual_monitors_take_their_logical_size(self):
        """The next monitor starts at the logical edge: 2259 on, not 3840 (no 1581 gap)."""
        ms = self.monitors()
        ms.append(monitor("Virtual-3", (2259, 1271), panel(70.0, 0.0, 1.13, 0.636)))
        _, r = self.arrange(ms, "HDMI-A-1")
        self.assertEqual(r["Virtual-3"][0] - r["Virtual-1"][0], 2259)

    def test_real_monitor_without_a_panel_is_off(self):
        ms = self.monitors()
        ms[0]["panel"] = None
        result, r = self.arrange(ms, "HDMI-A-1")
        self.assertEqual(result["off"], ["DP-2"])
        self.assertNotIn("DP-2", r)
        self.assertEqual(r["HDMI-A-1"][0], 0)


class Rows(Layouts):
    """Rows by vertical overlap, an eighth of the shorter panel's height each way."""

    def pair(self, overlap):
        """M straight ahead, 1 m tall; R beside it, as tall, overlapping its height by `overlap`."""
        return [monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 1.0)),
                monitor("R", (1920, 1080), panel(span(1.6) / 2 + span(1.6) / 2 + 1, 1.0 - overlap, 1.6, 1.0))]

    def test_overlapping_an_eighth_or_more_is_the_same_row(self):
        result, r = self.arrange(self.pair(0.2), "M")
        self.assertEqual(result["snaps"]["R"][:2], ("beside", "M"))
        self.assertEqual(r["R"][:2], (1920, 0))

    def test_under_an_eighth_is_above_past_the_end(self):
        """In the dead zone it's above, and past the end of the row: flush with the end monitor's
        outer edge, fully above it."""
        result, r = self.arrange(self.pair(0.1), "M")
        self.assertEqual(result["snaps"]["R"], ("above", "M", "right"))
        self.assertEqual(r["R"][:2], (0, 0))
        self.assertEqual(r["M"][:2], (0, 1080))

    def test_side_snap_points(self):
        """Beside: the neighbour's top edge, centre or bottom edge, whichever is nearest in VR."""
        for height, point, y in ((0.2, "top", 0), (0.0, "centre", 270), (-0.2, "bottom", 540)):
            with self.subTest(point):   # (M 0.9 m tall round 0, R 0.45 m: top-aligned at 0.225)
                ms = [monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
                      monitor("R", (1920, 540), panel(span(1.6) + 2, height, 1.6, 0.45))]
                result, r = self.arrange(ms, "M")
                self.assertEqual(result["snaps"]["R"], ("beside", "M", point))
                self.assertEqual(r["R"][1] - r["M"][1], y)

    def test_a_given_snap_point_wins(self):
        ms = [monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("R", (1920, 540), panel(span(1.6) + 2, 0.0, 1.6, 0.45))]
        result, r = self.arrange(ms, "M", snaps={"R": "bottom"})
        self.assertEqual(result["snaps"]["R"], ("beside", "M", "bottom"))
        self.assertEqual(r["R"][1] - r["M"][1], 540)

    def test_gaps_in_a_row_close(self):
        ms = [monitor("L", (1920, 1080), panel(-60.0, 0.0, 1.6, 0.9)),
              monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("R", (2560, 1440), panel(80.0, 0.0, 1.6, 0.9, d=4.0))]
        result, r = self.arrange(ms, "M")
        self.assertEqual([r[n][0] for n in "LMR"], [0, 1920, 3840])

    def test_a_long_row_chains_out_from_the_centre(self):
        """Each panel joins the row by the one before it, not by the centre panel: a sagging row."""
        ms = [monitor(f"S{k}", (1920, 1080), panel(k * 45.0, -0.3 * k, 1.6, 0.9)) for k in range(4)]
        result, r = self.arrange(ms, "S0")
        self.assertEqual([r[f"S{k}"][0] for k in range(4)], [0, 1920, 3840, 5760])
        self.assertEqual(result["snaps"]["S3"], ("beside", "S2", "centre"))


class AboveAndBelow(Layouts):
    """L, M and R in a row, 1.6 m wide each with a 0.1 m gap; a panel P above or below."""

    W = span(1.6)

    def row(self, p, size=(1920, 1080)):
        step = self.W + span(0.1)
        return [monitor("L", (1920, 1080), panel(-step, 0.0, 1.6, 0.9)),
                monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
                monitor("R", (1920, 1080), panel(step, 0.0, 1.6, 0.9)),
                monitor("P", size, p)]

    def at(self, left_edge, w=1.2, height=1.0, size=(1440, 810)):
        """P with its left edge `left_edge` degrees right of M's left edge."""
        a = -self.W / 2 + left_edge + span(w) / 2
        return self.row(panel(a, height, w, 0.675), size)

    def test_nearest_of_left_edge_centre_and_right_edge(self):
        for left_edge, point, x in ((0.5, "left", 1920), (self.W / 2 - span(1.2) / 2, "centre", 1920 + 240),
                                    (self.W - span(1.2) - 0.5, "right", 1920 + 480)):
            with self.subTest(point):
                result, r = self.arrange(self.at(left_edge), "M")
                self.assertEqual(result["snaps"]["P"], ("above", "M", point))
                self.assertEqual(r["P"][:2], (x, 0))
                self.assertEqual(r["M"][1], 810)

    def test_overlapping_two_goes_on_the_one_overlapped_more_in_their_shared_corner(self):
        """A wide P (2.4 m) over L and M. Where it overlaps M more, it goes above M, flush with M's
        left edge (L and M's corner), though M's right edge is nearer; where it overlaps L more,
        above L, flush with L's right edge, though L's left edge is nearer."""
        wide = span(2.4)
        for left, on, point in ((-20.0, "M", "left"), (-span(0.1) - wide + 17.0, "L", "right")):
            with self.subTest(on):
                p = panel(-self.W / 2 + left + wide / 2, 1.5, 2.4, 1.35)
                result, r = self.arrange(self.row(p, (2880, 1620)), "M")
                self.assertEqual(result["snaps"]["P"], ("above", on, point))
                edge = r["M"][0] if on == "M" else r["L"][0] + 1920
                self.assertEqual(r["P"][0] if on == "M" else r["P"][0] + 2880, edge)

    def test_the_shared_corner_below(self):
        """Below too: a wide P under L and M, more under M, goes under M flush with its left edge."""
        wide = span(2.4)
        p = panel(-self.W / 2 - 20.0 + wide / 2, -1.5, 2.4, 1.35)
        result, r = self.arrange(self.row(p, (2880, 1620)), "M")
        self.assertEqual(result["snaps"]["P"], ("below", "M", "left"))
        self.assertEqual(r["P"][:2], (r["M"][0], r["M"][1] + 1080))

    def test_under_an_eighth_of_the_narrower_width_does_not_count(self):
        """A wide P (2 m) mostly over R and over M by 4 degrees, under an eighth of R's width: M's
        sliver doesn't count, so P is on R alone, at R's nearest snap point (its centre), not
        pushed into M and R's corner as it would be over both."""
        left = self.W - 4.0
        result, r = self.arrange(self.row(panel(-self.W / 2 + left + span(2.0) / 2, 1.0, 2.0, 1.125), (2400, 1350)), "M")
        self.assertEqual(result["snaps"]["P"], ("above", "R", "centre"))
        self.assertEqual(r["P"][0], r["R"][0] - 240)

    def test_past_the_end_goes_flush_with_the_outer_edge(self):
        step = self.W + span(0.1)
        for across, end, point in ((2 * step, "R", "right"), (-2 * step, "L", "left")):
            with self.subTest(across):
                result, r = self.arrange(self.row(panel(across, 1.0, 1.2, 0.675), (1440, 810)), "M")
                self.assertEqual(result["snaps"]["P"], ("above", end, point))
                t = r[end]
                self.assertEqual(r["P"][0] + (1440 if point == "right" else 0), t[0] + (1920 if point == "right" else 0))
                self.assertEqual(r["P"][1] + 810, t[1])

    def test_a_sliver_over_the_end_monitor_is_past_the_end(self):
        """A wide P over R's outer edge by 4 degrees (under an eighth of R's width) is past the end:
        flush with R's outer edge, fully above it, though R's left edge would be its nearest."""
        right_edge = self.W / 2 + span(0.1) + self.W   # R's outer edge, from straight ahead
        result, r = self.arrange(self.row(panel(right_edge - 4.0 + span(2.4) / 2, 1.5, 2.4, 1.35), (2880, 1620)), "M")
        self.assertEqual(result["snaps"]["P"], ("above", "R", "right"))
        self.assertEqual(r["P"][0] + 2880, r["R"][0] + 1920)
        self.assertEqual(r["P"][1] + 1620, r["R"][1])

    def test_below_mirrors_above(self):
        result, r = self.arrange(self.at(self.W / 2 - span(1.2) / 2, height=-1.0), "M")
        self.assertEqual(result["snaps"]["P"], ("below", "M", "centre"))
        self.assertEqual(r["P"][:2], (1920 + 240, 1080))

    def test_several_on_one_monitor_are_a_row_that_snaps_as_one(self):
        """Two small panels over M side by side: a row of their own, centred on M as one (each on
        its own would go to M's left and right edges)."""
        ms = self.row(None)[:3]
        ms += [monitor("P", (720, 405), panel(-span(0.5) / 2 - 0.5, 1.0, 0.5, 0.28)),
               monitor("Q", (720, 405), panel(span(0.5) / 2 + 0.5, 1.0, 0.5, 0.28))]
        result, r = self.arrange(ms, "M")
        self.assertEqual(r["P"][:2], (1920 + 240, 0))
        self.assertEqual(r["Q"][:2], (1920 + 960, 0))
        self.assertEqual(result["snaps"]["P"], ("above", "M", "centre"))
        self.assertEqual(result["snaps"]["Q"], ("beside", "P", "bottom"))   # (standing level on M)

    def test_a_row_further_up_stands_on_the_one_before(self):
        ms = self.at(self.W / 2 - span(1.2) / 2)
        ms.append(monitor("T", (1440, 810), panel(0.0, 2.0, 1.2, 0.675)))
        result, r = self.arrange(ms, "M")
        self.assertEqual(result["snaps"]["T"], ("above", "P", "centre"))
        self.assertEqual(r["T"][1] + 810, r["P"][1])

    def test_a_given_snap_point_wins(self):
        result, r = self.arrange(self.at(0.5), "M", snaps={"P": "right"})
        self.assertEqual(result["snaps"]["P"], ("above", "M", "right"))
        self.assertEqual(r["P"][0], 1920 + 480)


class MixedHeights(Layouts):
    """A row on one monitor with panels of different heights stands level on it: the one over the
    monitor sits flush on it, and its taller neighbour doesn't hang below it."""

    def group(self, up):
        sign = 1 if up else -1
        return [monitor("C", (1920, 1080), panel(0.0, 0.0, 0.96, 0.54)),
                monitor("A", (1920, 1080), panel(0.0, sign * 1.2, 0.96, 0.54)),
                monitor("B", (3072, 1728), panel(45.0, sign * 1.038, 1.536, 0.864))]   # (A's outer edge level)

    def test_above(self):
        result, r = self.arrange(self.group(up=True), "C")
        self.assertEqual(result["snaps"]["A"][:2], ("above", "C"))
        self.assertEqual(r["A"][1] + 1080, r["C"][1])   # flush on C
        self.assertEqual(r["A"][0], r["C"][0])

    def test_below(self):
        result, r = self.arrange(self.group(up=False), "C")
        self.assertEqual(result["snaps"]["A"][:2], ("below", "C"))
        self.assertEqual(r["A"][1], r["C"][1] + 1080)
        self.assertEqual(r["A"][0], r["C"][0])

    def test_a_row_past_its_monitors_edge_stands_level(self):
        """Over C, A (tall) and B side by side, the row at C's right edge: B is over C, A past C's
        left edge over L. The row stands level on C, so A, as tall as it is, sits on L's top (as
        high as C's), not hanging into it; B is the one reported on C."""
        ms = [monitor("L", (1920, 1080), panel(-45.0, 0.0, 1.6, 0.9)),
              monitor("C", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("A", (3072, 1728), panel(-8.0, 1.16, 0.5, 0.28)),
              monitor("B", (1920, 1080), panel(12.0, 1.13, 0.6, 0.34))]
        result, r = self.arrange(ms, "C")
        self.assertEqual(result["snaps"]["B"], ("above", "C", "right"))
        self.assertEqual(result["snaps"]["A"], ("beside", "B", "bottom"))
        self.assertEqual(r["A"][1] + 1728, r["L"][1])
        self.assertEqual(r["B"][0], r["C"][0])


class JoinedThroughTheMiddle(Layouts):
    """A overlaps B's height, B overlaps C's, A doesn't overlap C's: one row all the same."""

    def test_the_centre_row(self):
        ms = [monitor("A", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("B", (1920, 1080), panel(45.0, 0.6, 1.6, 0.9)),
              monitor("C", (1920, 1080), panel(90.0, 1.2, 1.6, 0.9))]
        result, r = self.arrange(ms, "A")
        self.assertEqual(result["snaps"]["C"][:2], ("beside", "B"))
        self.assertEqual([r[n][0] for n in "ABC"], [0, 1920, 3840])

    def test_a_row_above(self):
        """P, Q and T over L, M and R, stepping up so that P and T don't overlap: still one row,
        each on the monitor under it, not T stacked on Q."""
        step = span(1.6) + span(0.1)
        ms = [monitor(n, (1920, 1080), panel(a, 0.0, 1.6, 0.9)) for n, a in (("L", -step), ("M", 0.0), ("R", step))]
        ms += [monitor(n, (1440, 810), panel(a, height, 1.2, 0.6))
               for n, a, height in (("P", -step, 1.0), ("Q", 0.0, 1.4), ("T", step, 1.8))]
        result, r = self.arrange(ms, "M")
        self.assertEqual({n: result["snaps"][n][:2] for n in "PQT"},
                         {"P": ("above", "L"), "Q": ("above", "M"), "T": ("above", "R")})


class RowsAndEnds(Layouts):
    """Rows by overlap, a panel past an end, and a row moved out of the way."""

    def test_a_row_is_every_panel_overlapping_any_in_it(self):
        """Side panels each overlapping the centre panel's height by 0.3 m are in its row, though
        they don't overlap each other's: not the far one stacked on the near one."""
        ms = [monitor("C", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("R", (1920, 1080), panel(45.0, -0.6, 1.6, 0.9)),
              monitor("RR", (1920, 1080), panel(90.0, 0.6, 1.6, 0.9))]
        result, r = self.arrange(ms, "C")
        self.assertEqual([r[n][0] for n in ("C", "R", "RR")], [0, 1920, 3840])
        self.assertEqual(result["snaps"]["RR"][0], "beside")

    def test_past_the_end_keeps_its_place(self):
        """P past the right end goes flush with R's outer edge, fully above it, though a wide W
        centred on M would cover R's top: W moves instead, still on M."""
        ms = [monitor("M", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("R", (960, 540), panel(span(1.6) / 2 + 1 + span(0.8) / 2, 0.0, 0.8, 0.45)),
              monitor("W", (3840, 1080), panel(0.0, 1.0, 1.0, 0.3)),
              monitor("P", (960, 540), panel(span(1.6) / 2 + span(0.8) + 2 + span(0.8) / 2, 1.0, 0.8, 0.45))]
        result, r = self.arrange(ms, "M")
        self.assertEqual(result["snaps"]["P"], ("above", "R", "right"))
        self.assertEqual(r["P"][:2], (r["R"][0], r["R"][1] - 540))
        self.assertEqual(result["snaps"]["W"][:2], ("above", "M"))

    def test_a_row_moved_out_of_the_way_still_touches(self):
        """A short S centred on C reaches past R; Y (short) and X (tall) past R's end, tops level,
        can't stand on R: wherever they go, Y and X touch the rest."""
        ms = [monitor("C", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9)),
              monitor("R", (960, 540), panel(span(1.6) / 2 + 1 + span(0.8) / 2, 0.0, 0.8, 0.45)),
              monitor("S", (7680, 400), panel(0.0, 1.0, 1.0, 0.2)),
              monitor("Y", (1920, 400), panel(50.0, 1.05, 0.3, 0.1)),
              monitor("X", (1920, 2000), panel(60.0, 0.9, 0.3, 0.4))]
        self.arrange(ms, "C")


class StableRows(Layouts):
    """Rows that don't depend on the monitors' order, and panels past an end beside ones over a gap."""

    def test_the_row_does_not_depend_on_the_order_of_the_monitors(self):
        """B level with a tall C and A over B, both overlapping C's height: B is in C's row and A
        above B, whichever comes first in the list."""
        ms = [monitor("C", (1920, 2160), panel(0.0, 0.0, 1.6, 1.8)),
              monitor("A", (1920, 1080), panel(45.0, 0.7, 1.6, 0.6)),
              monitor("B", (1920, 1080), panel(45.0, 0.0, 1.6, 0.6))]
        for order in (ms, [ms[0], ms[2], ms[1]]):
            with self.subTest([m["name"] for m in order]):
                result, r = self.arrange(order, "C")
                self.assertEqual(result["snaps"]["B"][:2], ("beside", "C"))
                self.assertEqual(result["snaps"]["A"][:2], ("above", "B"))

    def test_past_the_end_before_a_panel_over_a_gap(self):
        """G over the gap between L and M (overlapping neither by an eighth, M more), very wide in
        KDE; P past R's outer end. P keeps R's outer edge, fully above R, and G takes the place
        left on M (its centre), not P's edge, which sent P above L."""
        ms = [monitor(n, (1920, 1080), panel(a, 0.0, 1.2, 0.675)) for n, a in (("L", -45.0), ("M", 0.0), ("R", 45.0))]
        ms += [monitor("G", (4800, 810), panel(-22.3, 1.0, 0.5, 0.28)),
               monitor("P", (480, 270), panel(80.0, 1.0, 0.8, 0.45))]
        result, r = self.arrange(ms, "M")
        self.assertEqual(result["snaps"]["P"], ("above", "R", "right"))
        self.assertEqual(r["P"][0] + 480, r["R"][0] + 1920)
        self.assertEqual(result["snaps"]["G"], ("above", "M", "centre"))


def random_layout(rng, sizes, free_metres=False):
    """2 to 7 random panels round you of `sizes`, some hidden: as big in VR as their pixels, or
    (free_metres) any size, as a virtual monitor can be."""
    ms = []
    for k in range(rng.randint(2, 7)):
        w, h = rng.choice(sizes)
        mw = rng.uniform(0.3, 3.0) if free_metres else w / 2000
        ms.append(monitor(f"M{k}", (w, h), panel(rng.uniform(-170, 170), rng.uniform(-1.5, 1.5), mw, mw * h / w,
                                                 d=rng.uniform(1.5, 3)), hidden=rng.random() < 0.1))
    return ms


class PastTheEnd(Layouts):
    """A row with a panel past an end, a row of panels over a gap, and the monitors off in a stable order."""

    def test_a_row_with_a_panel_past_the_end_snaps_to_the_outer_edge(self):
        """G over the gap before R and P past R's end, both on R: their row goes flush with R's
        outer edge (not R's left edge, which left P 960 short of it)."""
        ms = [monitor("M", (1920, 1080), panel(0.0, 0.0, 1.2, 0.675)),
              monitor("R", (1920, 1080), panel(45.0, 0.0, 1.2, 0.675)),
              monitor("G", (480, 270), panel(24.0, 1.0, 0.3, 0.17)),
              monitor("P", (480, 270), panel(79.0, 1.0, 0.8, 0.45))]
        result, r = self.arrange(ms, "M")
        self.assertEqual(result["snaps"]["G"], ("above", "R", "right"))
        self.assertEqual(result["snaps"]["P"], ("beside", "G", "bottom"))
        self.assertEqual(r["P"][0] + 480, r["R"][0] + 1920)

    def test_a_row_of_gap_panels_waits_for_one_over_a_monitor(self):
        """A and B in the gaps either side of M, both on M, wide in KDE; Q right over R: Q keeps
        R's centre, and A and B's row takes the place left on M."""
        ms = [monitor(n, (1920, 1080), panel(a, 0.0, 1.2, 0.675)) for n, a in (("L", -45.0), ("M", 0.0), ("R", 45.0))]
        ms += [monitor("A", (1920, 540), panel(-21.5, 1.0, 0.3, 0.17)),
               monitor("B", (1920, 540), panel(21.5, 1.0, 0.3, 0.17)),
               monitor("Q", (1920, 1080), panel(45.0, 1.0, 0.6, 0.34))]
        result, r = self.arrange(ms, "M")
        self.assertEqual(result["snaps"]["Q"], ("above", "R", "centre"))
        self.assertEqual(r["Q"][0], r["R"][0])
        self.assertIn(("above", "M"), {result["snaps"][n][:2] for n in "AB"})   # (their row on M)

    def test_off_in_a_stable_order(self):
        ms = [monitor(n, (1920, 1080), None) for n in ("B", "A")] + [monitor("C", (1920, 1080), panel(0, 0, 1, 0.5))]
        self.assertEqual(kde_layout.arrange(ms, EYE, "C")["off"], ["A", "B"])


class OversizedRows(Layouts):
    """An oversized row past an end claims its place only after the rows past an end that fit and the
    rows right over a monitor (#18)."""

    def test_a_an_oversized_row_does_not_take_a_fitting_ones_edge(self):
        """X past C's left end, 3840 wide (twice C); P past R's right end, 480 wide. P keeps R's
        outer edge, and X takes C's centre, the place left, rather than P stacking a row higher."""
        ms = [monitor("C", (1920, 1080), panel(0.0, 0.0, 1.2, 0.675)),
              monitor("R", (1920, 1080), panel(45.0, 0.0, 1.2, 0.675)),
              monitor("X", (3840, 1080), panel(-50.0, 1.0, 0.6, 0.17)),
              monitor("P", (480, 270), panel(80.0, 1.0, 0.6, 0.34))]
        result, r = self.arrange(ms, "C")
        self.assertEqual(result["snaps"]["P"], ("above", "R", "right"))
        self.assertEqual(r["P"][0] + 480, r["R"][0] + 1920)
        self.assertEqual(result["snaps"]["X"], ("above", "C", "centre"))

    def test_b_an_oversized_row_does_not_displace_one_right_over_a_monitor(self):
        """D right over C; Y past R's right end, 3840 wide (twice R). D keeps C's centre, and Y
        takes R's left edge, the place left."""
        ms = [monitor("C", (1920, 1080), panel(0.0, 0.0, 1.2, 0.675)),
              monitor("R", (1920, 1080), panel(45.0, 0.0, 1.2, 0.675)),
              monitor("D", (1920, 1080), panel(0.0, 1.0, 0.6, 0.34)),
              monitor("Y", (3840, 1080), panel(80.0, 1.0, 0.6, 0.17))]
        result, r = self.arrange(ms, "C")
        self.assertEqual(result["snaps"]["D"], ("above", "C", "centre"))
        self.assertEqual(r["D"][0], r["C"][0])
        self.assertEqual(result["snaps"]["Y"], ("above", "R", "left"))


def row_with_gaps(rng, sizes):
    """A row of 2 to 4 monitors (the centre one, M0, among them) with gaps between them, and 1 to
    4 panels above or below it: over the gaps (overlapping neither neighbour), past either end,
    or over a monitor, so gap panels and past-the-end panels often share a monitor."""
    widths = [rng.uniform(0.6, 1.8) for _ in range(rng.randint(2, 4))]
    edges, x = [], 0.0
    for w in widths:
        edges.append((x, x + span(w)))
        x += span(w) + rng.uniform(4, 25)
    shift = rng.choice([(a + b) / 2 for a, b in edges])   # one of them straight ahead
    order = list(range(len(widths)))
    rng.shuffle(order)   # which one is M0
    ms = []
    ends = {-1: f"M{order[0]}", 1: f"M{order[-1]}"}
    for k, (w, (a, b)) in zip(order, zip(widths, edges)):
        size = rng.choice(sizes)
        ms.append(monitor(f"M{k}", size, panel((a + b) / 2 - shift, 0.0, w, w * size[1] / size[0])))
    for j in range(rng.randint(1, 4)):
        kind = rng.choice(["gap", "past", "over"])
        if kind == "gap" and len(edges) > 1:
            i = rng.randrange(len(edges) - 1)
            lo, hi = edges[i][1], edges[i + 1][0]
            across, w = (lo + hi) / 2 + rng.uniform(-1, 1), min(1.0, (hi - lo) * 0.03)
        elif kind == "past":
            end = rng.choice([-1, 1])
            past = (end, ends[end])
            w = rng.uniform(0.3, 1.2)
            away = rng.uniform(2, 30) + span(w) / 2
            across = edges[-1][1] + away if end > 0 else edges[0][0] - away
        else:
            a, b = rng.choice(edges)
            across, w = rng.uniform(a, b), rng.uniform(0.3, 1.5)
        size = rng.choice(sizes)
        height = rng.choice([1, -1]) * rng.uniform(1.0, 1.6)
        ms.append(monitor(f"P{j}", size, panel(across - shift, height, max(w, 0.05), max(w, 0.05) * size[1] / size[0]),
                          hidden=rng.random() < 0.1))
        ms[-1]["kind"] = kind   # (the test's own notes: what it was put as, and which end it's past)
        if kind == "past":
            ms[-1]["past"] = past
    return ms


SIZES = {"desk": [(1920, 1080), (3072, 1728), (2259, 1271), (1280, 800), (1080, 1920)],
         "wide and narrow": [(7680, 1080), (5120, 1440), (3840, 2160), (600, 1920), (400, 1200), (960, 540)]}


class Property(Layouts):
    def check_both_orders(self, ms, rng):
        """No problems(), and the same result (all of it) with the monitors in another order."""
        result, _ = self.arrange(ms, "M0")
        shuffled = ms[:]
        rng.shuffle(shuffled)
        self.assertEqual(kde_layout.arrange(shuffled, EYE, "M0"), result, "the order of the monitors changed it")
        self.assertEqual(kde_layout.arrange(ms[::-1], EYE, "M0"), result, "the order of the monitors changed it")

    def test_random_layouts(self):
        """Seeded random layouts, desk-like sizes and very wide and narrow ones, as big in VR as
        their pixels or not."""
        for seed, (kind, sizes) in enumerate(SIZES.items()):
            for free in (False, True):
                rng = random.Random(18 + 10 * seed + free)
                for trial in range(600):
                    ms = random_layout(rng, sizes, free)
                    with self.subTest(kind=kind, free=free, trial=trial):
                        self.check_both_orders(ms, rng)

    def test_rows_with_gaps(self):
        """Seeded rows with gaps and panels over the gaps, past the ends and over the monitors. And
        the outer-edge rule: a row with a panel past an end, standing on that end's monitor and no
        wider than it, is flush with its outer edge."""
        checked = 0
        for seed, (kind, sizes) in enumerate(SIZES.items()):
            rng = random.Random(1800 + seed)
            for trial in range(800):
                ms = row_with_gaps(rng, sizes)
                with self.subTest(kind=kind, trial=trial):
                    self.check_both_orders(ms, rng)
                    result = kde_layout.arrange(ms, EYE, "M0")
                    r, snaps = rects(result, ms), result["snaps"]
                    for m in ms:
                        if "past" not in m or m["name"] not in snaps:
                            continue
                        n = self.row_of_anchor(snaps, m["name"])
                        (side, end), (rel, on, _) = m["past"], snaps.get(n, ("beside", None, None))
                        if rel == "beside" or on != end:
                            continue   # (in the centre row, or a row further out)
                        row = {x for x in snaps if self.row_of_anchor(snaps, x) == n} | {n}
                        x0, x1 = min(r[x][0] for x in row), max(r[x][0] + r[x][2] for x in row)
                        if x1 - x0 <= r[end][2]:
                            checked += 1
                            self.assertEqual(x1 if side > 0 else x0, r[end][0] + r[end][2] if side > 0 else r[end][0],
                                             f"{sorted(row)} not at {end}'s outer edge")
        self.assertGreater(checked, 200)   # (the rule was put to the test often enough)

    def test_oversized_rows_displace_nothing(self):
        """A row past an end that's wider than the end monitor claims its place after the rest:
        hiding every such row changes nothing for the rows past an end that fit, or those with a
        panel right over a monitor, in the first row above or below the centre row."""
        checked = 0
        for seed, (kind, sizes) in enumerate(SIZES.items()):
            rng = random.Random(2800 + seed)
            for trial in range(2000):
                ms = row_with_gaps(rng, sizes)
                result = kde_layout.arrange(ms, EYE, "M0")
                rows = self.first_rows(result, ms)
                big = {n for row in rows.values() if row["oversized"] for n in row["members"]}
                if not big:
                    continue
                kept = [dict(m, hidden=True) if m["name"] in big else m for m in ms]
                again = self.first_rows(kde_layout.arrange(kept, EYE, "M0"), kept)
                for anchor, row in rows.items():
                    if row["oversized"] or not row["claims"]:
                        continue
                    with self.subTest(kind=kind, trial=trial, row=sorted(row["members"])):
                        checked += 1
                        self.assertIn(anchor, again)
                        self.assertEqual((again[anchor]["snap"], again[anchor]["offsets"]),
                                         (row["snap"], row["offsets"]))
        self.assertGreater(checked, 200)   # (put to the test often enough)

    def first_rows(self, result, ms):
        """The rows standing on the centre row, by the panel each is reported on: its snap, its
        members, each member's place relative to the monitor it stands on, whether it has a panel
        past an end ("past" in the generator's note) and is wider than that end's monitor
        (oversized), and whether it claims its place first: a fitting row past an end, or one
        with a panel the generator put right over a monitor (and none past an end)."""
        snaps, pos = result["snaps"], result["positions"]
        size = {m["name"]: m["size"] for m in ms}
        note = {m["name"]: m for m in ms}
        centre = {n for n in pos if self.row_of_anchor(snaps, n) == result["primary"]}
        rows = {}
        for n in pos:
            a = self.row_of_anchor(snaps, n)
            if a == result["primary"] or snaps[a][0] == "beside" or snaps[a][1] not in centre:
                continue
            row = rows.setdefault(a, {"snap": snaps[a], "members": set(), "offsets": {}})
            row["members"].add(n)
            on = snaps[a][1]
            row["offsets"][n] = (pos[n][0] - pos[on][0], pos[n][1] - pos[on][1])
        for a, row in rows.items():
            on = row["snap"][1]
            width = sum(size[n][0] for n in row["members"])
            past = [n for n in row["members"] if note[n].get("past", (0, None))[1] == on]
            over = [n for n in row["members"] if note[n].get("kind") == "over"]
            row["oversized"] = bool(past) and width > size[on][0] and not over
            row["claims"] = (bool(past) and width <= size[on][0]) or (bool(over) and not past)
        return rows

    @staticmethod
    def row_of_anchor(snaps, n):
        """The panel n's row stands on its monitor by (following "beside" to one above or below)."""
        seen = set()
        while snaps.get(n, ("",))[0] == "beside" and n not in seen:
            seen.add(n)
            n = snaps[n][1]
        return n


class Seam(Layouts):
    def test_the_seam_is_behind_the_centre_panel_whichever_way_it_faces(self):
        """Turning everything round you (a reset facing another way) changes nothing, and a panel
        just past half a turn to the right of the centre panel is at the left end."""
        base = [("C", 0.0), ("R", 40.0), ("L", -40.0), ("BR", 178.0 - span(1.6) / 2), ("BL", -178.0 + span(1.6) / 2)]
        results = []
        for turn in (0.0, 130.0, -100.0):
            ms = [monitor(n, (1920, 1080), panel(a + turn, 0.0, 1.6, 0.9)) for n, a in base]
            result, r = self.arrange(ms, "C")
            results.append(result["positions"])
            self.assertEqual(sorted(r, key=lambda n: r[n][0]), ["BL", "L", "C", "R", "BR"])
        self.assertEqual(results[0], results[1])
        self.assertEqual(results[0], results[2])


class TheReference(Layouts):
    def test_with_no_centre_panel_the_wall_is_read_from_the_reference(self):
        """Council round 4, K3: no panel of the centre (a PC with only virtual panels here) and a reference
        pose given (Screen 1's): the seam is behind it and the panel nearest it leads, so the list's order
        changes nothing."""
        import itertools
        ms = [monitor(n, (1920, 1080), panel(a, 0.0, 1.6, 0.9)) for n, a in (("A", -150.0), ("B", -30.0), ("C", 90.0))]
        ahead = panel(0.0, 0.0, 1.0, 0.56)
        results = set()
        for order in itertools.permutations(ms):
            result = kde_layout.arrange(list(order), EYE, "X", reference=ahead)
            results.add((tuple(sorted(result["positions"].items())), result["primary"]))
        self.assertEqual(len(results), 1, results)
        (positions, primary), = results
        p = dict(positions)
        self.assertEqual(sorted(p, key=lambda n: p[n][0]), ["A", "B", "C"], "left to right as seen from it")
        self.assertEqual(primary, "B", "the one nearest it leads")


class Hidden(Layouts):
    def row(self, hide):
        return [monitor(n, (1920, 1080), panel(a, 0.0, 1.6, 0.9), hidden=n in hide)
                for n, a in (("L", -45.0), ("C", 0.0), ("R", 45.0))]

    def test_a_hidden_panel_is_off_and_the_row_closes_up(self):
        result, r = self.arrange(self.row({"L"}) + [monitor("X", (1920, 1080), None)], "C")
        self.assertEqual(result["off"], ["L", "X"])
        self.assertEqual(result["positions"], {"C": (0, 0), "R": (1920, 0)})

    def test_hiding_the_centre_panel(self):
        """The nearest shown panel takes its place as the primary, and the sides close in."""
        result, r = self.arrange(self.row({"C"}), "C")
        self.assertEqual(result["off"], ["C"])
        self.assertEqual(result["positions"], {"L": (0, 0), "R": (1920, 0)})
        self.assertIn(result["primary"], ("L", "R"))

    def test_hiding_the_centre_panel_hands_it_to_the_joined_one(self):
        """#23: the joined panel nearest the centre point takes its place, as the primary, even with one
        nearer that isn't joined; none joined, the nearest."""
        ms = [monitor("L", (1920, 1080), panel(-50.0, 0.0, 1.6, 0.9)), monitor("C", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9), hidden=True),
              monitor("R", (1920, 1080), panel(44.0, 0.0, 1.6, 0.9))]
        self.assertEqual(kde_layout.arrange(ms, EYE, "C")["primary"], "R", "nearest")
        joined = kde_layout.arrange(ms, EYE, "C", joins={"L": ("C", "left", "centre")})
        self.assertEqual(joined["primary"], "L")
        self.assertEqual(joined["positions"], {"L": (0, 0), "R": (1920, 0)})
        through = kde_layout.arrange(ms + [monitor("X", (1920, 1080), panel(-95.0, 0.0, 1.6, 0.9))], EYE, "C",
                                     joins={"X": ("C", "left", "centre")})
        self.assertEqual(through["primary"], "X", "joined, if further than one that isn't")
        up = kde_layout.arrange(ms + [monitor("U", (1920, 1080), panel(0.0, 1.0, 1.6, 0.9))], EYE, "C",
                                joins={"L": ("C", "left", "centre"), "U": ("C", "above", "centre")})
        self.assertEqual(up["primary"], "L", "of the centre row first, not the one joined above it (#23)")

    def test_the_stand_in_is_by_centre_to_centre_distance_as_in_vr(self):
        """Astra F5, Opus N3: L (tall, top edges level with C, so its centre lower) joined left of the hidden
        centre panel C, a little nearer across; R (short) joined right, level. Measured centre to centre in
        the room, as VR's StandIn (screens/centrepanel.h) measures, R is nearer: both pick R. The same
        numbers are in screens/tests/centrepanel-test.cpp."""
        ms = [monitor("L", (1920, 2160), panel(-44.0, -0.45, 1.6, 1.8)),
              monitor("C", (1920, 1080), panel(0.0, 0.0, 1.6, 0.9), hidden=True),
              monitor("R", (960, 540), panel(45.0, 0.0, 0.8, 0.45))]
        joins = {"L": ("C", "left", "top"), "R": ("C", "right", "centre")}
        c = ms[1]["panel"]["center"]
        nearest = min(("L", "R"), key=lambda n: math.dist(next(m for m in ms if m["name"] == n)["panel"]["center"], c))
        self.assertEqual(nearest, "R", "(the case: R nearer centre to centre, L nearer across)")
        self.assertEqual(kde_layout.arrange(ms, EYE, "C", joins=joins)["primary"], "R")

    def test_nothing_shown(self):
        result = kde_layout.arrange(self.row({"L", "C", "R"}), EYE, "C")
        self.assertEqual((result["positions"], result["primary"]), ({}, None))

    def test_parked_after_the_layout(self):
        sizes = {"A": (1920, 1080), "B": (960, 540), "H": (1280, 720), "W": (800, 600)}
        got = kde_layout.parked({"A": (0, 540), "B": (480, 0)}, sizes, ["H", "W"])
        self.assertEqual(got, {"A": (0, 540), "B": (480, 0), "H": (1920, 540), "W": (3200, 540)})
        self.assertEqual(kde_layout.parked({}, sizes, ["W"]), {"W": (0, 0)})


def tilted(p, degrees, hinge):
    """Panel p (a "get") tilted about its bottom edge (hinge -1) or its top edge (1), its free edge
    `degrees` toward its front (the eye): the bar menu's Tilt (screens/tiltrow.h)."""
    t = math.radians(degrees) * (1 if hinge < 0 else -1)
    c, s = math.cos(t), math.sin(t)
    y = tuple(c * a + s * b for a, b in zip(p["y"], p["z"]))
    z = tuple(-s * a + c * b for a, b in zip(p["y"], p["z"]))
    h = p["height"] / 2
    at = tuple(m + hinge * h * a - hinge * h * b for m, a, b in zip(p["center"], p["y"], y))
    return {**p, "center": at, "y": y, "z": z}


def turned(p, point, axis, degrees):
    """Panel p turned rigidly about the line through `point` along `axis` (unit), its top toward its
    front for degrees > 0 when `axis` is its x."""
    t = math.radians(degrees)
    c, s = math.cos(t), math.sin(t)

    def rot(v):   # Rodrigues
        k = axis
        d = sum(a * b for a, b in zip(k, v))
        x = (k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0])
        return tuple(v[i] * c + x[i] * s + k[i] * d * (1 - c) for i in range(3))
    at = tuple(a + b for a, b in zip(point, rot(tuple(q - r for q, r in zip(p["center"], point)))))
    return {**p, "center": at, "x": rot(p["x"]), "y": rot(p["y"]), "z": rot(p["z"])}


def snapped_above(n, w, h):
    """A w x h panel where an edge snap puts it on n's top edge at its centre: its bottom edge's middle
    on n's top edge's middle, along it, turned about it to face the eye (edgesnap::Hinged)."""
    axis = n["x"]
    at = tuple(a + n["height"] / 2 * b for a, b in zip(n["center"], n["y"]))
    v = tuple(e - a for e, a in zip(EYE, at))
    d = sum(p * q for p, q in zip(v, axis))
    v = tuple(p - d * q for p, q in zip(v, axis))
    k = math.sqrt(sum(p * p for p in v))
    v = tuple(p / k for p in v)
    c = min(1.0, (h / 2) / k)
    s = math.sqrt(1 - c * c)
    b = (v[1] * axis[2] - v[2] * axis[1], v[2] * axis[0] - v[0] * axis[2], v[0] * axis[1] - v[1] * axis[0])
    y = tuple(c * p + s * q for p, q in zip(v, b))
    z = (axis[1] * y[2] - axis[2] * y[1], axis[2] * y[0] - axis[0] * y[2], axis[0] * y[1] - axis[1] * y[0])
    return {"center": tuple(a + h / 2 * q for a, q in zip(at, y)), "x": axis, "y": y, "z": z,
            "metres": w, "height": h, "curve": 0.0, "hand": "none"}


class TiltIgnored(unittest.TestCase):
    """(#24, decision 11 on #6) The KDE layout ignores tilt: a row above or below the centre row
    tilted toward you, or away, on its edge nearest the centre row, lays out as it did."""

    def setUp(self):
        self.a = panel(0.0, 0.0, 1.6, 0.9)
        self.side = panel(46.0, 0.0, 1.6, 0.9)
        self.above = panel(8.0, 0.9, 1.2, 0.675)       # its bottom on A's top
        self.next = panel(42.0, 0.9, 1.2, 0.675)       # ...and one beside it
        self.below = panel(-5.0, -0.7875, 1.2, 0.675)  # its top on A's bottom

    def ms(self, above, nxt, below):
        return [monitor("A", (1920, 1080), self.a), monitor("S", (1920, 1080), self.side),
                monitor("B", (1440, 810), above), monitor("N", (1440, 810), nxt), monitor("D", (1440, 810), below)]

    def test_tilted_rows_lay_out_as_they_did(self):
        flat = kde_layout.arrange(self.ms(self.above, self.next, self.below), EYE, "A")
        self.assertEqual(problems(flat, self.ms(self.above, self.next, self.below)), [])
        # (review: past about 45 degrees N moved in KDE) up to the 75 a hold allows, and held again and
        # again (each about the same hinge, so they add up)
        for degs in ((5,), (20,), (45,), (60,), (75,), (-15,), (-75,), (40, 35), (30, 30, 30)):
            above, nxt, below = self.above, self.next, self.below
            for deg in degs:
                above, nxt, below = tilted(above, deg, -1), tilted(nxt, deg, -1), tilted(below, deg, 1)
            ms = self.ms(above, nxt, below)
            got = kde_layout.arrange(ms, EYE, "A")
            self.assertEqual(got["positions"], flat["positions"], degs)
            self.assertEqual(got["snaps"], flat["snaps"], degs)

    def test_a_stack_rides_along(self):
        """(#24) A three-panel stack, C, then M joined above it, then O joined above M: M
        tilted on its bottom edge carries O along on its top edge (and O may be tilted further on its
        own). The rule reads O untilted on M untilted, so O stays above M in KDE."""
        c = panel(0.0, 0.0, 1.6, 0.9)
        m = panel(0.0, 0.9, 1.6, 0.9)
        o = panel(0.0, 1.8, 1.6, 0.9)
        joins = {"M": ("C", "above", "centre"), "O": ("M", "above", "centre")}

        def ms(mp, op):
            return [monitor("C", (1920, 1080), c), monitor("M", (1920, 1080), mp), monitor("O", (1920, 1080), op)]
        flat = kde_layout.arrange_joined(ms(m, o), EYE, "C", joins)
        self.assertEqual(flat["snaps"]["O"], ("above", "M", "centre"))
        for deg in (20, 35, 60, 75, -30):
            for own in (0, 20, -15):
                hinge = tuple(a - 0.45 * b for a, b in zip(m["center"], m["y"]))   # M's bottom edge's middle
                axis = m["x"]
                rode = turned(o, hinge, axis, deg)   # carried on M's top edge
                mt = turned(m, hinge, axis, deg)
                op = tilted(rode, own, -1)
                got = kde_layout.arrange_joined(ms(mt, op), EYE, "C", joins)
                self.assertEqual(got["positions"], flat["positions"], (deg, own))
                self.assertEqual(got["snaps"], flat["snaps"], (deg, own))

    def test_a_snapped_stack_tilted_75_degrees(self):
        """(#24) The same stack 2 m from the eye, each panel where a snap puts it (on the top
        edge of the one under it, facing the eye: edgesnap::Place), the middle one tilted 75 degrees from
        there toward the eye and the outer one put back on its top edge facing the eye, as a tilt leaves
        it (tiltrow::Poses). The outer row's side comes from its join (above M), not from how high it is
        now, so it's still read above M."""
        c = panel(0.0, 0.0, 1.6, 0.9)
        m = snapped_above(c, 1.6, 0.9)
        o = snapped_above(m, 1.6, 0.9)
        joins = {"M": ("C", "above", "centre"), "O": ("M", "above", "centre")}

        def ms(mp, op):
            return [monitor("C", (1920, 1080), c), monitor("M", (1920, 1080), mp), monitor("O", (1920, 1080), op)]
        flat = kde_layout.arrange_joined(ms(m, o), EYE, "C", joins)
        self.assertEqual(flat["snaps"]["M"], ("above", "C", "centre"))
        self.assertEqual(flat["snaps"]["O"], ("above", "M", "centre"))
        hinge = tuple(a - 0.45 * b for a, b in zip(m["center"], m["y"]))
        for deg in (35, 60, 75, -30, -75):
            mt = turned(m, hinge, m["x"], deg)
            for own in (0, 40, -40):
                ot = tilted(snapped_above(mt, 1.6, 0.9), own, -1)
                got = kde_layout.arrange_joined(ms(mt, ot), EYE, "C", joins)
                self.assertEqual(got["positions"], flat["positions"], (deg, own))
                self.assertEqual(got["snaps"], flat["snaps"], (deg, own))

    def test_a_gapped_stack(self):
        """(#24) The same stack with the middle panel 15 cm clear of the centre panel (not
        joined to it) and the top one snapped to the middle one: the middle row goes by its height, as an
        unjoined row does, and the top one by its join to it, carried back as the middle one's tilt is
        undone. It stays above the middle one in KDE, however far the middle one tilts."""
        c = panel(0.0, 0.0, 1.6, 0.9)
        snapped = snapped_above(c, 1.6, 0.9)
        m = {**snapped, "center": (snapped["center"][0], snapped["center"][1] + 0.15, snapped["center"][2])}
        o = snapped_above(m, 1.6, 0.9)
        joins = {"O": ("M", "above", "centre")}

        def ms(mp, op):
            return [monitor("C", (1920, 1080), c), monitor("M", (1920, 1080), mp), monitor("O", (1920, 1080), op)]
        flat = kde_layout.arrange_joined(ms(m, o), EYE, "C", joins)
        self.assertEqual(flat["snaps"]["M"][:2], ("above", "C"))
        self.assertEqual(flat["snaps"]["O"], ("above", "M", "centre"))
        hinge = tuple(a - 0.45 * b for a, b in zip(m["center"], m["y"]))
        for deg in (15, 30, 60, 75, -15, -30, -60, -75):
            mt = turned(m, hinge, m["x"], deg)
            for own in (0, 40, -40):
                ot = tilted(snapped_above(mt, 1.6, 0.9), own, -1)
                got = kde_layout.arrange_joined(ms(mt, ot), EYE, "C", joins)
                self.assertEqual(got["positions"], flat["positions"], (deg, own))
                self.assertEqual(got["snaps"], flat["snaps"], (deg, own))

    def test_the_hinge_stays(self):
        """(the helper) the bottom edge stays where it was, the top comes toward the eye."""
        t = tilted(self.above, 30, -1)
        bottom = lambda p: tuple(c - 0.3375 * y for c, y in zip(p["center"], p["y"]))   # noqa: E731
        top = lambda p: tuple(c + 0.3375 * y for c, y in zip(p["center"], p["y"]))   # noqa: E731
        self.assertTrue(all(abs(a - b) < 1e-9 for a, b in zip(bottom(t), bottom(self.above))))
        self.assertLess(math.dist(top(t), EYE), math.dist(top(self.above), EYE) - 0.1)


class JoinedInVr(unittest.TestCase):
    """Panels joined in VR (edge snapping, #20) give the rule their snap point (arrange_joined)."""

    def test_beside_at_the_joined_point(self):
        a, b = panel(0.0, 0.0, 1.6, 0.9), panel(45.0, 0.05, 1.0, 0.5625)
        ms = [monitor("A", (1920, 1080), a), monitor("B", (1280, 720), b)]
        plain = kde_layout.arrange(ms, EYE, "A")
        self.assertEqual(plain["snaps"]["B"], ("beside", "A", "centre"))
        for point, y in (("top", 0), ("bottom", 360), ("centre", 180)):
            got = kde_layout.arrange_joined(ms, EYE, "A", {"B": ("A", "right", point)})
            self.assertEqual(got["snaps"]["B"], ("beside", "A", point))
            self.assertEqual(rects(got, ms)["B"][:2], (1920, y))
            self.assertEqual(problems(got, ms), [])

    def test_the_point_goes_to_the_one_placed_on_the_other(self):
        """A joined left of B at B's top: the rule places B beside A (A is the centre panel), at A's
        top all the same (top edges level either way)."""
        a, b = panel(0.0, 0.0, 1.6, 0.9), panel(45.0, -0.1, 1.0, 0.5625)
        ms = [monitor("A", (1920, 1080), a), monitor("B", (1280, 720), b)]
        got = kde_layout.arrange_joined(ms, EYE, "A", {"A": ("B", "left", "top")})
        self.assertEqual(got["snaps"]["B"], ("beside", "A", "top"))
        self.assertEqual(rects(got, ms)["B"][1], rects(got, ms)["A"][1])

    def test_above_at_the_joined_point(self):
        a, b = panel(0.0, 0.0, 1.6, 0.9), panel(3.0, 0.75, 1.0, 0.5625)
        ms = [monitor("A", (1920, 1080), a), monitor("B", (1280, 720), b)]
        self.assertEqual(kde_layout.arrange(ms, EYE, "A")["snaps"]["B"], ("above", "A", "centre"))
        got = kde_layout.arrange_joined(ms, EYE, "A", {"B": ("A", "above", "right")})
        self.assertEqual(got["snaps"]["B"], ("above", "A", "right"))
        self.assertEqual(rects(got, ms)["B"][:2], (640, 0))
        self.assertEqual(problems(got, ms), [])

    def test_the_glow_goes_by_the_row(self):
        """(#20) Two 0.8 m panels in a row over a 1.6 m one: B alone would go at A's centre,
        but the row B and C snaps at A's right edge, and that's where the glow under it goes, whichever
        of the two is dragged (row_spot follows the row to the panel it snaps by)."""
        a, b, c = panel(0.0, 0.0, 1.6, 0.9), panel(2.0, 0.7, 0.8, 0.45), panel(-21.0, 0.7, 0.8, 0.45)
        ms = [monitor("A", (1920, 1080), a), monitor("B", (960, 540), b), monitor("C", (960, 540), c)]
        alone = kde_layout.arrange(ms[:2], EYE, "A")
        self.assertEqual(kde_layout.row_spot(alone["snaps"], "B"), ("above", "A", "centre"))
        got = kde_layout.arrange_joined(ms, EYE, "A", {})
        self.assertEqual(kde_layout.row_spot(got["snaps"], "B"), ("above", "A", "right"))
        self.assertEqual(kde_layout.row_spot(got["snaps"], "C"), ("above", "A", "right"))
        self.assertIsNone(kde_layout.row_spot(got["snaps"], "A"))   # the centre panel
        side = [monitor("A", (1920, 1080), a), monitor("D", (960, 540), panel(40.0, 0.0, 0.8, 0.45))]
        self.assertIsNone(kde_layout.row_spot(kde_layout.arrange(side, EYE, "A")["snaps"], "D"))   # in the centre row

    def test_a_join_the_rule_doesnt_keep_gives_nothing(self):
        """Joined above A in VR, but the rule puts it beside (a point for above means nothing
        there), or on another panel: as without the join."""
        placed = {"B": ("beside", "A", "centre"), "C": ("above", "D", "left")}
        self.assertEqual(kde_layout.given_snaps(placed, {"B": ("A", "above", "left"), "C": ("A", "above", "right")}), {})
        self.assertEqual(kde_layout.given_snaps(placed, {"C": ("D", "above", "centre")}), {"C": "centre"})


def load_layout_module(tmp):
    spec = importlib.util.spec_from_file_location("kde_layout_layout", HERE / "ft_layout.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.CONF_PATH = str(tmp / "frametop.conf")  # none: the screens backend
    module.LAYOUT_PATH = str(tmp / "layout.json")
    module.log = lambda *a: None
    return module


class FakeScreens:
    """ft-screens' socket: "head", "get N" and "joins" for made-up panels."""

    def __init__(self, panels, joins=""):
        self.panels, self.joins = panels, joins

    def ask(self, text):
        if text == "head":
            return f"ok {EYE[0]} {EYE[1]} {EYE[2]} 25.0"
        if text == "joins":
            return f"ok {self.joins} glow - kde -".replace("ok  ", "ok ")
        p = self.panels[int(text.split()[1]) - 1]
        nums = [*p["center"], *p["x"], *p["y"], *p["z"], p["metres"], p["height"], p["curve"]]
        return "ok " + " ".join(f"{v:.6f}" for v in nums) + f" {p['hand']}"


class FrameDesktop(unittest.TestCase):
    """The Frame's own desktop: WL-0 (Screen 1) is the centre panel; one screen above it, one to
    its right, one hidden, whose output is off (#23, the user's decision), and one pinned to a
    wrist, which goes after the layout."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.m = load_layout_module(pathlib.Path(self.tmp.name))
        self.layout = {"screens": [{"size": [1920, 1080], "metres": 1.6}, {"size": [1920, 1080], "metres": 1.6},
                                   {"size": [2560, 1440], "metres": 1.6, "scale": 2},
                                   {"size": [1920, 1080], "metres": 1.6, "hidden": True},
                                   {"size": [1920, 1080], "metres": 1.6}]}

    def tearDown(self):
        self.tmp.cleanup()

    def run_apply(self, panels, joins="", every=None):
        disabled = getattr(self, "disabled", set())
        outs = [{"id": i + 1, "name": f"WL-{i}", "enabled": i not in disabled, "scale": 1, "priority": 1 if i == 0 else 2,
                 "size": {"width": w, "height": h}, "pos": {"x": -1, "y": -1}}
                for i, (w, h) in enumerate((1920, 1080) if s.get("size") is None else s["size"]
                                           for s in self.layout["screens"])]
        calls = []
        with patch.object(self.m, "nested_env", return_value={"WAYLAND_DISPLAY": "test"}), \
             patch.object(self.m, "load_layout", return_value=self.layout), \
             patch.object(self.m, "screens_socket", return_value=FakeScreens(panels, joins)), \
             patch.object(self.m, "send_layout_scales"), \
             patch.object(self.m, "outputs", return_value=outs), \
             patch.object(self.m.subprocess, "run", side_effect=lambda args, **kw: calls.append(args)):
            self.m.apply_scales()
        if every is not None:
            every.extend(a for c in calls for a in c[1:])
        return {a.split(".")[1]: tuple(map(int, a.split(".")[3].split(","))) for c in calls for a in c[1:]
                if ".position." in a}

    def test_arranged_by_the_rule(self):
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(0.0, 1.2, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-45.0, 0.0, 1.6, 0.9), panel(-90.0, -0.5, 1.6, 0.9, hand="left")]
        # Screen 2 above Screen 1, Screen 3 (1280x720 logical) to its right, centred; the hidden
        # Screen 4 and the wrist's Screen 5 after them, at the right end.
        every = []
        moves = self.run_apply(panels, every=every)
        self.assertEqual(moves, {"1": (0, 1080), "2": (0, 0), "3": (1920, 1260), "5": (3200, 1260)})
        self.assertIn("output.4.disable", every, "hidden: its output off, KWin moves its windows")
        self.assertNotIn("output.4.enable", every)

    def test_shown_again_its_output_comes_back(self):
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(0.0, 1.2, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-45.0, 0.0, 1.6, 0.9), panel(-90.0, -0.5, 1.6, 0.9, hand="left")]
        self.layout["screens"][3].pop("hidden")
        every = []
        self.disabled = {3}
        moves = self.run_apply(panels, every=every)
        self.assertIn("output.4.enable", every)
        self.assertIn("4", moves)

    def test_every_screen_hidden_keeps_the_taskbars_on(self):
        """The Frame never has no output: every screen hidden, the taskbar's screen stays on."""
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(0.0, 1.2, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-45.0, 0.0, 1.6, 0.9), panel(-90.0, -0.5, 1.6, 0.9, hand="left")]
        for e in self.layout["screens"]:
            e["hidden"] = True
        self.layout["primary"] = 2
        every = []
        moves = self.run_apply(panels, every=every)
        self.assertEqual(sorted(a for a in every if a.endswith(".disable")),
                         ["output.1.disable", "output.3.disable", "output.4.disable", "output.5.disable"])
        self.assertEqual(moves.get("2", (0, 0)), (0, 0))

    def test_a_move_rearranges(self):
        """Screen 2 moved from above Screen 1 to its left: the layout follows."""
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(-45.0, 0.0, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-90.0, 0.0, 1.6, 0.9), panel(90.0, 0.0, 1.6, 0.9)]
        self.layout["screens"][3].pop("hidden")
        moves = self.run_apply(panels)
        self.assertEqual(moves, {"4": (0, 0), "2": (1920, 0), "1": (3840, 0), "3": (5760, 180), "5": (7040, 0)})

    def test_joined_in_vr_at_their_snap_point(self):
        """Screen 3 (1280x720 logical) joined right of Screen 1 at its top in VR (edge snapping): KDE
        has it at Screen 1's top too, not centred as its height in VR alone would put it."""
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(0.0, 1.2, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-45.0, 0.0, 1.6, 0.9), panel(-90.0, -0.5, 1.6, 0.9, hand="left")]
        moves = self.run_apply(panels, joins="3:1:right:top")
        self.assertEqual(moves["3"], (1920, 1080))   # level with Screen 1's top (1080), not 1260
        self.assertEqual(moves["1"], (0, 1080))

    def test_joins_from_the_file_without_an_answer(self):
        """An ft-screens that doesn't say its joins: the layout file's (ft_joins.kde_joins)."""
        panels = [panel(0.0, 0.0, 1.6, 0.9), panel(0.0, 1.2, 1.6, 0.9), panel(45.0, 0.0, 1.6, 0.9),
                  panel(-45.0, 0.0, 1.6, 0.9), panel(-90.0, -0.5, 1.6, 0.9, hand="left")]
        self.layout["screens"][2]["join"] = {"to": 1, "rel": "right", "point": "bottom"}
        fake = FakeScreens(panels)
        fake.ask = (lambda ask: lambda text: (_ for _ in ()).throw(RuntimeError("error unknown command"))
                    if text == "joins" else ask(text))(fake.ask)
        with patch.object(self.m, "load_layout", return_value=self.layout), \
             patch.object(self.m, "screens_socket", return_value=fake):
            got = self.m.arrangement([(1920, 1080), (1920, 1080), (1280, 720), (1920, 1080), (1920, 1080)], self.layout)
        self.assertEqual(got[2], (1920, 1440))   # Screen 1's bottom: 1080 + 1080 - 720

    def test_no_head_pose_keeps_kwins_order(self):
        with patch.object(self.m, "arrangement", return_value=None):
            moves = self.run_apply([])
        self.assertEqual(moves, {"1": (0, 0), "2": (1920, 0), "3": (3840, 180), "5": (5120, 0)})   # (4 hidden: off)


if __name__ == "__main__":
    unittest.main()
