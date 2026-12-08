"""Remote displays wait while the headset is off (docs/remote-displays.md, "While the headset is
off").

ft-screens watches SteamVR (screens/remoteaway.h) and runs `ft-layout remote away on` once the
headset has been off for ten seconds (or SteamVR says standby), and `remote away off` when it's
back on. Away, the stream of every connected remote display stops: the PC's sound no longer
plays in a headset nobody wears, nothing is encoded for nobody, and a PC whose monitors follow
its panels (ft_hostmonitors) puts them back at once, for whoever sat down at it. Back on, the
plans go out again, each KDE PC's VR layout goes from the panels' known or saved places before the
streams start (the PC keeps it for the connect they make, #19), the streams start, each panel where
it was, and the layout goes again once they're placed.

Each goes under the hide and show lock (ft_layout.shown_state), so a hide or show waits for it.
The panels stay connected in the layout throughout: `off` is the user's. ft-screens itself
starts no display's stream while the headset is off, so one connected or applied meanwhile
waits too, and starts here.

L is ft_layout (its layout, its socket to ft-screens, its stream helpers), passed in.
"""
import fcntl
import os

import ft_hostmonitors

# One at a time, in the order ft-screens said them. Each is an ft-layout of its own, and "on" can
# still be on its way to a PC (a slow network) when the headset is back on: without the wait, its
# "monitors back" could land after "off" sent the plans, and the PC would end with no plan.
LOCK = os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/tmp", "frametop-remote-away.lock")
WAKE_ASK_S = 1.0   # the headset back on: how long the layout sent before the streams waits for each PC's GET
# ...and for its POST, with no busy retry (shorter than ft_pclayout.POST_TIMEOUT_S, as a show's first send):
# one PC stalling holds no PC's streams up long; the send after placing is a whole one.
WAKE_POST_S = 5.0


def connected(L, layout):
    """[(number, host, display)] of the remote displays that are connected (not `off`), but those
    hidden with their monitors put away (ft_hostmonitors.streams, #23): no stream for them."""
    return [(n, h, d) for n, h, d in L.remote_displays(layout) if ft_hostmonitors.streams(h, d)]


def away(L):
    """The headset came off: the connected displays' streams stop (their panels come back where
    they were), and the PCs' monitors go back as they were."""
    on = connected(L, L.load_layout())
    try:
        sock = L.screens_socket()
        running = L.remotes_running(sock) or {}
        for n, _, d in on:
            if n in running:
                sock.ask(f"remote {n} stop")
                L.log(f"{d['id']}: stopped while the headset is off")
    except RuntimeError as e:
        L.log(f"not stopped now: {e}")
    ft_hostmonitors.put_back_all([h for _, h, d in on if ft_hostmonitors.monitor_of(d)], L.log)


def back(L):
    """The headset is back on: the PCs' monitors follow their panels again (their plans), each KDE PC's
    VR layout goes (ft_pclayout) from the panels' places ft-screens kept or the layout file has, before
    the streams start (spec #15: "when the headset goes on (before the streams start)"; the PC keeps it
    for the connect they make, and writes it once it has recorded the desk layout), then every
    connected display's stream starts and the layout goes again once they're placed, a correction for
    any panel placed anew. One whose panel ft-screens kept comes back where it was, one that runs
    already is left alone, and a new one is placed like the others."""
    layout = L.load_layout()
    on = connected(L, layout)
    away = [d["id"] for _, h, d in L.remote_displays(layout) if not d.get("off") and ft_hostmonitors.put_away(h, d)]
    if away:
        # hidden with their monitors put away: ft-screens keeps their places as ghosts, which a desktop
        # start with no head pose couldn't give it (#23); one it has stays
        try:
            sock = L.screens_socket()
            eye, heading = L.remote_anchor(sock, layout)
            L.place_remotes(sock, layout, L.native_count(layout), eye, heading, only=set(away), keep_parked=True)
        except RuntimeError as e:
            L.log(f"hidden displays not parked now: {e}")
    if not on:
        return
    L.sync_monitors([h for _, h, _ in on])
    # the layout as the panels were left, before any stream asks the PC for its connect (no refresh for a
    # virtual monitor not made yet: the send after placing has it). Every PC's streams wait for it, so a
    # PC asleep, gone or stalling holds them up WAKE_ASK_S and WAKE_POST_S at most, not a full GET's and
    # POST's wait or a busy PC's retry (Opus N1, Astra K5); one that missed it gets the send after placing.
    L.send_pc_layouts([h for _, h, _ in on], refresh=False, ask_timeout=WAKE_ASK_S, post_timeout=WAKE_POST_S)
    new = set()
    try:
        sock = L.screens_socket()
        for n, host, d in on:
            try:
                if L.start_remote(sock, n, host, d) == "ok":
                    new.add(d["id"])
            except L.NoAnswer:
                raise
            except RuntimeError as e:
                L.log(f"remote display {d.get('id')}: {e}")
        if new:
            eye, heading = L.remote_anchor(sock, layout)
            L.place_remotes(sock, layout, L.native_count(layout), eye, heading, only=new)
    except L.NoAnswer as e:
        L.log(f"not started now: {e}")
    except RuntimeError as e:
        L.log(f"not placed now: {e}")
    # Each KDE PC's layout again, the panels placed and the streams on their way: a panel placed anew
    # has its place now.
    L.send_pc_layouts([h for _, h, _ in on])


def command(L, args):
    """ft-layout remote away on|off. Under the hide and show lock too (L.shown_state), from loading the
    layout through the last send: a hide or show made meanwhile waits for it, then goes from what it
    left, so the headset back on never starts a stream, or sends a layout, for a panel hidden since it
    read the layout."""
    if args not in (["on"], ["off"]):
        raise RuntimeError("remote away on|off")
    with open(LOCK, "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        with L.shown_state():
            return away(L) if args == ["on"] else back(L)
