"""kde_layout: a KDE layout from where the panels sit in VR, as pure math (no files, sockets or KWin).

The rule is the one decided in "The rule from VR placement to KDE layout" (issue #5); GLOSSARY.md
has the terms (panel, centre panel, centre row, snap point). ft_layout's apply_scales lays out the
Frame's own desktop with it; a PC's VR layout (real and virtual monitors, the centre panel being
the primary monitor's) takes the same input. Tests: layout/tests/test_kde_layout.py.

- The flattened wall. Left and right come from the direction round the eye, in degrees, up and down
  from height, in metres; distance and gaps are ignored, so the monitors always touch. The wall is
  centred on the centre panel, with the seam straight behind it (half a turn round).
- Rows. Two panels are in the same row when their heights overlap by at least an eighth of the
  shorter one's height. Less is the dead zone: one counts as above or below the other.
- The centre row is chained out each way from the centre panel, each panel to the nearest one
  beyond it in the same row as it, at the top edge, centre or bottom edge of the one before it,
  whichever is nearest in VR.
- Above and below. A panel goes onto the panel it overlaps in the row under it (over it, below),
  at that panel's left edge, centre or right edge, whichever is nearest. Overlapping two, it goes on
  the one it overlaps more, pushed into their shared corner. An overlap under an eighth of the
  narrower width doesn't count. Overlapping none, it goes on the nearest, flush with its edge on
  that side: past the end of the row, that's the end monitor's outer edge, fully above it.
- Several panels on one monitor are a row of their own, laid out side by side as the centre row
  is and snapped as one. Rows further out stand on the ones before, the same way (a first guess,
  to revisit after testing); one that would overlap a panel already placed moves out of its way.
- A monitor whose panel is hidden, or that has no panel, is off, and the rest close up. With the
  centre panel hidden, the shown panel nearest the centre point takes its place, as the primary.

A snap point given for a panel (`snap`: "top", "centre" or "bottom" beside its neighbour, "left",
"centre" or "right" above or below one) is taken instead of the nearest.

Units: a monitor's size and the positions out are KDE's logical units; KDE's y grows downwards.
"""
from layout_geometry import cross, surface_point, wrap, yaw_pitch

DEAD_ZONE = 1 / 8   # of the shorter panel's height (rows) or the narrower one's width (above, below)
BESIDE = ("centre", "top", "bottom")   # side snap points, in the order a tie takes them
OVER = ("centre", "left", "right")     # snap points above or below


def wall(panel, eye, origin):
    """A panel on the flattened wall: (left, right, bottom, top). Left and right are degrees round
    the eye, growing to the right, 0 at yaw `origin` and the seam half a turn from it; bottom and
    top are heights in metres. `panel` is ft-screens' "get" (ft_layout.parse_get): its centre,
    axes x and y (and z), width "metres", "height" and "curve"."""
    z = panel.get("z") or cross(panel["x"], panel["y"])
    p = {"center": panel["center"], "axes": (panel["x"], panel["y"], z), "curve": panel.get("curve", 0)}
    w, h = panel["metres"], panel["height"]
    corners = [surface_point(p, u, v) for u in (-w / 2, w / 2) for v in (-h / 2, h / 2)]

    def across(point):  # degrees right of the origin
        return -wrap(yaw_pitch(tuple(a - b for a, b in zip(point, eye)))[0] - origin)

    mid = across(panel["center"])
    xs = [mid + wrap(across(c) - mid) for c in corners]   # unwrapped round its middle: whole across the seam
    ys = [c[1] for c in corners]
    return min(xs), max(xs), min(ys), max(ys)


def _mid_x(p):
    return (p["l"] + p["r"]) / 2


def _mid_y(p):
    return (p["b"] + p["t"]) / 2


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
        other = max(others, key=lambda q: overlap_x(s, q))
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
    if over:
        return max(over, key=lambda q: (overlap_x(p, q), -abs(_mid_x(q))))
    return max(base, key=lambda q: (overlap_x(p, q), -abs(_mid_x(q))))


