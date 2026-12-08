"""Panels joined in VR, kept in the layout file and in profiles (edge snapping: screens/edgesnap.h,
#20; GLOSSARY.md: joined, snap point).

A panel let go snapped to another's edge is joined to it, and ft-screens tells ft-layout:
  ft-layout join N TO REL POINT [N none ...]
N and TO are ft-screens' numbers (a desktop screen 1 up, a remote display 101 up); REL is where N
sits from TO (left, right, above, below) and POINT the snap point of TO's it's at (beside: top,
centre or bottom; above or below: left, centre or right). "N none": N isn't joined any more.

The entry of N (layout["screens"][N-1], or the remote display's) keeps it:
  "join": {"to": 2 | "desk-pc-oled", "rel": "right", "point": "top"}
"to" is the desktop screen's number, or the remote display's id (its number can change with the
hosts' list). Named layouts and profiles keep it with the panel's place (ft_layout's SPATIAL), so
opening one gives ft-screens the joins back (send, send_remote: `join N TO REL POINT`); a preset
places the panels its own way and joins none. `capture` takes ft-screens' joins as they are.

kde_joins gives the desktop screens' joins to the KDE layout rule (kde_layout.arrange_joined), so
KDE's snap point between two joined screens is the one they're snapped at in VR.
`count` is the desktop's screens (ft_layout.screen_count): the panels 1 to count are desktop
screens, the others remote displays.
"""
import math

import ft_layout as L

RELS = ("left", "right", "above", "below")
POINTS = {"left": ("top", "centre", "bottom"), "right": ("top", "centre", "bottom"),
          "above": ("left", "centre", "right"), "below": ("left", "centre", "right")}


def valid(join):
    """A join as an entry keeps it: {"to": a screen number or a remote display's id, "rel", "point"}."""
    if not isinstance(join, dict):
        return False
    to = join.get("to")
    good_to = (isinstance(to, int) and not isinstance(to, bool) and to >= 1) or (isinstance(to, str) and to != "")
    return good_to and join.get("rel") in RELS and join.get("point") in POINTS.get(join.get("rel"), ())


def entry_of(layout, n, count):
    """Panel n's entry in `layout` (made for a desktop screen that has none yet) and its name, or
    (None, None): no desktop screen or remote display n."""
    if 1 <= n <= count:
        screens = layout.setdefault("screens", [])
        while len(screens) < n:
            screens.append({})
        return screens[n - 1], f"screen {n}"
    for m, _, d in L.remote_displays(layout):
        if m == n:
            return d, f"remote display {d.get('id')}"
    return None, None


def ref(layout, n, count):
    """What an entry's "to" says for ft-screens' panel n: a desktop screen's number, a remote
    display's id; None: neither."""
    if 1 <= n <= count:
        return n
    return next((d.get("id") for m, _, d in L.remote_displays(layout) if m == n and d.get("id")), None)


def number(layout, to, count):
    """ft-screens' number for an entry's "to"; None: no such panel now."""
    if isinstance(to, int) and not isinstance(to, bool):
        return to if 1 <= to <= count else None
    return next((m for m, _, d in L.remote_displays(layout) if d.get("id") == to), None)


def parse(args):
    """[(n, (to, rel, point) or None)] from `N TO REL POINT` and `N none`, one after the other, or
    RuntimeError saying what's wrong."""
    out, k = [], 0
    usage = "usage: ft-layout join N TO left|right|above|below POINT [...], or N none"
    if not args:
        raise RuntimeError(usage)
    while k < len(args):
        if not args[k].isdigit():
            raise RuntimeError(f"join: no panel {args[k]!r}")
        n = int(args[k])
        if k + 1 < len(args) and args[k + 1] == "none":
            out.append((n, None))
            k += 2
            continue
        if k + 3 >= len(args) or not args[k + 1].isdigit():
            raise RuntimeError(usage)
        to, rel, point = int(args[k + 1]), args[k + 2], args[k + 3]
        if rel not in RELS or point not in POINTS[rel] or to == n:
            raise RuntimeError(f"join: {rel} {point} isn't a place and its snap point ({usage})")
        out.append((n, (to, rel, point)))
        k += 4
    return out


