"""kde_layout: a KDE layout from where the panels sit in VR, as pure math (no files, sockets or KWin).

The rule is the one decided in "The rule from VR placement to KDE layout" (issue #5); GLOSSARY.md
has the terms (panel, centre panel, centre row, snap point). ft_layout's apply_scales lays out the
Frame's own desktop with it; a PC's VR layout (real and virtual monitors, the centre panel being
the primary monitor's) takes the same input. Tests: layout/tests/test_kde_layout.py.

- The flattened wall. Left and right come from the direction round the eye, in degrees, up and down
  from height, in metres; distance and gaps are ignored, so the monitors always touch. Tilt is
  ignored too: a panel above the centre panel is read as it would stand on its bottom edge, one
  below as it would hang from its top edge (untilted), which a tilt on that edge doesn't change. The wall is
  centred on the centre panel, with the seam straight behind it (half a turn round).
- Rows. Two panels are in the same row when their heights overlap by at least an eighth of the
  shorter one's height. Less is the dead zone: one counts as above or below the other. A row is
  every panel whose height overlaps that of any panel in it, so two side panels that each overlap
  the middle one's are in its row; a panel stacked over one in it (overlapping it across) isn't.
  Of two stacked panels that both could join the centre row, the one nearer the centre panel's
  height does.
- The centre row is the centre panel's, side by side in order across, each at the top edge,
  centre or bottom edge of its neighbour toward the centre panel, whichever is nearest in VR.
- Above and below. A panel goes onto the panel it overlaps in the row under it (over it, below),
  at that panel's left edge, centre or right edge, whichever is nearest. Overlapping two, it goes on
  the one it overlaps more, pushed into their shared corner. An overlap under an eighth of the
  narrower width doesn't count. Overlapping none, it goes on the nearest, flush with its edge on
  that side: past the end of the row, that's the end monitor's outer edge, fully above it.
- Several panels on one monitor are a row of their own, side by side in order across, standing
  level on it (bottom edges level; top edges, below), and snapped as one, so every one over the
  monitor shares a stretch of its edge (KWin's Up and Down reach it). The first row above (below)
  the centre row is every panel above it with no other panel stacked under it, at any height;
  rows further out stand on the ones before, the same way (a first guess, to revisit after
  testing). Within a row, rows on one monitor claim their places in the order of CLAIMS: past an
  end and fitting above it (its outer edge), right over a monitor, past an end and wider than it,
  over a gap. One that would overlap a place already claimed takes the nearest snap point, on its
  monitor or another, where it overlaps nothing; a later claim never moves an earlier one.
- A monitor whose panel is hidden, or that has no panel, is off, and the rest close up. With the
  centre panel hidden, the shown panel joined to it in VR (`joins`, through others too) nearest the
  centre point takes its place, as the primary, until it's shown again (#23): one joined beside it
  first, then any; none joined, the shown panel nearest the centre point.

A snap point given for a panel (`snaps`: "top", "centre" or "bottom" beside its neighbour in the
centre row, "left", "centre" or "right" for the row above or below one, given for the panel of it
nearest the centre panel) is taken instead of the nearest.

Units: a monitor's size and the positions out are KDE's logical units; KDE's y grows downwards.
"""
import math

from layout_geometry import cross, dot, normalize, surface_point, wrap, yaw_pitch

DEAD_ZONE = 1 / 8   # of the shorter panel's height (rows) or the narrower one's width (above, below)
# The order rows above or below claim their places in (_row_on): a row with a panel past the
# real end of the row under it that fits above the end monitor, flush with its outer edge; one
# with a panel right over its monitor; one past an end that's wider than that monitor; and one
# whose panels are all over gaps within the row under it, which takes what's left.
CLAIMS = ("past, fitting", "over a monitor", "past, oversized", "over a gap")
BESIDE = ("centre", "top", "bottom")   # side snap points, in the order a tie takes them
OVER = ("centre", "left", "right")     # snap points above or below


