"""A PC's KDE layout following VR (#19; decided in #9, the rule in #5): the PC's VR layout.

While Frametop streams a KDE PC (Frametop's build of Vibepollo), the PC's monitors are arranged
as their panels sit around you: the KDE layout rule (kde_layout.arrange), centred on the panel of
the PC's primary monitor (GLOSSARY.md: centre panel), over the PC's real monitors and Frametop's
virtual monitors there, in KDE's logical units (each monitor's pixels over its scale, as the PC
answers GET /api/frametop/monitors). The result goes to the PC on POST /api/frametop/layout with
the token Frametop already has for its monitors:

  {"monitors": {ID: {"x", "y"}}, "virtual": {CLIENT: {"x", "y"}}, "off": [ID]}

absolute positions for each real monitor (by the id /api/display-devices gives) and each virtual
monitor (by its panel's paired client), and the real monitors without a shown panel, which are
off in the VR layout. The PC writes it as given while a Frametop VR layout is in force (it keeps
one that comes before, for its next connect), and puts its own desk layout back when Frametop
lets go. Real monitors follow only with "Let Frametop control NAME's displays" on
(ft_hostmonitors); without it the PC keeps them at their desk places and only the virtual
monitors follow.

ft_layout sends it after each monitor plan (sync_monitors: connect, profile and desktop start,
the headset back on before the streams start), and when a remote panel's move ends (ft-screens'
"arrange after a move", `ft-layout remote pc-layout`). Nothing here stops a stream: a PC that
doesn't answer, isn't KDE or can't do it is logged and left as it is.

Panels joined in VR (edge snapping, #20: ft_joins) give the rule their snap points, as the
Frame's own screens' do, so KDE's snap point between two joined panels is the one they're snapped
at. The glow for a streamed PC panel's snap point comes from the same rule: kde_spot gives the
snap point the PC's layout takes for a proposed drop (ft-screens asks `ft-layout remote pc-spot`
for a PC display panel as it asks `kde-spot` for a desktop screen).
"""
import concurrent.futures
import math

import ft_hostapi  # conf/, on ft_layout's path
import ft_hostmonitors
import kde_layout
from layout_geometry import panel_axes, turn_yaw

PATH = "/api/frametop/layout"
# Vibepollo's virtual display scales (virtual_display_scale.h), for its automatic one (-1).
SCALES = (100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500)


def is_virtual(d):
    """A display panel of one of Frametop's virtual monitors on the PC (Vibepollo's Remote
    Monitor), not a window panel."""
    return d.get("app") == "monitor" and not d.get("window")


def shown_panels(host):
    """The host's connected display panels of its monitors, real or virtual."""
    return [d for d in host.get("displays", []) if not d.get("off") and (ft_hostmonitors.monitor_of(d) or is_virtual(d))]


def applies(host):
    """Whether the host gets a VR layout: Frametop's build of Vibepollo with a connected display panel."""
    return host.get("kind", "vibepollo") == "vibepollo" and bool(shown_panels(host))


def auto_percent(w, h):
    """Vibepollo's automatic virtual display scale (-1): about 864 logical pixels on the short edge."""
    ideal = min(w, h) * 100 / 864
    return min(SCALES, key=lambda p: (abs(p - ideal), p))


def virtual_scale(answer, client, w, h):
    """The scale the PC gives a virtual monitor of stream size w x h, as its composition does
    (private_display.cpp's owned_client_scale): the setting's, else (0, keep the desktop's) its
    output's while it's on, else the one it had last, else 1."""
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


def logical(w, h, scale):
    """Pixels in KDE's logical units (KWin rounds up)."""
    return math.ceil(w / scale - 1e-6), math.ceil(h / scale - 1e-6)