def _beside(p, end, side, snaps, rects, out):
    """p beside `end` (at rects[end]), right of it (side 1) or left (-1), at its side snap point."""
    point = side_snap(p, end, snaps.get(p["name"]))
    ex, ey, ew, eh = rects[end["name"]]
    rects[p["name"]] = [ex + ew if side > 0 else ex - p["w"], side_y(point, ey, eh, p["h"]), p["w"], p["h"]]
    out[p["name"]] = ("beside", end["name"], point)


def _chain(first, members, snaps, rects, out):
    """Lay `members` side by side from `first`, already at rects[first], outwards both ways, each
    to the nearest beyond the one before it in the same row as it. Returns the row, left to right,
    and the members left out of it."""
    rest = [p for p in members if p is not first]
    row = [first]
    for side in (1, -1):
        end = first
        while True:
            beyond = [p for p in rest if side * (_mid_x(p) - _mid_x(end)) > 0 and same_row(p, end)]
            if not beyond:
                break
            p = min(beyond, key=lambda q: side * (_mid_x(q) - _mid_x(end)))
            rest.remove(p)
            _beside(p, end, side, snaps, rects, out)
            row.insert(len(row) if side > 0 else 0, p)
            end = p
    return row, rest


def _line(members, first, snaps, out):
    """Panels on one target side by side in order across, outwards both ways from `first`: their
    rects relative to first's."""
    members = sorted(members, key=_mid_x)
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


def _rest_on(local, x, up, under):
    """The y (of the group's top left, its members' rects `local` from x) that rests the group on
    the rects `under` (all of them below it, up; above it, below): the nearest one any member
    overlaps across, touching. None when it overlaps none."""
    ys = []
    for r in local:
        m = [x + r[0], 0, r[2], r[3]]
        for u in under:
            if _across(m, u):
                ys.append(u[1] - r[1] - r[3] if up else u[1] + u[3] - r[1])
    return (min(ys) if up else max(ys)) if ys else None


def _row_on(row, base, up, snaps, rects, placed, out):
    """Place one row above (up) or below the panels of `base`: each panel on its target, those on
    one target as a row of their own that snaps as one. Returns the targets used.

    A row of panels of different heights sits with the lowest of those over its target flush on it
    (the highest, below). One that would then hang into a panel already placed rests on whatever
    is highest under it instead, touching that. A row reaching across one already placed in this
    row goes further out, beside it."""
    groups = {}
    for p in row:
        groups.setdefault(target(p, base)["name"], []).append(p)
    by_name = {q["name"]: q for q in base}
    level = []
    # Nearest the centre first: one further out moves out of its way.
    for tname, members in sorted(groups.items(), key=lambda g: min(abs(_mid_x(p)) for p in g[1])):
        t = by_name[tname]
        first = min(members, key=lambda p: abs(_mid_x(p)))
        local = _line(members, first, snaps, out)
        x0 = min(r[0] for r in local.values())
        y0 = min(r[1] for r in local.values())
        local = {n: [r[0] - x0, r[1] - y0, r[2], r[3]] for n, r in local.items()}   # (from the top left)
        gw = max(r[0] + r[2] for r in local.values())
        point = over_snap((min(p["l"] for p in members), max(p["r"] for p in members)), t, base,
                          snaps.get(first["name"]))
        out[first["name"]] = ("above" if up else "below", tname, point)
        x = over_x(point, rects[tname][0], rects[tname][2], gw)
        outward = 1 if sum(_mid_x(p) for p in members) >= 0 else -1
        beside = None
        for _ in range(len(level) + 1):   # out of the way of this row's others, across
            n = next((n for n in level if _across([x, 0, gw, 0], rects[n])), None)
            if n is None:
                break
            beside = rects[n]
            x = beside[0] + beside[2] if outward > 0 else beside[0] - gw
        y = _rest_on(local.values(), x, up, [rects[tname]]) if beside is None else None
        if y is None or any(_hits([x + r[0], y + r[1], r[2], r[3]], rects[n])
                            for r in local.values() for n in placed):
            y = _rest_on(local.values(), x, up, [rects[n] for n in placed])
        if y is None:   # past everything: level with the one it went out beside
            gh = max(r[1] + r[3] for r in local.values())
            y = beside[1] + beside[3] - gh if up else beside[1]
        for p in members:
            r = local[p["name"]]
            rects[p["name"]] = [x + r[0], y + r[1], r[2], r[3]]
        placed += [p["name"] for p in members]
        level += [p["name"] for p in members]
    return set(groups)