def wall(panel, eye, origin, hinge=0):
    """A panel on the flattened wall: (left, right, bottom, top). Left and right are degrees round
    the eye, growing to the right, 0 at yaw `origin` and the seam half a turn from it; bottom and
    top are heights in metres. `panel` is ft-screens' "get" (ft_layout.parse_get): its centre,
    axes x and y (and z), width "metres", "height" and "curve". `hinge` -1 (1): as it would stand
    untilted on its bottom (top) edge, whose corners a tilt on it leaves where they are: across
    from that edge's corners, its height up from (down to) them; 0: as it is."""
    z = panel.get("z") or cross(panel["x"], panel["y"])
    p = {"center": panel["center"], "axes": (panel["x"], panel["y"], z), "curve": panel.get("curve", 0)}
    w, h = panel["metres"], panel["height"]
    corners = [surface_point(p, u, v) for u in (-w / 2, w / 2) for v in ((-h / 2, h / 2) if not hinge else (hinge * h / 2,))]

    def across(point):  # degrees right of the origin
        return -wrap(yaw_pitch(tuple(a - b for a, b in zip(point, eye)))[0] - origin)

    mid = across(panel["center"])
    xs = [mid + wrap(across(c) - mid) for c in corners]   # unwrapped round its middle: whole across the seam
    ys = [c[1] for c in corners]
    if hinge < 0:
        return min(xs), max(xs), min(ys), min(ys) + h
    if hinge > 0:
        return min(xs), max(xs), max(ys) - h, max(ys)
    return min(xs), max(xs), min(ys), max(ys)


def untilted(panel, eye, origin, centre):
    """The panel on the wall as it stands untilted (#24: the KDE layout ignores tilt; Frametop's Tilt
    turns a row above the centre panel on its bottom edge, one below on its top edge, up to 75
    degrees, screens/tiltrow.h). Stood on its bottom edge, higher than `centre` (the centre panel's
    wall) and not in its row: that; hung from its top edge, lower and not in its row: that; else as
    it is. A tilt on the edge each reading stands on leaves it as it was. An upright panel reads the
    same any way."""
    return wall(panel, eye, origin, hinge_of(panel, eye, origin, centre))


def hinge_of(panel, eye, origin, centre):
    """The edge untilted() stands the panel on: -1 its bottom edge (above the centre panel), 1 its top
    edge (below it), 0 neither (in its row)."""
    mid = (centre[2] + centre[3]) / 2
    for hinge in (-1, 1):
        _, _, b, t = wall(panel, eye, origin, hinge)
        level = same_row({"b": b, "t": t}, {"b": centre[2], "t": centre[3]})
        if not level and ((b + t) / 2 > mid if hinge < 0 else (b + t) / 2 < mid):
            return hinge
    return 0


def _turned(panel, point, axis, angle):
    """The panel ("get") turned rigidly by `angle` radians about the line through `point` along `axis`."""
    c, s = math.cos(angle), math.sin(angle)

    def rot(v):   # Rodrigues
        k = cross(axis, v)
        d = dot(axis, v)
        return tuple(v[i] * c + k[i] * s + axis[i] * d * (1 - c) for i in range(3))
    z = panel.get("z") or cross(panel["x"], panel["y"])
    at = tuple(a + b for a, b in zip(point, rot(tuple(q - r for q, r in zip(panel["center"], point)))))
    return {**panel, "center": at, "x": rot(panel["x"]), "y": rot(panel["y"]), "z": rot(z)}


def _upright(panel, hinge):
    """The turn that stands the panel upright on its bottom (hinge -1) or top (1) edge: (a point on
    that edge, its direction, the angle), the turn a tilt on it gave, undone."""
    z = panel.get("z") or cross(panel["x"], panel["y"])
    p = {"center": panel["center"], "axes": (panel["x"], panel["y"], z), "curve": panel.get("curve", 0)}
    w, h = panel["metres"], panel["height"]
    a, b = surface_point(p, -w / 2, hinge * h / 2), surface_point(p, w / 2, hinge * h / 2)
    axis = normalize(tuple(q - r for q, r in zip(b, a)))
    up = (0.0, 1.0, 0.0)
    target = normalize(tuple(u - dot(up, axis) * k for u, k in zip(up, axis)))
    y = panel["y"]
    return a, axis, math.atan2(dot(cross(y, target), axis), dot(y, target))