def real_size(host, m):
    """A real monitor's logical size in the VR layout: the mode and scale the monitor plan gives
    it (with the switch on), else its own; turned a quarter, tall."""
    wish = ft_hostmonitors.wishes(host).get(m.get("id"), {}) if ft_hostmonitors.controls(host) else {}
    mode = wish.get("mode") or m.get("mode") or {}
    w, h = int(mode.get("width") or 0), int(mode.get("height") or 0)
    if not w or not h:
        return None
    as_shown = bool(wish.get("mode")) and not wish["mode"].get("refresh_mhz")  # a stream size: as the panel shows it
    if m.get("sideways") and not as_shown:   # modes are listed unrotated
        w, h = h, w
    return logical(w, h, float(wish.get("scale") or m.get("scale") or 1.0))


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
    lists them, then Frametop's virtual ones) and the centre (its primary monitor): ([monitor],
    centre, {name: the display id of its panel}). panels: {display id: its panel in the head frame,
    or None}. A real monitor without a connected panel, or whose panels are hidden, is off."""
    out, by_name = [], {}
    shown = shown_panels(host)
    centre = None
    for m in answer.get("monitors") or []:
        mid = m.get("id")
        if not mid:
            continue
        mine = [d for d in shown if ft_hostmonitors.monitor_of(d) == mid]
        with_panel = [d for d in mine if panels.get(d["id"])]
        d = next((d for d in with_panel if not d.get("hidden")), with_panel[0] if with_panel else None)
        size = real_size(host, m) or (logical(*d["size"], float(m.get("scale") or 1.0)) if d and d.get("size") else None)
        if size is None:
            continue  # off, and nothing says its size: it stays as it is
        out.append({"name": mid, "size": size, "panel": panels.get(d["id"]) if d else None,
                    "hidden": bool(d and d.get("hidden"))})
        if d:
            by_name[mid] = d["id"]
        if m.get("primary") and centre is None:
            centre = mid
    for d in shown:
        if not is_virtual(d) or not d.get("client"):
            continue
        w, h = (int(v) // 2 * 2 for v in d.get("size", [2560, 1440]))  # as its stream asks (ft_layout.stream_size)
        scale = virtual_scale(answer, d["client"], w, h)
        out.append({"name": d["client"], "size": (round(w / scale), round(h / scale)), "panel": panels.get(d["id"]),
                    "hidden": bool(d.get("hidden")), "virtual": True})
        by_name[d["client"]] = d["id"]
    return out, centre, by_name


def joins(host, by_name):
    """The joins between the host's shown display panels (ft_joins: each entry's "join", "to" a
    display's id), for kde_layout.arrange_joined: {name: (name, rel, point)}. by_name: {monitor
    name: display id}, as monitors() gives it."""
    name_of = {d: n for n, d in by_name.items()}
    out = {}
    for d in shown_panels(host):
        j = d.get("join")
        if isinstance(j, dict) and d["id"] in name_of and name_of.get(j.get("to")) and j.get("to") != d["id"]:
            out[name_of[d["id"]]] = (name_of[j["to"]], j.get("rel"), j.get("point"))
    return out


def body_for(host, answer, panels):
    """The POST body for the host from its panels, or None: nothing shown to lay out. With the
    host's "monitors" switch off, only its virtual monitors: their places from its primary
    monitor's (the centre panel's) put onto where that monitor is on the PC, which keeps its real
    monitors at their desk places."""
    ms, centre, by_name = monitors(host, answer, panels)
    if not any(m["panel"] and not m["hidden"] for m in ms):
        return None
    got = kde_layout.arrange_joined(ms, (0.0, 0.0, 0.0), centre, joins(host, by_name))
    virtual = {m["name"] for m in ms if m.get("virtual")}
    pos = got["positions"]
    if not ft_hostmonitors.controls(host):
        at = next((m.get("position") for m in answer.get("monitors") or [] if m.get("id") == got["primary"]), None)
        dx, dy = (at["x"] - pos[got["primary"]][0], at["y"] - pos[got["primary"]][1]) if at and got["primary"] in pos else (0, 0)
        moved = {n: {"x": x + dx, "y": y + dy} for n, (x, y) in pos.items() if n in virtual}
        return {"virtual": moved} if moved else None   # (nothing of Frametop's to place there)
    return {"monitors": {n: {"x": x, "y": y} for n, (x, y) in pos.items() if n not in virtual},
            "virtual": {n: {"x": x, "y": y} for n, (x, y) in pos.items() if n in virtual},
            "off": [n for n in got["off"] if n not in virtual]}


def send(host, panels, log, request=None):
    """Sends the host its VR layout, made from its panels (`panels(host)`: {display id: panel in
    the head frame}, asked once the PC has answered). Only to a KDE PC (KScreen). Never raises:
    what went wrong goes to log()."""
    if not applies(host):
        return
    request = request or ft_hostapi.request
    name = host.get("name") or host.get("address")
    try:
        status, answer = ft_hostmonitors.ask(host, timeout=10.0, request=request)
        if status != 200 or not isinstance(answer, dict) or answer.get("backend") != "kscreen":
            return  # no token, an older build, not KDE (Hyprland, Windows): no VR layout there
        body = body_for(host, answer, panels(host))
        if body is None:
            return
        status, answer = request(host["address"], "POST", PATH, body=body, timeout=20.0,
                                 port=ft_hostmonitors.port_of(host))
        if status != 200:
            error = answer.get("error") if isinstance(answer, dict) else None
            log(f"{name}: KDE layout not changed: {error or f'it answered {status}'}")
    except (OSError, ValueError, KeyError, TypeError) as e:
        log(f"{name}: KDE layout not changed: {e}")


def send_all(hosts, panels, log, request=None):
    """send() to each host that gets one, all at once (each may wait for its PC)."""
    hosts = [h for h in {id(h): h for h in hosts}.values() if applies(h)]
    if not hosts:
        return
    with concurrent.futures.ThreadPoolExecutor(len(hosts)) as pool:
        list(pool.map(lambda h: send(h, panels, log, request), hosts))


def kde_spot(host, answer, panels, display_id, join=None, broken=()):
    """Where the PC's KDE layout puts display panel `display_id` with its panel where `panels`
    has it (a proposed drop): (above|below, the display id of the panel it stands on or hangs
    from, left|centre|right), or None (in the centre row, or not one of the host's monitors').
    The glow on a streamed PC panel (#20's snap-point glow) shows it; a row of several panels
    over one monitor snaps as one (kde_layout.row_spot). `join`: the edge snap it has now (the
    display id it's snapped to, rel, point), in place of the one it's kept with; `broken`: the
    display ids whose joins to it won't hold where it would drop, left out as the drop leaves them."""
    ms, centre, by_name = monitors(host, answer, panels)
    name_of = {d: n for n, d in by_name.items()}
    name = name_of.get(display_id)
    if name is None or not any(m["panel"] for m in ms):
        return None
    js = {n: j for n, j in joins(host, by_name).items() if n != name and not (by_name.get(n) in broken and j[0] == name)}
    if join and name_of.get(join[0]):
        js[name] = (name_of[join[0]], join[1], join[2])
    spot = kde_layout.row_spot(kde_layout.arrange_joined(ms, (0.0, 0.0, 0.0), centre, js)["snaps"], name)
    return (spot[0], by_name[spot[1]], spot[2]) if spot and by_name.get(spot[1]) else None
