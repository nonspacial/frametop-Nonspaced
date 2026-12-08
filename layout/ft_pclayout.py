"""A PC's KDE layout following VR (#19; decided in #9, the rule in #5): the PC's VR layout.

While Frametop streams a KDE PC (Frametop's build of Vibepollo), the PC's monitors are arranged
as their panels sit around you: the KDE layout rule (kde_layout.arrange), centred on the panel of
the PC's primary monitor (GLOSSARY.md: centre panel), over the PC's real monitors and Frametop's
virtual monitors there, in KDE's logical units (each monitor's pixels over its scale, as the PC
answers GET /api/frametop/monitors). The result goes to the PC on POST /api/frametop/layout with
the token Frametop already has for its monitors:

  {"real_monitors": BOOL, "monitors": {ID: {"x", "y"}}, "virtual": {CLIENT: {"x", "y"}},
   "off": [ID], "seq": N, "anchor": {"id": ID, "x", "y"}, "primary": ID|CLIENT, "hidden": [ID],
   "virtual_off": [CLIENT]}

final places in one frame, anchored on a real monitor ("anchor": its id and its place in the frame:
with the switch on the centre panel's monitor, the PC's primary; off, the desk's primary at its
desk place). The PC writes each place as given, at the anchor's live place plus its difference
from it, while a Frametop VR layout is in force (it keeps one that comes before, for its next
connect), and puts its own desk layout back when Frametop lets go. `real_monitors` is the host's "Let Frametop control NAME's displays" switch
(ft_hostmonitors.controls):
- on: every real monitor's place (by the id /api/display-devices gives) and the ones that are off
  in the VR layout (no panel here, or its panel disconnected), and each virtual monitor's place
  (by its panel's paired client). The places start at 0,0.
- off: only the virtual monitors (none: still sent, so the PC knows the real monitors are its own
  again), each placed against the real monitors' desk geometry (the GET's `desk`, the desk
  layout the PC recorded, never where a VR layout or a released plan left them), at its snap point
  on the monitor it's on or beside in VR (a row above or below one as a whole), so the whole
  desktop touches with no gaps. A virtual monitor above the top real one has a negative y there:
  KWin may then move the whole desktop to keep 0,0, which the anchor's live place accounts for.
`seq` grows with each send on the Frame's monotonic clock, and `boot` names the Frame's boot (its
boot id), so a clock that steps back or a reboot never makes a later send look older: the PC ignores
one older than the last it took from the same boot this session, and answers `"layout": "stale"`,
which is logged. A PC busy changing its layout (making a virtual monitor) answers 503 after waiting up
to 10 s, and is asked once more a second later; the request waits POST_TIMEOUT_S, longer than the PC
does.

Real monitors' sizes are what the PC's plan makes them (its resolved `wish`, even while a
monitor is still in its desk mode waiting for the plan's first stream; a size it refused isn't in
it), else as they are on the PC now. A virtual monitor's is its output's live mode, rotation and
scale when the PC has it (the GET's `frametop_clients` output in its `virtual_outputs`), else
(pending: not made yet) its stream's launch size at the scale the PC will give it; a layout sent with
one pending is sent again once the PC has made it (ft-layout remote pc-refresh). A stream started over
at another size (its size or mode set, or a route's size) leaves its old output live until the
replacement makes it anew, so that layout is sent again once the output or its mode has changed
(pc-refresh's `resized`).

A panel's monitor isn't in it while the panel has no place yet (not placed since it connected):
neither placed nor off, so it stays as it is. A panel the user hides puts its monitor away
(ft_hostmonitors.put_away, #23): a real one (the switch on) is off in the VR layout and the rest
close up, the joined panel nearest its place standing in for it as the centre if it was the centre
panel (kde_layout); a virtual one is left out and named in `virtual_off` (whatever the switch), so
the PC turns its output off while it still has one, and the monitors that close up over its place never
land on it; its stream stopped, its "Disconnect Monitor" has the PC let it go. Shown again, both come
back where they were. With the switch off a hidden real monitor's panel is laid out as if
shown (its stream goes on, slowly), and so is a panel desktopless mode hides.

ft_layout sends it once the panels are placed (connect, profile and desktop start, the headset
back on, a switch or size change), and when a PC display panel's move ends (ft-screens' "arrange
after a move", `ft-layout remote pc-layout N...`, for those panels' PCs). Nothing here stops a
stream: a PC that doesn't answer, isn't KDE or can't do it is logged and left as it is.

Panels joined in VR (edge snapping, #20: ft_joins) give the rule their snap points, as the
Frame's own screens' do, so KDE's snap point between two joined panels is the one they're snapped
at. The glow for a streamed PC panel's snap point comes from the same rule: kde_spot gives the
snap point the PC's layout takes for a proposed drop (ft-screens asks `ft-layout remote pc-spot`
for a PC display panel as it asks `kde-spot` for a desktop screen).
"""
import concurrent.futures
import math
import time