def carried(panels, eye, origin, centre, joins, centre_name):
    """How each panel of `panels` ({name: "get"}, the centre panel `centre_name` among them) reads with
    tilt undone: {name: (the panel, its hinge)}, the hinge as wall() takes it, or None for untilted()
    to read it by its height.

    Rows are panels joined side by side. A row's side comes from its joins where it can (#24 round
    2: a row riding on one tilted 75 degrees can hang lower than the row it rides on): the centre
    panel's row is the centre row (hinge 0, read as it is); a row joined above the centre row or a row
    above it is above (stood on its bottom edge, -1), one joined below the centre row or a row below it
    below (hung from its top edge, 1). A stack joined to none of those (one standing clear
    of the centre row) goes by its innermost row's height, as an unjoined row does (hinge_of: above
    with nothing joined under it, below with nothing joined over it), and its rows further out by their
    joins to that one. A row left over (none) is read by its height (None).

    A row joined to one further out than the centre row rides on it: a tilt there carried it along
    (tiltrow.h). In order outward, each riding row is turned as the tilt of the row it rides on would
    be undone (that panel stood upright on its hinge edge, _upright), after the turns that row has itself
    been given, so it's read where it would be with every row under it untilted. `joins`: {name: (the
    name it's joined to, "left" | "right" | "above" | "below", snap point)}; `centre`: the centre panel's
    wall (for the panels read by their height)."""
    names = list(panels)
    row = {n: n for n in names}

    def root(n):
        while row[n] != n:
            n = row[n]
        return n
    for a, (b, rel, _) in joins.items():
        if is_beside(rel) and a in row and b in row and root(a) != root(b):
            row[root(a)] = root(b)
    side = {root(centre_name): 0} if centre_name in row else {}
    inner = {}   # a riding row -> the panel it rides on (in a row further out than the centre row)
    stacked = [((a, b) if rel == "above" else (b, a)) for a, (b, rel, _) in joins.items()
               if rel in ("above", "below") and a in row and b in row]

    def outward():
        """Rows joined further out than a row with a side take theirs from it, out as far as they go."""
        changed = True
        while changed:
            changed = False
            for upper, lower in sorted(stacked, key=str):
                ru, rl = root(upper), root(lower)
                if ru == rl:
                    continue
                if ru not in side and side.get(rl) in (0, -1):
                    side[ru], changed = -1, True
                    if side[rl] == -1:
                        inner[ru] = lower
                elif rl not in side and side.get(ru) in (0, 1):
                    side[rl], changed = 1, True
                    if side[ru] == 1:
                        inner[rl] = upper
    outward()
    while True:
        # A stack clear of the centre row: its innermost row by its height (an above row with no row
        # left without a side joined under it, a below row with none joined over it), then out from it.
        left = sorted({root(n) for n in names} - set(side), key=str)
        seeds = {}
        for r in left:
            h = hinge_of(panels[r], eye, origin, centre)
            below_it = {root(lo) for up, lo in stacked if root(up) == r and root(lo) != r and root(lo) in left}
            above_it = {root(up) for up, lo in stacked if root(lo) == r and root(up) != r and root(up) in left}
            if (h == -1 and not below_it) or (h == 1 and not above_it) or h == 0:
                seeds[r] = h
        if not seeds:
            break
        side.update(seeds)
        outward()
    turns = {}

    def turns_of(r, seen=()):
        if r not in turns:
            n = inner.get(r)
            if n is None or r in seen:
                turns[r] = []
            else:
                before = turns_of(root(n), seen + (r,))
                p = panels[n]
                for t in before:
                    p = _turned(p, *t)
                turns[r] = before + [_upright(p, side[root(n)])]
        return turns[r]
    out = {}
    for n in names:
        p = panels[n]
        for t in turns_of(root(n)):
            p = _turned(p, *t)
        out[n] = (p, side.get(root(n)))
    return out


def is_beside(rel):
    """Whether a join's side is beside its neighbour ("left", "right"), not above or below it."""
    return rel in ("left", "right")


def joined(name, joins):
    """The panels joined to panel `name` in VR, through others too (`joins` as arrange takes them)."""
    out, todo = {name}, [name]
    while todo:
        n = todo.pop()
        for a, (b, _, _) in joins.items():
            for x, y in ((a, b), (b, a)):
                if x == n and y not in out:
                    out.add(y)
                    todo.append(y)
    return out - {name}


def _mid_x(p):
    return (p["l"] + p["r"]) / 2


def _mid_y(p):
    return (p["b"] + p["t"]) / 2


def _name(p):
    """The last say between panels the geometry can't tell apart, so the order the monitors come
    in never changes the layout."""
    return str(p["name"])