def arrange(monitors, eye, centre, snaps=None):
    """The KDE layout of `monitors`: [{"name", "size": (w, h) logical, "panel": ft-screens' "get"
    of its panel or None, "hidden": bool}], seen from `eye` (world x, y, z), centred on the one
    named `centre`. `snaps`: {name: snap point} to take instead of the nearest.

    Returns {"positions": {name: (x, y)} with the top left at 0,0, "off": [names] (hidden or no
    panel), "primary": the centre panel used (another when it's hidden; None with none shown),
    "snaps": {name: ("beside" | "above" | "below", neighbour's name, snap point)}}."""
    snaps = snaps or {}
    by_name = {m["name"]: m for m in monitors}
    with_panel = [m for m in monitors if m.get("panel")]
    if not with_panel:
        return {"positions": {}, "off": [m["name"] for m in monitors], "primary": None, "snaps": {}}
    c = by_name.get(centre)
    origin_panel = (c if c and c.get("panel") else with_panel[0])["panel"]
    origin = yaw_pitch(tuple(a - b for a, b in zip(origin_panel["center"], eye)))[0]
    items = {}
    for m in with_panel:
        l, r, b, t = wall(m["panel"], eye, origin)
        items[m["name"]] = {"name": m["name"], "w": int(m["size"][0]), "h": int(m["size"][1]),
                            "l": l, "r": r, "b": b, "t": t}
    off = [m["name"] for m in monitors if not m.get("panel") or m.get("hidden")]
    shown = [items[m["name"]] for m in with_panel if not m.get("hidden")]
    if not shown:
        return {"positions": {}, "off": off, "primary": None, "snaps": {}}
    first = items.get(centre) if c and c.get("panel") else items[with_panel[0]["name"]]
    if first not in shown:   # the centre panel hidden: the shown one nearest its centre point
        near = [p for p in shown if same_row(p, first)] or shown
        first = min(near, key=lambda p: (abs(_mid_x(p) - _mid_x(first)), abs(_mid_y(p) - _mid_y(first))))
    rects = {first["name"]: [0, 0, first["w"], first["h"]]}
    out = {}
    centre_row, rest = _chain(first, shown, snaps, rects, out)
    placed = [p["name"] for p in centre_row]

    def nearest_in_row(p):
        return max(centre_row, key=lambda q: (overlap_x(p, q), -abs(_mid_x(q))))

    sides = {True: [], False: []}
    for p in rest:
        sides[_mid_y(p) > _mid_y(nearest_in_row(p))].append(p)
    for up, pending in sides.items():
        base = list(centre_row)
        while pending:
            seed = min(pending, key=lambda p: p["b"]) if up else max(pending, key=lambda p: p["t"])
            row = [seed]
            for p in row:   # (grows as it goes: everything in the same row as one in it)
                row += [q for q in pending if q not in row and same_row(p, q)]
            pending = [p for p in pending if p not in row]
            used = _row_on(row, base, up, snaps, rects, placed, out)
            base = [q for q in base if q["name"] not in used] + row
    x0 = min(r[0] for r in rects.values())
    y0 = min(r[1] for r in rects.values())
    return {"positions": {n: (r[0] - x0, r[1] - y0) for n, r in rects.items()}, "off": off,
            "primary": first["name"], "snaps": out}


def parked(positions, sizes, names):
    """`positions` with the monitors `names` added after the layout, one beside the next from the
    right edge of the one reaching furthest right, at its top: where the Frame's desktop keeps the
    outputs it leaves out (hidden screens, those pinned to a wrist), touching, out of the way.
    `sizes`: {name: (w, h)} logical."""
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