import ft_hostapi  # conf/, on ft_layout's path
import ft_hostmonitors
import kde_layout
from layout_geometry import panel_axes, turn_yaw

PATH = "/api/frametop/layout"
BUSY_RETRY_S = 1.0   # a PC busy changing its layout (503) is asked once more after this
# Longer than the PC's own wait: 10 s for its layout's turn behind a virtual monitor being made, then
# its write, check and rollback within Vibepollo's budget for them (16 s, manager_t::vr_write_budget),
# and a last kscreen-doctor run started within it (5 s); so its answer or its 503 arrives and the
# retry runs.
PC_LEASE_WAIT_S, PC_WRITE_BUDGET_S, PC_APPLY_S = 10.0, 16.0, 5.0
POST_TIMEOUT_S = PC_LEASE_WAIT_S + PC_WRITE_BUDGET_S + PC_APPLY_S + 4.0   # (35 s, with room for the network)
BOOT_ID = "/proc/sys/kernel/random/boot_id"
# The PC's scales for its virtual monitors (Vibepollo's virtual_display_scale.h), for its automatic one (-1).
SCALES = (100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500)


def is_virtual(d):
    """A display panel of one of Frametop's virtual monitors on the PC, not a window panel."""
    return d.get("app") == "monitor" and not d.get("window")


def connected_panels(host):
    """The host's connected display panels of its monitors, real or virtual, hidden or not."""
    return [d for d in host.get("displays", []) if not d.get("off") and (ft_hostmonitors.monitor_of(d) or is_virtual(d))]


def shown_panels(host):
    """The host's connected display panels of its monitors whose monitors are in the VR layout: all
    but those put away while hidden (ft_hostmonitors.put_away, #23)."""
    return [d for d in connected_panels(host) if not ft_hostmonitors.put_away(host, d)]


def primary_of(answer):
    """The PC's primary monitor's id for its centre panel, from its GET /api/frametop/monitors: the one
    of the desk layout it recorded (KDE, while one is), else the one now, so a primary turned off while
    its panel's hidden (#23), the PC having handed its primary on, is still it. None: no primary."""
    desk = answer.get("desk") if isinstance(answer.get("desk"), list) else None
    return next((m.get("id") for m in (desk if desk is not None else answer.get("monitors") or [])
                 if isinstance(m, dict) and m.get("id") and m.get("primary")), None)


def centre_panel(host, answer):
    """The host's centre panel (GLOSSARY.md) for ft-screens' swaps and slides (#50): (the display id
    of the panel of its primary monitor, or None: no primary, or no connected panel of it here, so
    Screen 1 is its panels' centre; [the display ids of its connected display panels]). `answer`:
    its GET /api/frametop/monitors, which says which monitor is primary, whatever its desktop: the
    one of the desk layout it recorded (KDE, while one is), else the one now, so hiding the centre
    panel, which turns its monitor off and the PC's primary to another (#23), leaves it the centre
    panel. Of two panels of the primary, the first shown; a hidden one is still the centre panel
    (hiding it hands KDE's primary on, not the centre)."""
    shown = connected_panels(host)
    primary = primary_of(answer)
    mine = [d for d in shown if primary and ft_hostmonitors.monitor_of(d) == primary]
    centre = next((d for d in mine if not d.get("hidden")), mine[0] if mine else None)
    return (centre["id"] if centre else None), [d["id"] for d in shown]


def applies(host):
    """Whether the host gets a VR layout: Frametop's build of Vibepollo with a connected display panel."""
    return host.get("kind", "vibepollo") == "vibepollo" and bool(shown_panels(host))


def auto_percent(w, h):
    """The PC's automatic scale for a virtual monitor (-1): about 864 logical pixels on the short edge."""
    ideal = min(w, h) * 100 / 864
    return min(SCALES, key=lambda p: (abs(p - ideal), p))


def virtual_scale(answer, client, w, h):
    """The scale the PC gives a virtual monitor of stream size w x h, as it does when it places
    one: its scale setting for them, else (0, keep the desktop's) its output's while it's on, else
    the one it had last, else 1."""
    info = answer.get("frametop_clients") or {}
    percent = info.get("scale_percent", 0)
    if isinstance(percent, int) and percent > 0:
        return percent / 100
    if percent == -1:
        return auto_percent(w, h) / 100
    me = (info.get("clients") or {}).get(client) or {}
    out = next((o for o in answer.get("virtual_outputs") or [] if me.get("output") and o.get("id") == me["output"]), None)
    if out and out.get("on") and out.get("scale"):
        return float(out["scale"])
    return float(me.get("retained_scale") or (out or {}).get("scale") or 1.0)