def keep(layout, n, join, count):
    """Panel n joined (to, rel, point) or not (None), in its entry; its name for the log."""
    entry, name = entry_of(layout, n, count)
    if entry is None:
        raise RuntimeError(f"join: no desktop screen or remote display {n}")
    to = ref(layout, join[0], count) if join else None
    if join and to is not None:
        entry["join"] = {"to": to, "rel": join[1], "point": join[2]}
        return f"{name}: joined {join[1]} of {join[0]} at its {join[2]}"
    entry.pop("join", None)
    return f"{name}: not joined" if not join else f"{name}: joined to {join[0]}, which the layout hasn't: not kept"


def command(args):
    changes = parse(args)
    # Held from the load to the save (Astra F6): a resize that breaks a join runs this beside screen-size
    # (or a window's size), and each saves the panels' list whole, so the later one would put the other's
    # change back.
    with L.editing_panels():
        layout = L.load_layout()
        count = L.screen_count(layout)
        said = [keep(layout, n, j, count) for n, j in changes]
        L.save_layout(layout)
    for s in said:
        L.log(s)


def told(layout, n, entry, count, custom=True):
    """ft-screens' `join` for panel n from its entry: `join N TO REL POINT`, or `join N none` (none
    kept, not a custom layout, or joined to a panel there's none of now)."""
    j = entry.get("join")
    to = number(layout, j["to"], count) if custom and valid(j) else None
    return f"join {n} {to} {j['rel']} {j['point']}" if to else f"join {n} none"


def send(sock, layout, count, custom=True):
    """Each desktop screen's join to ft-screens (custom: the layout's; a preset: none)."""
    for i in range(count):
        try:
            sock.ask(told(layout, i + 1, L.screen_entry(layout, i), count, custom))
        except RuntimeError as e:
            L.log(f"joins: {e}")   # an ft-screens from before join
            return


def send_remote(sock, layout, n, d, count):
    """Remote display n's join to ft-screens, as it's placed."""
    try:
        sock.ask(told(layout, n, d, count))
    except RuntimeError as e:
        L.log(f"remote display {d.get('id')}: join: {e}")


def live(sock):
    """ft-screens' joins now, {n: (to, rel, point)} (1-based), from `joins`; None: it didn't say
    (an ft-screens from before joins, or not running)."""
    try:
        reply = sock.ask("joins")
    except RuntimeError:
        return None
    if not isinstance(reply, str) or not reply.startswith("ok"):
        return None
    reply = reply.split()
    out = {}
    for word in reply[1:]:
        if word == "glow":
            break
        f = word.split(":")
        if len(f) == 4 and f[0].isdigit() and f[1].isdigit() and f[2] in RELS and f[3] in POINTS[f[2]]:
            out[int(f[0])] = (int(f[1]), f[2], f[3])
    return out


def capture(sock, layout, count):
    """ft-screens' joins as they are now into the entries (the desktop screens', and the remote
    displays' running). Left as they are if it doesn't say."""
    now = live(sock)
    if now is None:
        return
    import ft_hostmonitors   # (a display put away while hidden has no panel: its join stays as kept, #23)
    numbers = list(range(1, count + 1)) + [n for n, h, d in L.remote_displays(layout) if ft_hostmonitors.streams(h, d)]
    for n in numbers:
        keep(layout, n, now.get(n), count)


def kde_joins(layout, now, count):
    """The joins between the Frame's desktop screens, for the KDE layout rule: {i: (j, rel, point)}
    with 0-based screen indices. `now`: ft-screens' (live); None, the layout file's."""
    out = {}
    if now is None:
        now = {}
        for i in range(count):
            j = L.screen_entry(layout, i).get("join")
            if valid(j) and isinstance(j["to"], int):
                now[i + 1] = (j["to"], j["rel"], j["point"])
    for n, (to, rel, point) in now.items():
        if 1 <= n <= count and 1 <= to <= count and n != to:
            out[n - 1] = (to - 1, rel, point)
    return out