def same_row(a, b):
    """Heights overlapping by an eighth of the shorter panel's height or more."""
    return min(a["t"], b["t"]) - max(a["b"], b["b"]) >= DEAD_ZONE * min(a["t"] - a["b"], b["t"] - b["b"])


def overlap_x(a, b):
    """How far two panels overlap across (degrees; negative: the gap between them)."""
    return min(a["r"], b["r"]) - max(a["l"], b["l"])


def counts(a, b):
    """An overlap across that counts: an eighth of the narrower width or more."""
    return overlap_x(a, b) >= DEAD_ZONE * min(a["r"] - a["l"], b["r"] - b["l"])


def side_snap(p, by, given=None):
    """Where p snaps beside `by`: its top edge, centre or bottom edge, the nearest in VR."""
    if given in BESIDE:
        return given
    off = {"top": abs(p["t"] - by["t"]), "centre": abs(_mid_y(p) - _mid_y(by)), "bottom": abs(p["b"] - by["b"])}
    return min(BESIDE, key=lambda k: off[k])


def side_y(point, by_y, by_h, h):
    return {"top": by_y, "centre": by_y + (by_h - h) // 2, "bottom": by_y + by_h - h}[point]


def over_snap(span, target, base, given=None):
    """Where something spanning `span` (left, right, across) snaps above or below `target`, a panel
    of `base` (the row it stands on): its left edge, centre or right edge."""
    if given in OVER:
        return given
    s = {"l": span[0], "r": span[1]}
    if not counts(s, target):   # past it: flush with its edge on that side (an end's outer edge)
        return "right" if _mid_x(s) > _mid_x(target) else "left"
    others = [q for q in base if q is not target and counts(s, q)]
    if others:   # over two: into their shared corner
        other = min(others, key=lambda q: (-overlap_x(s, q), _name(q)))
        return "right" if _mid_x(other) > _mid_x(target) else "left"
    off = {"left": abs(s["l"] - target["l"]), "centre": abs(_mid_x(s) - _mid_x(target)),
           "right": abs(s["r"] - target["r"])}
    return min(OVER, key=lambda k: off[k])


def over_x(point, by_x, by_w, w):
    return {"left": by_x, "centre": by_x + (by_w - w) // 2, "right": by_x + by_w - w}[point]


def target(p, base):
    """The panel of `base` that p goes on: the one it overlaps more, or overlapping none (or none
    that counts), the nearest across."""
    over = [q for q in base if counts(p, q)]
    return min(over or base, key=lambda q: (-overlap_x(p, q), abs(_mid_x(q)), _name(q)))


def _beside(p, end, side, snaps, rects, out):
    """p beside `end` (at rects[end]), right of it (side 1) or left (-1), at its side snap point."""
    point = side_snap(p, end, snaps.get(p["name"]))
    ex, ey, ew, eh = rects[end["name"]]
    rects[p["name"]] = [ex + ew if side > 0 else ex - p["w"], side_y(point, ey, eh, p["h"]), p["w"], p["h"]]
    out[p["name"]] = ("beside", end["name"], point)


def row_of(seed, pool):
    """The row `seed` is in among `pool`: every panel whose height overlaps that of any panel in
    it (beyond the dead zone), the row growing as it goes, so that two side panels that each
    overlap the middle one's height are in its row though not in each other's. A panel stacked
    over one in the row (overlapping it across, not in its row) stays out. Of the panels that
    could join, the one nearest the seed's height joins first (then nearest it across), so of two
    stacked panels that both could, the one level with the seed is in the row and the other above
    or below it, whatever order they come in."""
    row = [seed]
    while True:
        can = [q for q in pool if q not in row and any(same_row(q, p) for p in row)
               and not any(counts(q, p) and not same_row(q, p) for p in row)]
        if not can:
            return row
        row.append(min(can, key=lambda q: (abs(_mid_y(q) - _mid_y(seed)), abs(_mid_x(q) - _mid_x(seed)), _name(q))))


def under(q, p, up):
    """q is under p (over it, below: the centre row's way): stacked, overlapping it across, out of
    its row, and nearer the centre row."""
    return counts(q, p) and not same_row(q, p) and (_mid_y(q) < _mid_y(p) if up else _mid_y(q) > _mid_y(p))


def next_row(pending, up):
    """The next row out above (up) or below the rows placed so far: every panel of `pending` with
    none of the others under it, whatever their heights, so all those that stand on the rows
    placed (a panel high over the centre panel included) claim their places together."""
    return [p for p in pending if not any(q is not p and under(q, p, up) for q in pending)]


def _line(members, first, snaps, out):
    """Panels of a row side by side in order across, outwards both ways from `first`, each at its
    side snap point on the one before it: their rects relative to first's."""
    members = sorted(members, key=lambda p: (_mid_x(p), _name(p)))
    k = members.index(first)
    local = {first["name"]: [0, 0, first["w"], first["h"]]}
    for side, run in ((1, members[k + 1:]), (-1, members[:k][::-1])):
        end = first
        for p in run:
            _beside(p, end, side, snaps, local, out)
            end = p
    return local


def _hits(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def _across(a, b):
    """Rects overlapping across (not only touching at an edge)."""
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2]


def _row_on(row, base, up, snaps, rects, placed, pool, out):
    """Place one row above (up) or below the panels of `base`: each panel on its target, those on
    one target as a row of their own that snaps as one, standing level on it (bottom edges level,
    up; top edges, below), so each one over it shares a stretch of its edge.

    Rows claim their places in the order of CLAIMS, which goes by the row's panels each on its
    own: past the real end of the row under it (and the row fits above that end's monitor), right
    over its monitor, past an end (the row wider than that monitor), or all over gaps (even when
    together they span a monitor). So a row that claims later never moves one that claims first.
    Each row takes the first place that overlaps nothing already
    placed: on its target at its snap point, then its target's other snap points, then the other
    panels of `base`, then any panel of `pool` (the centre row and this side's rows before) or of
    this row, the one nearest its own place first. On the panel standing out furthest of those
    (the highest, up) it overlaps nothing, so there's always one. Returns the names of the panels
    the rows stand on."""
    groups = {}
    for p in row:
        groups.setdefault(target(p, base)["name"], []).append(p)
    by_name = {q["name"]: q for q in base}
    ends = (min(base, key=lambda q: (q["l"], _name(q))), min(base, key=lambda q: (-q["r"], _name(q))))
    plans = []
    for tname, members in groups.items():
        t = by_name[tname]
        first = min(members, key=lambda p: (abs(_mid_x(p)), _name(p)))
        given = snaps.get(first["name"])
        # Each panel on its own: past the row's real end, right over the monitor, or over a gap.
        # The row's claim goes by those (CLAIMS).
        past = [p for p in members if not counts(p, t) and (
            (t is ends[1] and _mid_x(p) > _mid_x(t)) or (t is ends[0] and _mid_x(p) < _mid_x(t)))]
        over = any(counts(p, t) for p in members)
        fits = sum(p["w"] for p in members) <= rects[tname][2]
        point = over_snap((min(p["l"] for p in members), max(p["r"] for p in members)), t, base, given)
        if past and fits:
            tier = CLAIMS.index("past, fitting")
            if given not in OVER:   # flush with the end's outer edge, fully above it
                out_side = min(past, key=lambda p: (abs(_mid_x(p)), _name(p)))
                point = "right" if _mid_x(out_side) > _mid_x(t) else "left"
        elif over:   # (one wider than its monitor too: a panel right over it stays on it)
            tier = CLAIMS.index("over a monitor")
        elif past:   # wider than the end monitor: its nearest snap point, if it's still free
            tier = CLAIMS.index("past, oversized")
        else:
            tier = CLAIMS.index("over a gap")
        plans.append((tier, min(abs(_mid_x(p)) for p in members), str(tname), tname,
                      sorted(members, key=lambda p: (_mid_x(p), _name(p))), point))
    plans.sort(key=lambda g: g[:3])
    used, level = set(), []
    for _, _, _, tname, members, point in plans:
        offsets, gw = [], 0
        for p in members:
            offsets.append(gw)
            gw += p["w"]
        tx, _, tw, _ = rects[tname]
        ideal = over_x(point, tx, tw, gw)
        cands = []
        for n in dict.fromkeys([tname] + [q["name"] for q in base] + list(pool) + level):
            for pt in OVER:
                x = over_x(pt, rects[n][0], rects[n][2], gw)
                cands.append(((n != tname, n not in by_name, abs(x - ideal), pt != point, str(n), pt), n, pt, x))
        cands.sort(key=lambda c: c[0])
        for _, n, pt, x in cands:
            line = rects[n][1] if up else rects[n][1] + rects[n][3]
            mine = [[x + o, line - p["h"] if up else line, p["w"], p["h"]] for p, o in zip(members, offsets)]
            if not any(_hits(m, rects[q]) for m in mine for q in placed):
                break
        on = [p for p, m in zip(members, mine) if _across(m, rects[n])]
        anchor = min(on, key=lambda p: (abs(_mid_x(p)), _name(p)))
        out[anchor["name"]] = ("above" if up else "below", n, pt)
        k = members.index(anchor)
        for side, run in ((1, members[k + 1:]), (-1, members[:k][::-1])):
            end = anchor
            for p in run:
                out[p["name"]] = ("beside", end["name"], "bottom" if up else "top")
                end = p
        for p, m in zip(members, mine):
            rects[p["name"]] = m
            placed.append(p["name"])
            level.append(p["name"])
        used.add(n)
    return used


def arrange(monitors, eye, centre, snaps=None, joins=None, reference=None):
    """The KDE layout of `monitors`: [{"name", "size": (w, h) logical, "panel": ft-screens' "get"
    of its panel or None, "hidden": bool}], seen from `eye` (world x, y, z), centred on the one
    named `centre`. With no panel of it: read from `reference` (a pose, "get"'s: a PC's Screen 1),
    the seam behind it and the shown panel nearest it (centre to centre) leading; with none given,
    the first in the list that has a panel (the list is in screen order). Otherwise the order of
    `monitors` doesn't change the layout. `snaps`: {name: snap
    point} to take instead of the nearest. `joins` (arrange_joined's): which side of the centre row
    each joined row is on, and which ride on a tilted one (carried).

    Returns {"positions": {name: (x, y)} with the top left at 0,0, "off": [names] (hidden or no
    panel), "primary": the centre panel used (another when it's hidden; None with none shown),
    "snaps": {name: ("beside" | "above" | "below", neighbour's name, snap point)}}."""
    snaps = snaps or {}
    by_name = {m["name"]: m for m in monitors}
    with_panel = [m for m in monitors if m.get("panel")]
    if not with_panel:
        return {"positions": {}, "off": sorted((m["name"] for m in monitors), key=str), "primary": None, "snaps": {}}
    c = by_name.get(centre)
    if c and c.get("panel"):
        lead = c
    elif reference is not None:
        # (K3: a PC with only virtual panels here, its primary none of theirs) the one nearest the
        # reference, a shown one first, by name at a tie: whatever the list's order
        pool = [m for m in with_panel if not m.get("hidden")] or with_panel
        lead = min(pool, key=lambda m: (round(math.dist(m["panel"]["center"], reference["center"]), 9), str(m["name"])))
    else:
        lead = with_panel[0]
    origin_panel = lead["panel"]
    origin = yaw_pitch(tuple(a - b for a, b in zip((reference if lead is not c and reference is not None else origin_panel)["center"], eye)))[0]
    centre_wall = wall(origin_panel, eye, origin)
    origin_name = next(m["name"] for m in with_panel if m["panel"] is origin_panel)
    read = carried({m["name"]: m["panel"] for m in with_panel}, eye, origin, centre_wall, joins or {}, origin_name)
    items = {}
    for m in with_panel:
        p, hinge = read[m["name"]]
        if m["panel"] is origin_panel:
            l, r, b, t = centre_wall
        else:
            l, r, b, t = untilted(p, eye, origin, centre_wall) if hinge is None else wall(p, eye, origin, hinge)
        items[m["name"]] = {"name": m["name"], "w": int(m["size"][0]), "h": int(m["size"][1]),
                            "l": l, "r": r, "b": b, "t": t}
    off = sorted((m["name"] for m in monitors if not m.get("panel") or m.get("hidden")), key=str)
    shown = [items[m["name"]] for m in with_panel if not m.get("hidden")]
    if not shown:
        return {"positions": {}, "off": off, "primary": None, "snaps": {}}
    first = items[lead["name"]]
    if first not in shown:   # the centre panel hidden: the joined one nearest its centre point, else the nearest (#23)
        # (of its row first: #23; screens/centrepanel.h's StandIn is the same rule in VR, by the same
        # measure: the distance between the panels' centres in the room, so both pick the same panel
        # whatever their heights; as near to a nanometre: by name)
        beside = {a: (b, rel, point) for a, (b, rel, point) in (joins or {}).items() if is_beside(rel)}
        near = ([p for p in shown if p["name"] in joined(first["name"], beside)]
                or [p for p in shown if p["name"] in joined(first["name"], joins or {})]
                or [p for p in shown if same_row(p, first)] or shown)
        centres = {m["name"]: m["panel"]["center"] for m in with_panel}
        at = centres[first["name"]]
        first = min(near, key=lambda p: (round(math.dist(centres[p["name"]], at), 9), _name(p)))
    out = {}
    centre_row = row_of(first, shown)
    rects = {n: [x, y, w, h] for n, (x, y, w, h) in _line(centre_row, first, snaps, out).items()}
    rest = [p for p in shown if p not in centre_row]
    placed = [p["name"] for p in centre_row]

    def nearest_in_row(p):
        return min(centre_row, key=lambda q: (-overlap_x(p, q), abs(_mid_x(q)), _name(q)))

    sides = {True: [], False: []}
    for p in rest:
        sides[_mid_y(p) > _mid_y(nearest_in_row(p))].append(p)
    for up, pending in sides.items():
        base, pool = list(centre_row), [p["name"] for p in centre_row]
        while pending:
            row = next_row(pending, up)
            pending = [p for p in pending if p not in row]
            used = _row_on(row, base, up, snaps, rects, placed, pool, out)
            base = [q for q in base if q["name"] not in used] + row
            pool += [p["name"] for p in row]
    x0 = min(r[0] for r in rects.values())
    y0 = min(r[1] for r in rects.values())
    return {"positions": {n: (r[0] - x0, r[1] - y0) for n, r in rects.items()}, "off": off,
            "primary": first["name"], "snaps": out}


def given_snaps(placed, joins):
    """The snap points to give arrange() for panels joined in VR (edge snapping, ft_joins.py), so
    KDE's snap point between two joined panels is the one they're snapped at. `joins`: {name: (the
    name it's joined to, "left" | "right" | "above" | "below", snap point)}; `placed`: a first
    arrange()'s "snaps". A snap point lines the two panels up the same way whichever one it's
    given for (top edges level, say), so it goes to whichever of the two the rule places on the
    other, beside it for a join beside, above or below for one above or below. Joins the rule
    doesn't keep (it put the panel on a third one) give nothing."""
    out = {}
    for a, (b, rel, point) in joins.items():
        kinds = ("beside",) if is_beside(rel) else ("above", "below")
        for x, y in ((a, b), (b, a)):
            got = placed.get(x)
            if got and got[1] == y and got[0] in kinds and point in (BESIDE if got[0] == "beside" else OVER):
                out[x] = point
                break
    return out


def arrange_joined(monitors, eye, centre, joins, reference=None):
    """arrange(), the panels joined in VR at the snap points they're snapped at there (given_snaps)."""
    got = arrange(monitors, eye, centre, joins=joins, reference=reference)
    snaps = given_snaps(got["snaps"], joins or {})
    return arrange(monitors, eye, centre, snaps, joins, reference) if snaps else got


def row_spot(snaps, name):
    """Where the row panel `name` is in snaps by, from arrange()'s "snaps": ("above" | "below", the
    panel under (over) it, snap point), following the panels beside it to the one the row snaps by;
    None for a panel of the centre row (beside its neighbours toward the centre panel). The edge
    snap's glow on the panel under a dragged one shows it (ft_joins.kde_spot)."""
    seen = set()
    while name in snaps and name not in seen:
        seen.add(name)
        kind, to, point = snaps[name]
        if kind != "beside":
            return kind, to, point
        name = to
    return None


def parked(positions, sizes, names):
    """`positions` with the monitors `names` added after the layout, one beside the next from the
    right edge of the one reaching furthest right, at its top: where the Frame's desktop keeps the
    outputs it leaves out but keeps on (those pinned to a wrist or your head), touching, out of the
    way. (A hidden screen's output is off instead: ft_layout.disabled_screens, #23.) `sizes`:
    {name: (w, h)} logical."""
    out = dict(positions)
    if out:
        end = max(out, key=lambda n: (out[n][0] + sizes[n][0], -out[n][1]))
        x, y = out[end][0] + sizes[end][0], out[end][1]
    else:
        x, y = 0, 0
    for n in names:
        if n in out:
            continue
        out[n] = (x, y)
        x += sizes[n][0]
    return out