def boot():
    """The Frame's boot id (each send's `boot`: its seq counts on the monotonic clock of this boot), or
    None where it can't be read."""
    try:
        with open(BOOT_ID) as f:
            return f.read().strip() or None
    except OSError:
        return None


def next_seq():
    """A send's seq: microseconds on the monotonic clock, which never steps back within a boot."""
    return time.monotonic_ns() // 1000


def live_output(answer, client):
    """The PC's output of Frametop's virtual monitor `client` (its GET's `virtual_outputs` entry for
    the output `frametop_clients` gives it) while it's on with a mode; None: not made yet (pending)."""
    me = ((answer.get("frametop_clients") or {}).get("clients") or {}).get(client) or {}
    out = next((o for o in answer.get("virtual_outputs") or []
                if me.get("output") and isinstance(o, dict) and o.get("id") == me["output"]), None)
    mode = (out or {}).get("mode")
    if not out or not out.get("on") or not isinstance(mode, dict) or not mode.get("width") or not mode.get("height"):
        return None
    return out


def virtual_size(answer, client, d):
    """A virtual monitor's logical size in the VR layout and whether it's a guess: (size, pending).
    Its output's live mode, turned a quarter if it's sideways, over its live scale when the PC has it
    (the monitor the stream made may not be its panel's saved size); else its stream's launch size
    (ft_layout.stream_size) at the scale the PC will give it (virtual_scale), pending."""
    out = live_output(answer, client)
    if out:
        w, h = int(out["mode"]["width"]), int(out["mode"]["height"])
        if out.get("sideways"):
            w, h = h, w
        return logical(w, h, float(out.get("scale") or virtual_scale(answer, client, w, h))), False
    w, h = (max(2, int(v) // 2 * 2) for v in d.get("size", [2560, 1440]))
    return logical(w, h, virtual_scale(answer, client, w, h)), True


def pending_clients(host, answer, resized=None):
    """The clients of the host's shown virtual monitor panels whose monitors the PC hasn't made yet,
    and each of `resized` ({client: output_state before its stream started over at another size})
    whose output is still that one as it was: the replacement stream hasn't made it at its new size."""
    resized = resized or {}
    return {d["client"] for d in shown_panels(host)
            if is_virtual(d) and d.get("client") and (live_output(answer, d["client"]) is None
                                                       or output_state(answer, d["client"]) == resized.get(d["client"]))}


def output_state(answer, client):
    """[output id, width, height] of Frametop's virtual monitor `client`'s live output on the PC (its
    mode as listed, unturned), or None: none live. A stream started over at another size changes it."""
    out = live_output(answer, client)
    return [out["id"], int(out["mode"]["width"]), int(out["mode"]["height"])] if out else None


def logical(w, h, scale):
    """Pixels in KDE's logical units (rounded up, as KWin and the PC do)."""
    return math.ceil(w / scale - 1e-6), math.ceil(h / scale - 1e-6)


def real_size(host, m):
    """A real monitor's logical size in the VR layout: what the PC's plan makes it (its answer's
    `wish`, the plan as the PC resolved it: a mode and scale it will be in once the plan's first
    stream holds it, even if it's still in its desk mode now; a size the plan refused isn't in it),
    else its mode and scale on the PC now, else the stream size Frametop asks; turned a quarter,
    tall."""
    resolved = m.get("wish") if isinstance(m.get("wish"), dict) and m["wish"].get("on", True) else {}
    if isinstance(resolved.get("mode"), dict):
        mode, scale, as_shown = resolved["mode"], resolved.get("scale") or m.get("scale"), False
    elif m.get("on") and isinstance(m.get("mode"), dict):
        mode, scale, as_shown = m["mode"], resolved.get("scale") or m.get("scale"), False
    else:
        asked = ft_hostmonitors.wishes(host).get(m.get("id"), {}) if ft_hostmonitors.controls(host) else {}
        mode = asked.get("mode") or {}
        scale = asked.get("scale") or m.get("scale")
        as_shown = bool(mode) and not mode.get("refresh_mhz")   # a stream size: as the panel shows it
    w, h = int(mode.get("width") or 0), int(mode.get("height") or 0)
    if not w or not h:
        return None
    if m.get("sideways") and not as_shown:   # modes are listed unrotated
        w, h = h, w
    return logical(w, h, float(scale or 1.0))


def head_panel(g, anchor):
    """ft-screens' "get" (parse_get) of a panel, in the head frame of `anchor` (eye, heading)."""
    eye, heading = anchor
    turn = lambda v: turn_yaw(v, -heading)
    return dict(g, center=turn(tuple(c - e for c, e in zip(g["center"], eye))), x=turn(g["x"]), y=turn(g["y"]),
                z=turn(g["z"]), hand="none")


def saved_panel(d, size):
    """A remote display's panel where the layout file keeps it (head frame), or None: placed
    nowhere yet. size: (metres wide, high)."""
    if "pos" not in d:
        return None
    x, y, z = panel_axes(tuple(d.get("face", (0.0, 0.0))), float(d.get("roll", 0)))
    return {"center": tuple(d["pos"]), "x": x, "y": y, "z": z, "metres": size[0], "height": size[1],
            "curve": float(d.get("curve", 0)), "hand": "none"}


def monitors(host, answer, panels):
    """kde_layout.arrange's monitors for the host, in the PC's order (its real monitors as it
    lists them, then Frametop's virtual ones), and the centre (its primary monitor, primary_of's, as
    centre_panel has it: #23): ([monitor],
    centre, {name: the display id of its panel}). panels: {display id: its panel in the head
    frame, or None: no place yet}. A real monitor without a connected panel is off; one whose
    panel has no place yet is left out (unknown: neither placed nor off). One whose panels are all
    put away while hidden (#23) is off too, as hidden, at its panel's place if it has one, so a joined
    panel stands in for it if it's the centre; a virtual one is left out. Any other hidden panel is
    laid out as if shown: it still streams."""
    out, by_name = [], {}
    shown = connected_panels(host)
    centre = primary_of(answer)
    for m in answer.get("monitors") or []:
        mid = m.get("id")
        if not mid:
            continue
        mine = [d for d in shown if ft_hostmonitors.monitor_of(d) == mid]
        away = bool(mine) and all(ft_hostmonitors.put_away(host, d) for d in mine)
        placed = [d for d in mine if panels.get(d["id"])]
        if mine and not placed and not away:
            continue  # its panel isn't placed yet: unknown
        d = next((d for d in placed if not d.get("hidden")), placed[0] if placed else None)
        size = real_size(host, m) or (logical(*d["size"], float(m.get("scale") or 1.0)) if d and d.get("size") else None)
        if size is None:
            continue  # off, and nothing says its size: it stays as it is
        out.append({"name": mid, "size": size, "panel": panels[d["id"]] if d else None, "hidden": away})
        if d:
            by_name[mid] = d["id"]
    for d in shown:
        if not is_virtual(d) or not d.get("client") or not panels.get(d["id"]) or ft_hostmonitors.put_away(host, d):
            continue  # (not placed yet: unknown; put away: let go)
        size, pending = virtual_size(answer, d["client"], d)
        out.append({"name": d["client"], "size": size, "panel": panels[d["id"]], "hidden": False, "virtual": True,
                    "pending": pending})
        by_name[d["client"]] = d["id"]
    return out, centre, by_name


def joins(host, by_name):
    """The joins between the host's shown display panels (ft_joins: each entry's "join", "to" a
    display's id), for kde_layout.arrange_joined: {name: (name, rel, point)}. by_name: {monitor
    name: display id}, as monitors() gives it."""
    name_of = {d: n for n, d in by_name.items()}
    out = {}
    for d in connected_panels(host):
        j = d.get("join")
        if isinstance(j, dict) and d["id"] in name_of and name_of.get(j.get("to")) and j.get("to") != d["id"]:
            out[name_of[d["id"]]] = (name_of[j["to"]], j.get("rel"), j.get("point"))
    return out


def desk_rects(answer):
    """Where the real monitors are on the PC with the switch off: {id: (x, y, w, h)} for each one
    on, as the PC recorded its desk layout (its answer's `desk`: never where a VR layout or a plan
    let go of left them), else as they are now (no desk layout recorded: they are on it)."""
    out = {}
    desk = answer.get("desk")
    recorded = isinstance(desk, list)
    for m in desk if recorded else answer.get("monitors") or []:
        at = m.get("position")
        size = _desk_size(m) if recorded else real_size({}, m)
        if m.get("on") and isinstance(at, dict) and m.get("id") and size:
            out[m["id"]] = (int(at["x"]), int(at["y"]), *size)
    return out


def no_real_monitor(answer):
    """Whether the PC answered that it has no real monitor at all (a desktop of virtual outputs only,
    read fine: its `monitors` empty, and a desk recorded empty or none): its virtual monitors anchor
    the layout (K2). An answer that isn't one says nothing of the kind."""
    if not isinstance(answer, dict) or answer.get("monitors") != []:
        return False
    desk = answer.get("desk")
    return desk is None or desk == []


def _desk_size(m):
    """A desk layout entry's logical size: its recorded mode and scale, turned a quarter, tall."""
    mode = m.get("mode") if isinstance(m.get("mode"), dict) else {}
    w, h = int(mode.get("width") or 0), int(mode.get("height") or 0)
    if not w or not h:
        return None
    if m.get("sideways"):
        w, h = h, w
    return logical(w, h, float(m.get("scale") or 1.0))


def _beside(rect, w, h, side, point):
    x, y, rw, rh = rect
    return (x + rw if side > 0 else x - w, {"top": y, "centre": y + (rh - h) // 2, "bottom": y + rh - h}[point], w, h)


def _over(rect, w, h, up, point):
    x, y, rw, rh = rect
    return ({"left": x, "centre": x + (rw - w) // 2, "right": x + rw - w}[point], y - h if up else y + rh, w, h)


def _overlap(a, b):
    return a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]


def _touches(a, b):
    """Whether rectangles a and b share an edge of some length, not only a corner: KWin moves the
    pointer and windows across a shared edge, never across a corner."""
    ax, ay, aw, ah = a
    bx, by, bw, bh = b
    beside = (ax + aw == bx or bx + bw == ax) and min(ay + ah, by + bh) - max(ay, by) > 0
    over = (ay + ah == by or by + bh == ay) and min(ax + aw, bx + bw) - max(ax, bx) > 0
    return beside or over


def _row_anchor(snaps, name):
    """The panel a row of panels above or below another snaps by (kde_layout.row_spot's), for
    `name`: following the panels beside it to the one that's above or below; None in the centre row."""
    seen = set()
    while name in snaps and name not in seen:
        seen.add(name)
        kind, on, _ = snaps[name]
        if kind != "beside":
            return name
        name = on
    return None


def anchored(got, ms, answer):
    """{client: (x, y)} of anchored_rects' virtual monitors: their places in the body."""
    rects = anchored_rects(got, ms, answer)
    return {n: rects[n][:2] for n in (m["name"] for m in ms if m.get("virtual")) if n in rects}


def anchored_rects(got, ms, answer):
    """The virtual monitors' places with the real ones where the PC's desk layout has them (the
    switch off): each at its snap point on (or beside) the monitor the rule put it on (or beside),
    that monitor at its desk place (a real one) or placed first (a virtual one). A row above or
    below a monitor goes as one, at the snap point for the whole row's width, each panel at its
    place in the row (as kde_layout lays it out and the glow shows). One that would overlap a
    monitor there (a real one the rule left out, having no panel) goes on past it the same way,
    touching it. One whose chain reaches nothing goes beside the real monitor reaching furthest
    right, at its top. A row with a real monitor in it is fixed by that monitor's desk place: each
    other panel of it at its offset from that monitor in the row, both ways. Each virtual monitor
    placed shares an edge with another monitor (a corner isn't enough): one left touching only a
    corner goes beside its nearest neighbour in its row, past what's in the way. {name: (x, y, w, h)}
    of every monitor in the PC's desktop then, real (at their desk places) and virtual: what's sent, and
    what the glow shows (kde_spot)."""
    rects = desk_rects(answer)
    if not rects:
        # A PC read fine with no real monitor at all (only virtual outputs, K2): nothing to place them
        # against, so the virtual monitors go as the rule lays them out, their frame anchored on one of
        # them by the PC. Else (no answer, or real monitors none of them on), nothing.
        if no_real_monitor(answer):
            size = {m["name"]: m["size"] for m in ms}
            return {n: (x, y, *size[n]) for n, (x, y) in got["positions"].items() if n in size}
        return {}
    fixed = set(rects)
    size = {m["name"]: m["size"] for m in ms}
    virtual = [m["name"] for m in ms if m.get("virtual") and m["name"] in got["positions"]]
    pos, snaps = got["positions"], got["snaps"]
    end = max(rects, key=lambda n: (rects[n][0] + rects[n][2], -rects[n][1]))

    def clear(r, way):
        """r moved on along `way` ((1, 0) right, (0, -1) up...) past whatever it overlaps."""
        while True:
            hit = next((o for o in rects.values() if _overlap(r, o)), None)
            if hit is None:
                return r
            x, y, w, h = r
            if way[0]:
                x = hit[0] + hit[2] if way[0] > 0 else hit[0] - w
            else:
                y = hit[1] + hit[3] if way[1] > 0 else hit[1] - h
            r = (x, y, w, h)

    def place_row(anchor, seen):
        kind, on, point = snaps[anchor]
        up = kind == "above"
        members = [n for n in pos if _row_anchor(snaps, n) == anchor]
        under = place(on, seen | set(members))
        lo = min(pos[n][0] for n in members)
        width = max(pos[n][0] + size[n][0] for n in members) - lo
        held = next((n for n in members if n in fixed), None)
        if held:
            # the row as the rule laid it out, from where that real monitor is on the desk: x and y
            hx, hy = rects[held][:2]
            row = {n: (hx + pos[n][0] - pos[held][0], hy + pos[n][1] - pos[held][1], *size[n]) for n in members if n not in rects}
        else:
            x0 = _over(under, width, 0, up, point)[0]
            row = {n: (x0 + pos[n][0] - lo, under[1] - size[n][1] if up else under[1] + under[3], *size[n])
                   for n in members if n not in rects}
        # One move for the row's movable panels together, away from the monitor it's on, until none
        # of them overlaps another (each keeps its place in the row: the rule's, and the glow's), a
        # real monitor of the row that holds where it starts included.
        others = [r for k, r in rects.items() if k not in row]
        while True:
            need = max(((r[1] + r[3] - o[1]) if up else (o[1] + o[3] - r[1])
                        for r in row.values() for o in others if _overlap(r, o)), default=0)
            if need <= 0:
                break
            row = {n: (x, y - need if up else y + need, w, h) for n, (x, y, w, h) in row.items()}
        rects.update(row)
        # each one sharing an edge with another monitor, in the order the row goes out from its held one
        for n in sorted(row, key=lambda k: abs(pos[k][0] - pos[held or members[0]][0])):
            r = rects[n]
            if any(_touches(r, o) for k, o in rects.items() if k != n):
                continue
            near = min((k for k in members if k != n and k in rects), key=lambda k: abs(pos[k][0] - pos[n][0]), default=None)
            if near is None:
                continue
            side = 1 if pos[n][0] > pos[near][0] else -1
            nx, ny, nw, _ = rects[near]
            rects[n] = clear((nx + nw if side > 0 else nx - r[2], ny + pos[n][1] - pos[near][1], r[2], r[3]), (side, 0))

    def place(name, seen):
        if name in rects:
            return rects[name]
        w, h = size[name]
        anchor = _row_anchor(snaps, name)
        snap = snaps.get(name)
        if anchor is not None and snaps[anchor][1] not in seen and snaps[anchor][1] in pos:
            place_row(anchor, seen | {name})
            return rects[name]
        if snap is None or snap[0] != "beside" or snap[1] in seen or snap[1] not in pos:
            x, y, ew, _ = rects[end]
            rects[name] = clear((x + ew, y, w, h), (1, 0))
            return rects[name]
        _, on, point = snap
        under = place(on, seen | {name})
        side = 1 if pos[name][0] > pos[on][0] else -1
        rects[name] = clear(_beside(under, w, h, side, point), (side, 0))
        return rects[name]
    for n in virtual:
        place(n, {n})
    return rects


def _support(rects, name, members):
    """Where `name`, of the row `members`, sits in `rects` (anchored_rects): (above|below, the monitor whose
    edge it's on, left|centre|right, as _over places a row of that width there), or None: on no monitor's
    edge, or off every snap point (pushed past one in the way)."""
    r = rects.get(name)
    if r is None:
        return None
    best = None
    for o_name, o in rects.items():
        if o_name in members:
            continue
        overlap = min(r[0] + r[2], o[0] + o[2]) - max(r[0], o[0])
        kind = "above" if r[1] + r[3] == o[1] else "below" if o[1] + o[3] == r[1] else None
        if kind and overlap > 0 and (best is None or overlap > best[0]):
            best = (overlap, kind, o_name)
    if best is None:
        return None
    _, kind, under = best
    o = rects[under]
    row = [rects[n] for n in members if n in rects and (rects[n][1] + rects[n][3] == o[1] if kind == "above" else rects[n][1] == o[1] + o[3])]
    lo, hi = min(x[0] for x in row), max(x[0] + x[2] for x in row)
    point = next((p for p in ("left", "centre", "right") if _over(o, hi - lo, 0, kind == "above", p)[0] == lo), None)
    return (kind, under, point) if point else None


def put_away_clients(host):
    """The clients of the host's connected virtual monitor panels put away while hidden (#23): the
    body's `virtual_off`, so the PC turns off an output one still has."""
    return sorted(d["client"] for d in connected_panels(host)
                  if is_virtual(d) and d.get("client") and ft_hostmonitors.put_away(host, d))


def body_for(host, answer, panels, seq=None, reference=None):
    """The POST body for the host from its panels, or None: nothing shown to lay out (or, with
    the switch off, nothing of Frametop's to place). `reference`: Screen 1's pose in the head frame
    (else AHEAD), which the PC's wall is read from when its primary has no panel here (K3: only
    virtual panels), so their order in the layout file never changes KDE's."""
    body = _body_for(host, answer, panels, seq, reference)
    away = put_away_clients(host)
    if body is not None and away:
        body["virtual_off"] = away
    return body


def _body_for(host, answer, panels, seq, reference):
    ms, centre, by_name = monitors(host, answer, panels)
    seq = seq if seq is not None else next_seq()
    if not any(m["panel"] for m in ms):
        return None if ft_hostmonitors.controls(host) else {"real_monitors": False, "virtual": {}, "seq": seq}
    got = kde_layout.arrange_joined(ms, (0.0, 0.0, 0.0), centre, joins(host, by_name), reference or AHEAD)
    virtual = {m["name"] for m in ms if m.get("virtual")}
    if not ft_hostmonitors.controls(host):
        # Always sent, its virtual monitors or none: it's what tells the PC the real monitors are
        # its own again (the switch off mid-session), so it puts back the ones a VR layout moved.
        # Its frame is the desk layout's, anchored on the desk's primary monitor.
        placed = anchored(got, ms, answer)
        body = {"real_monitors": False, "virtual": {n: {"x": x, "y": y} for n, (x, y) in placed.items()}, "seq": seq}
        desk = desk_rects(answer)
        primary = next((m.get("id") for m in (answer.get("desk") if isinstance(answer.get("desk"), list)
                                              else answer.get("monitors") or []) if m.get("primary") and m.get("id") in desk), None)
        anchor = primary or next(iter(sorted(desk)), None)
        if anchor:
            body["anchor"] = {"id": anchor, "x": desk[anchor][0], "y": desk[anchor][1]}
        return body
    pos = got["positions"]
    x0, y0 = (min(p[0] for p in pos.values()), min(p[1] for p in pos.values())) if pos else (0, 0)
    body = {"real_monitors": True,
            "monitors": {n: {"x": x - x0, "y": y - y0} for n, (x, y) in pos.items() if n not in virtual},
            "virtual": {n: {"x": x - x0, "y": y - y0} for n, (x, y) in pos.items() if n in virtual},
            "off": [n for n in got["off"] if n not in virtual], "seq": seq}
    # those off for their hidden panels, not for having none (#23): while one is, the PC lets a
    # virtual monitor keep its desktop on, every real monitor off
    hidden = sorted(m["name"] for m in ms if m.get("hidden") and not m.get("virtual") and m["name"] in body["off"])
    if hidden:
        body["hidden"] = hidden
    # Its frame anchored on the centre panel's monitor (the PC's primary): the PC writes every
    # place relative to where that one is live, so KDE moving the whole desktop never mixes frames.
    anchor = got["primary"] if got["primary"] in body["monitors"] else next(iter(sorted(body["monitors"])), None)
    if anchor:
        body["anchor"] = {"id": anchor, **body["monitors"][anchor]}
    # The PC's primary (#23): the centre panel's monitor, or while it's hidden the one standing in
    # for it (kde_layout), by its id or a virtual monitor's client; the PC makes it KDE's primary and
    # checks it, and puts its own back with the desk layout.
    if got["primary"] in body["monitors"] or got["primary"] in body["virtual"]:
        body["primary"] = got["primary"]
    return body


ASK_S = 5.0   # how long a send waits for the PC's GET /api/frametop/monitors (its POST: POST_TIMEOUT_S)
# The reference for a PC's wall when its primary has no panel here and there's no Screen 1 (streams
# only): straight ahead of where the panels were placed from (the head frame's -Z).
AHEAD = {"center": (0.0, 0.0, -1.0), "x": (1.0, 0.0, 0.0), "y": (0.0, 1.0, 0.0), "z": (0.0, 0.0, 1.0),
         "metres": 1.0, "height": 0.5625, "curve": 0.0, "hand": "none"}


def send(host, panels, log, request=None, answer=None, centre=None, ask_timeout=ASK_S, post_timeout=POST_TIMEOUT_S,
         reference=None):
    """Sends the host its VR layout, made from its panels (`panels(host)`: {display id: panel in
    the head frame}, asked once the PC has answered). Only to a KDE PC (KScreen), on the instance of
    its displays (ft_hostmonitors.port_of). `answer`: its GET /api/frametop/monitors already (else
    asked here). `centre(host, answer)`, if given, runs once the PC has answered, whatever its
    desktop, or with None once it hasn't (asleep): ft_layout tells ft-screens the PC's centre panel
    (centre_panel), or only its panels. The clients of the virtual monitors it sized by a guess, the PC
    not having made them yet (pending_clients), when it took the layout (set(): none). `ask_timeout`: how
    long its GET waits (a sleeping PC holds a send up that long); `post_timeout`, its POST (shorter than
    POST_TIMEOUT_S: a busy PC isn't asked again, the next send has it). The PC is asked where its streams
    go (ft_hostmonitors.call). `reference()`, if given, is Screen 1's pose in the head frame (or None),
    asked once the PC has answered (body_for's). Never raises: what went wrong goes to log()."""
    if not applies(host):
        return set()
    request = request or ft_hostapi.request
    name = host.get("name") or host.get("address")
    told = False
    try:
        if answer is None:
            try:
                status, answer = ft_hostmonitors.ask(host, timeout=ask_timeout, request=request)
            except (OSError, ValueError):
                status, answer = 0, None
            if status != 200 or not isinstance(answer, dict):
                if centre is not None:
                    centre(host, None)
                return set()
        if centre is not None and isinstance(answer, dict):
            told = True
            centre(host, answer)
        if not isinstance(answer, dict) or answer.get("backend") != "kscreen":
            return set()  # no token, an older build, not KDE (Hyprland, Windows): no VR layout there
        body = body_for(host, answer, panels(host), reference=reference() if reference else None)
        if body is None:
            return set()
        frame_boot = boot()
        if frame_boot:
            body["boot"] = frame_boot
        for attempt in (1, 2):
            status, reply = ft_hostmonitors.call(host, "POST", PATH, body=body, timeout=post_timeout, request=request)
            if status != 503 or attempt == 2 or post_timeout < POST_TIMEOUT_S:
                break
            time.sleep(BUSY_RETRY_S)   # busy (a virtual monitor being made): once more, after it
        if status != 200:
            error = reply.get("error") if isinstance(reply, dict) else None
            log(f"{name}: KDE layout not changed: {error or f'it answered {status}'}")
            return set()
        if isinstance(reply, dict) and reply.get("layout") == "stale":
            log(f"{name}: KDE layout not taken: the PC has a newer one (stale, seq {body['seq']})")
            return set()
        placed = set(body.get("virtual") or {})
        return pending_clients(host, answer) & placed
    except (OSError, ValueError, KeyError, TypeError) as e:
        log(f"{name}: KDE layout not changed: {e}")
        if centre is not None and not told:
            centre(host, None)
        return set()


def send_all(hosts, panels, log, request=None, centre=None, ask_timeout=ASK_S, post_timeout=POST_TIMEOUT_S, reference=None):
    """send() to each host that gets one, all at once (each may wait for its PC, its GET up to
    `ask_timeout`, its POST `post_timeout`): {host name: the clients send() sized by a guess} for the
    hosts with any."""
    hosts = [h for h in {id(h): h for h in hosts}.values() if applies(h)]
    if not hosts:
        return {}
    with concurrent.futures.ThreadPoolExecutor(len(hosts)) as pool:
        sent = list(pool.map(lambda h: send(h, panels, log, request, centre=centre, ask_timeout=ask_timeout,
                                            post_timeout=post_timeout, reference=reference), hosts))
    return {h.get("name") or h.get("address"): got for h, got in zip(hosts, sent) if got}


def kde_spot(host, answer, panels, display_id, join=None, broken=(), reference=None):
    """Where the PC's KDE layout puts display panel `display_id` with its panel where `panels`
    has it (a proposed drop): (above|below, the display id of the panel it stands on or hangs
    from, left|centre|right), or None (in the centre row, not one of the host's monitors', or a
    real monitor's with the switch off: that one doesn't move). The glow on a streamed PC panel
    (#20's snap-point glow) shows it; a row of several panels over one monitor snaps as one
    (kde_layout.row_spot). `join`: the edge snap it has now (the display id it's snapped to, rel,
    point), in place of the one it's kept with; `broken`: the display ids whose joins to it won't
    hold where it would drop, left out as the drop leaves them. With the switch off, it's where the
    POST puts it (anchored_rects: against the desk layout, past a monitor in the way), on the monitor
    whose edge it's on there, at the snap point it's at there (none: at none). None as well when that
    monitor has no shown panel here: a real one with no panel, or a hidden one, has nothing to glow.
    `reference`: as body_for's."""
    ms, centre, by_name = monitors(host, answer, panels)
    name_of = {d: n for n, d in by_name.items()}
    name = name_of.get(display_id)
    if name is None or not any(m["panel"] for m in ms):
        return None
    if not ft_hostmonitors.controls(host) and not any(m["name"] == name and m.get("virtual") for m in ms):
        return None
    js = {n: j for n, j in joins(host, by_name).items() if n != name and not (by_name.get(n) in broken and j[0] == name)}
    if join and name_of.get(join[0]):
        js[name] = (name_of[join[0]], join[1], join[2])
    got = kde_layout.arrange_joined(ms, (0.0, 0.0, 0.0), centre, js, reference or AHEAD)
    spot = kde_layout.row_spot(got["snaps"], name)
    if spot and not ft_hostmonitors.controls(host):
        anchor = _row_anchor(got["snaps"], name)
        members = {n for n in got["positions"] if _row_anchor(got["snaps"], n) == anchor}
        spot = _support(anchored_rects(got, ms, answer), name, members)
    shown = {d["id"] for d in connected_panels(host) if not d.get("hidden")}
    return (spot[0], by_name[spot[1]], spot[2]) if spot and by_name.get(spot[1]) in shown else None