def parse_spot(args):
    """(n, pose [12], join (to, rel, point) or None, broken [m...], gen or None, curve or None) from
    `N POSE(12) [TO REL POINT] [broken M...] [curve R] [gen G]`, or RuntimeError."""
    usage = "usage: ft-layout kde-spot N POSE(12 numbers) [TO REL POINT] [broken M...] [curve R] [gen G]"
    if len(args) < 13 or not args[0].isdigit():
        raise RuntimeError(usage)
    try:
        pose = [float(v) for v in args[1:13]]
    except ValueError:
        raise RuntimeError(usage) from None
    rest, join, broken, gen, curve = args[13:], None, [], None, None
    if rest and rest[0].isdigit():
        if len(rest) < 3 or rest[1] not in RELS or rest[2] not in POINTS[rest[1]]:
            raise RuntimeError(usage)
        join, rest = (int(rest[0]), rest[1], rest[2]), rest[3:]
    while rest:
        word, rest = rest[0], rest[1:]
        if word == "broken":
            while rest and rest[0].isdigit():
                broken.append(int(rest[0]))
                rest = rest[1:]
            if rest and rest[0] not in ("gen", "broken", "curve"):
                raise RuntimeError(usage)
        elif word == "gen" and rest and rest[0].isdigit():
            gen, rest = int(rest[0]), rest[1:]
        elif word == "curve" and rest:
            try:
                curve = float(rest[0])
            except ValueError:
                raise RuntimeError(usage) from None
            if not (curve >= 0 and math.isfinite(curve)):
                raise RuntimeError(usage)
            rest = rest[1:]
        else:
            raise RuntimeError(usage)
    return int(args[0]), pose, join, broken, gen, curve


def kde_spot(sock, layout, n, pose, join, count, broken=(), gen=None, curve=None):
    """Where the KDE layout rule puts desktop screen n (1-based) dropped at `pose` (a 3x4's rows),
    joined by `join` or not, with the others where they are: `kdespot N TO above|below POINT` (the
    snap point on the screen its row stands on, or hangs from: kde_layout.row_spot), or `kdespot N
    none` (in the centre row, or nothing to go by). The whole rule, so a row of several panels over
    one screen snaps as one, as KDE will (#20). `broken`: the screens whose joins to n won't
    hold where it would drop (ft-screens' edgesnap::Holds, as the drop breaks them): left out, as
    they will be. `gen`: the question's, said back (`... gen G`) so ft-screens takes only the answer
    to its latest. `curve`: its radius as it drops (FitCurve's there; `pose` is where it drops with it),
    in place of the one it has now (#20)."""
    import kde_layout
    sizes = []
    for i in range(count):
        w, h = L.screen_pixels(layout, i)
        sc = L.screen_scale(layout, i) or 1.0
        sizes.append((math.ceil(w / sc - 1e-6), math.ceil(h / sc - 1e-6)))
    word = f"kdespot {n} none"
    try:
        g = L.parse_get(sock.ask(f"get {n}"))
    except (RuntimeError, ValueError, IndexError):
        g = None
    if g is not None and 1 <= n <= count:
        g.update(center=(pose[3], pose[7], pose[11]), x=(pose[0], pose[4], pose[8]), y=(pose[1], pose[5], pose[9]),
                 z=(pose[2], pose[6], pose[10]), hand="none")
        if curve is not None:
            g["curve"] = curve
        got = L.kde_arranged(sizes, layout, (n - 1, g, join, broken), sock)
        spot = kde_layout.row_spot(got["snaps"], n - 1) if got else None
        if spot:
            word = f"kdespot {n} {spot[1] + 1} {spot[0]} {spot[2]}"
    if gen is not None:
        word += f" gen {gen}"
    try:
        sock.ask(word)
    except RuntimeError as e:
        L.log(f"kde-spot: {e}")
    return word


def kde_spot_command(args):
    n, pose, join, broken, gen, curve = parse_spot(args)
    layout = L.load_layout()
    kde_spot(L.screens_socket(), layout, n, pose, join, L.screen_count(layout), broken, gen, curve)
