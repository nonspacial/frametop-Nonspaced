#!/usr/bin/env python3
"""ft-layout: the Frametop screens' sizes and where they float around you.

Two desktop backends (BACKEND in ~/.config/frametop.conf):
  screens    (default) ft-screens, our own compositor (screens): each screen
             is its own SteamVR panel with its own resolution and size in metres. ft-layout
             places them directly through ft-screens' control socket (@ft_screens).
  gamescope  the old path: every screen one size (at most 1920x1080 worth of pixels),
             panels owned by the SteamVR dashboard, so ft-layout floats each one with
             `vrcmd --dock-overlay` and the pointer helper carries it into place.

The layout is relative to your head when it's applied: its position and the direction
you face (yaw only), like a recenter. It lives in ~/.config/frametop-layout.json:
  {"auto": true,                      arrange when the desktop starts
   "mode": "preset" | "custom",
   "preset": {"kind": "arc" | "flat", "rows": 1, "distance": 2.0, "gap": 0.05, "height": 0},
   "primary": 2,                      the screen with the taskbar (1-based; default: the biggest)
   "layouts": {"Work": [{"pos": ..., "face": ..., "roll": ..., "metres": ..., "curve": ...,
                         "pin": ..., "size": [w, h], "curve_radius": 0}, ...]},   named layouts:
                                      each screen's place (SPATIAL) and, with ft-screens, its
                                      resolution and the curve radius set by hand
   "active": "Work",                  the named layout the custom arrangement came from
   "profiles": {"Work": {"hidden": [3], "windows": [...]}},   what a named layout opens too
                                      (docs/profiles.md): screens hidden on their own, and the
                                      apps' windows (ft-floatd's "windows")
   "default_profile": "Work",         the profile the desktop starts with (FT_PROFILE overrides)
   "visibility": {"mode": "always",   ft-screens: always | dashboard (only with the SteamVR
                  "wrist_angle": 60,    dashboard open) | gesture (while you look at a controller)
                  "gesture_hand": "left", "gesture_angle": 20},   | toggle (hidden until shown);
                                      wrist_angle: a pinned screen shows while you see its front
                                      within this many degrees
   "screens": [{"size": [w, h], "metres": 3.6,        ft-screens: pixels, and width in VR
                "curve": 0,                           ft-screens: cylinder radius in metres, 0 = flat
                "curve_radius": 1.5,                  ft-screens: the radius it's curved at, set by
                                                      hand (metres); 0 or absent: its distance
                                                      from your head when it's curved
                "pin": {"hand": "left", "rel": [12]},  ft-screens: riding on that controller
                                                      (left | right), or on the headset (head)
                "scale": 1.0,                         KWin output scale (1.0 = 100%)
                "hidden": true,                       ft-screens: hidden on its own, whatever the
                                                      visibility mode (ft-layout hide N)
                "pos": [x, y, z], "face": [yaw, pitch], "roll": 0,   custom layout
                "join": {"to": 2, "rel": "right", "point": "top"},   ft-screens: edge-snapped in VR
                                                      to screen 2 (a remote display: its id),
                                                      right of it at its top edge (ft_joins.py)
                "rotation": "normal" | "left" | "right"}, ...],      gamescope only
   "panel_size": [w, h],              gamescope: last measured panel size
   "hosts": [{"name": "desk-pc", "address": "192.0.2.20", ft-screens: other machines' displays
              "direct": ["10.35.78.20"],          its Steam Link dongle on the Frame's hotspot
              "route": "auto",                    auto (the dongle when it answers) | network |
                                                          dongle (only; ft-stream reads both)
              "mic": false,                       send the Frame's microphone to it (needs
                                                          Frametop's Vibepollo on Windows; ft-stream)
              "input": false,                     use its own keyboard and mouse in Frametop while
                                                          the headset is worn: true, "keyboard" or
                                                          "mouse" (host_input.py; needs Frametop's
                                                          Vibepollo on Linux; ft-stream)
              "clipboard": false,                 share copied text and images with it both
                                                          ways (needs Vibepollo; ft-stream)
              "displays": [{"id": "desk-pc-oled",         (docs/remote-displays.md), each a panel
                            "client": "frametop-1",       streamed by ft-stream: its paired client,
                            "app": "display:{GUID}",      what it streams (display:DEVICE, monitor:
                                                          a Vibepollo Remote Monitor, primary, or
                                                          an app's name: Desktop for Sunshine),
                            "port": 48089,                its Sunshine instance's HTTP port, when
                                                          not 47989 (a Mac runs one per display)
                            "label": "OLED", "size": [5120, 1440], "fps": 60, "bitrate": 50000,
                            "metres": 1.8, "curve": 0, "pin": ..., "hidden": true,
                            "off": true,                  disconnected: no stream, no panel
                            "pos": ..., "face": ..., "roll": 0}]}]}   as a screen's
Remote displays are screens 101 and up, in the order they're listed. Without a place of their
own they go in a row above the screens. A profile keeps the ones connected when it was saved,
like its apps: their places and hidden state by id (profiles[NAME]["remote"]). Opening it, or
arranging while it's the one in use, connects each whose host answers and puts it there; the
others stay as they are.
Custom positions: x right, y up, -z forward from the head, in metres; face = the
direction you look to see the screen's front straight on, in degrees, relative to your
heading; roll = the panel turned about its front, counterclockwise as you see it.
Presets: "arc" hinges the screens edge to edge around you, each turned to face you
(like monitors on a desk); "flat" puts them on one flat wall facing forward. Screen 1
is top left, then left to right.

Usage (on the Frame host; Frametop Settings calls it too):
  ft-layout apply [--wait SECONDS]   arrange every screen; --wait is for desktop start:
                                     wait for the screens, skip if "auto" is off
  ft-layout reset                    recenter after the 3-second countdown (Meta+Shift+R,
                                     screen reset button, or mapped button). With ft-screens,
                                     everything in the room moves in one piece, each panel
                                     where you have it among the others; Keep in View ends;
                                     apps and streams stay.
                                     apply or use NAME puts each panel back in its layout.
  ft-layout capture                  save the current arrangement as the custom layout: each
                                     screen as it sits round where your head was at the last
                                     apply, use or reset (SteamVR needs no room for it)
  ft-layout save NAME                save it as a named layout too, and use that; with the
                                     desktop's apps and hidden screens, as a profile
  ft-layout use NAME                 switch to a named layout, arrange the screens in it, and
                                     open its apps (moving open windows, nothing closed)
  ft-layout start [--wait SECONDS]   desktop start: the profile in FT_PROFILE or default_profile,
                                     or else as apply --wait
  ft-layout open NAME                a profile's launcher entry: use it, or start the desktop in it
  ft-layout default NAME|none        the profile the desktop starts with
  ft-layout layouts                  list the named layouts (* = the one in use)
  ft-layout rename OLD NEW | delete NAME
  ft-layout launchers                write each profile's launcher entry again (and drop stale ones)
  ft-layout plan                     print the arrangement as JSON (no VR needed)
  ft-layout scale                    per-screen scale, positions (as the screens are around
                                     you), and primary to KWin; run in Frametop's container (as
                                     ft-screens runs it), it does that on the host, which runs
                                     `scale --within SECONDS`: ended at that deadline
  ft-layout screen-args              ft-screens' --screen arguments for the session script
  ft-layout remote-view              the primary screen's place in the workspace, for the VNC bridge
  ft-layout toggle                   hide or show all screens (ft-screens)
  ft-layout desktopless on|off|toggle|status|sources
                                     desktopless mode (docs/desktopless.md): the screens and the
                                     displays of the PCs in it hide, each app window is a panel of its own
  ft-layout desktopless frame on|off      the Frame's own desktop in the mode (in by default)
  ft-layout desktopless host NAME on|off  a PC in the mode (out by default)
  ft-layout hide N|all               hide a screen on its own (it stays hidden whatever the
  ft-layout show N|all               visibility mode or the hotkey say), or show it again
  ft-layout hidden                   the screens hidden on their own
  ft-layout pin all|N left|right|head|dashboard|tiled  pin screens to a wrist, your head, or the
                                     SteamVR dashboard as they are, or onto its tiles; unpin all|N
  ft-layout remote list              the remote displays, their numbers and their streams' state
  ft-layout remote monitors ADDRESS  the host's displays (Vibepollo's /api/display-devices, JSON)
  ft-layout remote auth ADDRESS [--login | --user USER --password-stdin]
                                     sign in to a Mac's built-in Screen Sharing (ft-appless auth)
  ft-layout remote add HOST ADDRESS APP [--size WxH] [--fps F] [--bitrate KBPS] [--label TEXT]
                     [--port PORT] [--login | --pin]
                                     a display of a host (pairs its client with the host's token
                                     first, or with --login, with the Web UI login read from stdin
                                     as two lines: a Sunshine instance on PORT, or with --pin, a
                                     PIN printed as "PIN NNNN: ..." to type in on the host, which
                                     it waits up to 3 minutes for: any Moonlight host; APP
                                     apple:virtual, apple:virtual@1, apple:virtual@2 or
                                     apple:physical is a Mac's built-in Screen Sharing, with --login
                                     its macOS login) -> its id
  ft-layout remote set ID size=WxH|fps=F|bitrate=KBPS|label=TEXT|app=APP|metres=M|
                          mode=WxH@MHZ|own|scale=0.5..4|own|direct.size=WxH|direct.fps=F|
                          direct.bitrate=KBPS|network.size=WxH|network.fps=F|network.bitrate=KBPS|
                          kb_layout=...|keymap=... ...
                                     mode: the resolution and refresh (mHz) its monitor is put in,
                                     on a host with monitors=on; scale: its monitor's scale there;
                                     direct.* / network.*: per-route stream settings (empty resets)
  ft-layout remote host NAME route=auto|network|dongle direct=ADDRESS[,ADDRESS]|none mic=on|off
                             input=on|off|keyboard|mouse clipboard=on|off windows=PORT|off
                             monitors=on|off kb_layout=...|keymap=...
                                     how a host's streams reach it (they start over), whether
                                     the Frame's microphone goes to it, and whether its keyboard
                                     and mouse come to Frametop, or one of them (both within 3 s,
                                     no restart);
                                     windows: its Frametop windows instance (ft-layout window);
                                     monitors: while one of its display panels streams, the PC
                                     turns off each monitor with no connected panel here and puts
                                     the others in their panel's mode (Frametop's Vibepollo)
  ft-layout remote connect ID...     start their streams again (and keep them on)
  ft-layout remote disconnect ID...  stop their streams and panels until connected again
  ft-layout remote pc-layout [N...]  (ft-screens) remote panels N moved, or their streams went live:
                                     their KDE PCs' layouts follow where their panels are, at
                                     their outputs' live sizes (ft_pclayout; all: no N)
  ft-layout remote pc-centre N...    (an older ft-screens) remote panels N went live with their
                                     PC's centre panel unknown: the PC asked which is its
                                     primary, and ft-screens told (`centre`), nothing else sent
  ft-layout remote pc-refresh NAME... [--resized=JSON]  (ft-layout's own) a KDE PC's layout went
                                     with a virtual monitor the PC hadn't made yet, sized by a guess
                                     (or, --resized, one whose stream started over at another size):
                                     sent again once the PC has made it, with its size there (30 s at most)
  ft-layout remote pc-spot N POSE(12) [TO REL POINT] [broken M...] [curve R] [gen G]
                                     (ft-screens) remote panel N dropped at POSE: its PC's KDE
                                     snap point, for the glow, as kde-spot's for a desktop screen
  ft-layout remote away on|off       the headset went off, or back on (ft-screens runs it): the
                                     connected displays' streams stop and the PCs' monitors go
                                     back as they were, or the streams start again
  ft-layout remote remove ID         stops it and unpairs its client (the host stays), unless
                                     another panel of the host uses that client
  ft-layout remote cancel-pin        ends a remote add --pin that waits for its PIN (ft_pinpair)
  ft-layout remote kwin-windows HOST a KDE PC's open windows, from its KWin Window Stream
                                     (ft_kwinwindows), as {"client", "windows"} JSON
  ft-layout remote kwin-add HOST WINDOW [--label TEXT] [--size WxH] [--client NAME]
                                     that window (KWin's id) as a panel in front of you, with the
                                     pairing of one of the host's displays -> its id
  ft-layout remote kwin-size N WxH METRES
                                     (ft-screens) the PC resized panel N's window: keep its size
  ft-layout screen-size N WxH METRES (ft-screens) desktop screen N's edge set its resolution:
                                     KWin's output gets it, and the layout keeps it and the width
  ft-layout join N TO REL POINT [N none ...]
                                     (ft-screens) panel N was let go joined to panel TO (edge
                                     snapping): REL left|right|above|below of it, at its snap point
                                     POINT; or N isn't joined any more. Kept in N's entry (ft_joins)
  ft-layout kde-spot N POSE(12) [TO REL POINT] [broken M...] [curve R] [gen G]
                                     (ft-screens) desktop screen N dragged to POSE (a 3x4's rows),
                                     snapped there or not: where the KDE layout rule would put it, told
                                     back as `kdespot N TO above|below POINT` or `kdespot N none` (its
                                     glow on the screen under it; ft_joins), with `gen G` if asked;
                                     broken: screens whose joins to N won't hold there, left out;
                                     curve: its radius as it drops there (FitCurve's)
  ft-layout curve-radius N RADIUS    (ft-screens) panel N's bar menu set its curve radius (metres,
                                     0: automatic): kept for that screen or remote display
                                     (ft_curveradius)
  ft-layout window list HOST         a PC's app windows (its Frametop windows instance: the host's
                                     "windows" port, docs/remote-displays.md)
  ft-layout window apps HOST         the desktop apps it can start
  ft-layout window catalog HOST      both, with the windows' panels, as one JSON line (frunner)
  ft-layout window open HOST ADDRESS [--size WxH]
                                     that window as a panel of its own in front of you (its own
                                     output on the PC, WxH: the window's size, at most
                                     1920x1200, by default)
  ft-layout window launch HOST APP [--size WxH]
                                     starts the app (an id from "window apps") as a panel
  ft-layout window close ID          the panel goes and the window goes back on the PC
  ft-layout window drop N M U V FX FY
                                     window panel N (a screen number) goes back onto its PC's
                                     display M, at U, V of the way across and down it, held at
                                     FX, FY of the window (0 to 1; ft-screens, window drag)
  ft-layout window pull N U V [SEQ]  the window at U, V of PC display N becomes a panel, and
                                     with SEQ (ft-screens' number for the pull) ft-screens is
                                     told ("pulled N FX FY SEQ"): its laser carries it on
  ft-layout window resize N WxH METRES
                                     window panel N's window gets WxH pixels and the panel
                                     METRES wide: its stream starts over at that size (ft-screens,
                                     a corner dragged)
  ft-layout window scale N SCALE     window panel N's window is drawn at that scale (1.5: 150%) in the
                                     same pixels, kept for its app's next window (ft-screens, its
                                     bar's menu and Meta+scroll)
  ft-layout streams start|stop       streams only: the connected remote displays without the
                                     desktop (ft-screens with no KWin or Plasma); stop ends
                                     only that, never a running desktop
"""
import concurrent.futures
import contextlib
import fcntl
import hashlib
import json
import math
import os
import re
import shutil
import signal
import socket
import subprocess
import sys
import threading
import time

LAYOUT_PATH = os.path.expanduser("~/.config/frametop-layout.json")
CONF_PATH = os.path.expanduser("~/.config/frametop.conf")
# Where the screens were last arranged from (save_anchor): state, not a setting, so a reset,
# which leaves the layout file alone, can keep it current.
ANCHOR_PATH = os.path.expanduser("~/.local/state/frametop/layout-anchor.json")
VRCMD = "/opt/steamvr/bin/linuxarm64/vrcmd"
HELPER = "\0ft_pointer_helper"
SCREENS = "\0ft_screens"
# One ft-layout at a time (and one pending reset: LOCK_PATH + ".reset-delay"). In the runtime
# directory, not /tmp, where another user could put a link there first.
LOCK_PATH = os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/tmp", "ft-layout.lock")
# `scale` waits this long for another ft-layout to finish, where the others give way at once: it's
# what ft-screens runs after the screens moved or one changed its resolution, and one dropped left
# KWin's outputs where they were, a wider screen lying over its neighbours (2026-11-29).
SCALE_LOCK_WAIT = 20.0
# `scale` from Frametop's container goes to the host (scale_from_container, #60): the host run's own deadline
# (`scale --within`: its lock wait and kscreen-doctor runs, with room), how long the container waits for it
# (longer: the host's ends first), held while one is on its way, and asked for again meanwhile.
HOST_SCALE_WITHIN = 80.0
HOST_SCALE_TIMEOUT = 90.0
HOST_SCALE_DEADLINE_EXIT = 124   # the host run's exit at its deadline (as coreutils' timeout); ft-layout's own are 0-2
HOST_SCALE_PENDING = LOCK_PATH + ".host"
HOST_SCALE_AGAIN = LOCK_PATH + ".host-again"
FLOAT = "\0frametop_float"  # ft-floatd: the apps' windows (profiles)
# Streams only (FT_STREAMS_ONLY=1 in the session): ft-screens runs without KWin and Plasma, so
# it shows the remote displays and no screens of the desktop. The session script keeps this
# file while it runs, so every ft-layout run then knows.
STREAMS_ONLY_PATH = os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/tmp", "frametop-streams-only")
# Quick Access alone (session/quickaccess.sh: ft-screens --quick-only, while the desktop is closed)
# answers on ft-screens' socket too, but under a process name of its own, so it isn't the desktop.
QUICK_ONLY_NAME = "ft-quickaccess"
# The sizes Display Settings offers for a screen and Remote Displays for a stream: (w, h, what).
# ft-screens has no pixel limit; portrait screens are just tall.
SCREEN_RESOLUTIONS = [(1920, 1080, ""), (2560, 1440, ""), (3840, 2160, "4K"), (2560, 1080, "ultrawide"),
                      (3440, 1440, "ultrawide"), (4096, 1152, "32:9 ultrawide"), (5120, 1440, "super ultrawide"),
                      (1920, 1200, "16:10"), (2560, 1600, "16:10"), (1080, 1920, "portrait"),
                      (1440, 2560, "portrait"), (2160, 3840, "portrait 4K")]
REPO = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
sys.path.insert(0, os.path.join(REPO, "conf"))
import ft_conf  # noqa: E402  (frametop.conf's grammar, docs/config.md)
import ft_store  # noqa: E402  (JSON files read and written safely)
import ftipc  # noqa: E402  (questions to the datagram sockets)
import fthost  # noqa: E402  (commands on the SteamOS host, from the container)
sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import layout_geometry  # noqa: E402  (where the screens go, as pure math)
import kde_layout  # noqa: E402  (the KDE layout from where the panels are, as pure math)
import host_input  # noqa: E402  (a host's "input": which of its keyboard and mouse it lends)
import ft_remotekeys  # noqa: E402  (a Mac display's kb_layout and keymap, for ft-appless)
import ft_routes  # noqa: E402  (a remote display's own stream settings per route)
import ft_windowscale  # noqa: E402  (a PC app window's scale)
from layout_geometry import (  # noqa: E402, F401  (re-exported: ft_floatd and the tests use them here)
    chain as _chain,
    cross,
    direction,
    dot,
    normalize,
    panel_axes,
    preview_panel,
    relative_pose,
    surface_point,
    to_anchor,
    turn_yaw,
    yaw_pitch,
)
from layout_geometry import wrap as _wrap  # noqa: E402
LAUNCHERS = os.path.expanduser("~/.local/share/applications")  # a profile's launcher entry each
DEFAULT_PANEL = (1.18, 0.664)  # gamescope: a floating 16:9 dashboard panel, measured on the Frame
PIXELS_PER_METRE = 800         # ft-screens: a new screen's default size in VR (1920 px: 2.4 m)
# controllers: when controllers' lasers work the screens (always | outside_games | dashboard).
# in_games: during a VR game, "always" hides the screens unless the dashboard is open (hide),
# or leaves them up (visible).
VISIBILITY = {"mode": "always", "wrist_angle": 60, "gesture_hand": "left", "gesture_angle": 20,
              "controllers": "outside_games", "in_games": "hide"}
SPATIAL = ("pos", "face", "roll", "metres", "curve", "pin", "join")  # what a named layout keeps of a screen
# (its join: the panel it's edge-snapped to in VR and the snap point, ft_joins.py)
# ... and of a desktop screen with ft-screens, its resolution too: an edge of it sets that live
# (ft_screensize.py), so opening the profile has to bring it back with the width it goes with.
# Its curve's radius set by hand too ("curve_radius"; 0, automatic, is kept as well, so a profile
# saved with an automatic curve brings that back).
SCREEN_KEPT = SPATIAL + ("size", "curve_radius")
# ... and of a remote display, its curve's radius set by hand (its bar menu's slider, ft_curveradius).
REMOTE_KEPT = SPATIAL + ("curve_radius",)
DEFAULTS = {"auto": True, "mode": "preset",
            "preset": {"kind": "arc", "rows": 1, "distance": 2.0, "gap": 0.05, "height": 0.0},
            "screens": [], "panel_size": list(DEFAULT_PANEL), "hosts": []}
REMOTE_FIRST = 101  # ft-screens' remote screens (screens/remote.h)
REMOTE_MAX = 16
REMOTE_PIXELS_PER_METRE = 2400  # a new remote display's width in VR (5120 px: 2.1 m), at least 1 m
GAMESTREAM_PORT = 47989  # a host's HTTP port, where ft-stream reaches it
WEB_UI_PORT = 47990  # Vibepollo's Web UI: a host answers there when it's up
APPLE_PORT = 5900  # macOS High Performance Screen Sharing (screensharingd, TCP/UDP)
STREAM = os.path.join(REPO, "stream", "build", "ft-stream")
APPLESS = os.path.join(REPO, "stream", "build", "ft-appless")
RESET_TIMER = os.path.join(REPO, "layout", "countdown", "build", "ft-reset-timer")


def log(*args):
    print(*args, flush=True)


# ---------------------------------------------------------------- config

def read_conf():
    return ft_conf.read(CONF_PATH)


def backend():
    return "gamescope" if read_conf().get("BACKEND", "screens") == "gamescope" else "screens"


def streams_only():
    """Whether Frametop runs only its remote displays (no desktop): STREAMS_ONLY_PATH."""
    return os.path.exists(STREAMS_ONLY_PATH)


def quick_only():
    """Whether what answers on ft-screens' socket is Quick Access alone (no desktop, no streams)."""
    return subprocess.run(["pgrep", "-x", QUICK_ONLY_NAME], capture_output=True).returncode == 0


def native_count(layout=None):
    """The desktop's screens ft-screens shows: none when it runs streams only."""
    return 0 if streams_only() else screen_count(layout)


def screen_count(layout=None):
    """ft-screens: the configured screens; gamescope: SCREENS."""
    if backend() == "screens":
        return max(1, len((layout or load_layout()).get("screens", [])))
    try:
        return max(1, int(read_conf().get("SCREENS", "2")))
    except ValueError:
        return 2


# frametop-layout.json is there but doesn't read: it's kept as it is, with a copy next to it, and
# nothing is saved over it.
LayoutFileError = ft_store.StoreError


class Layout(dict):
    """A layout as load_layout() read it: .base is what it was then, so save_layout() writes only
    the keys changed since, over whatever another program saved meanwhile."""
    base = None


def _why_not(saved):
    """Why the saved layout can't be used (or saved over), or None."""
    if not isinstance(saved, dict):
        return "it isn't a JSON object"
    return None if isinstance(saved.get("preset", {}), dict) else '"preset" isn\'t an object'


def read_layout_file():
    """The saved layout as it is in the file, None when there's none. LayoutFileError (after a
    copy is kept) when it isn't a JSON object with an object "preset"."""
    return ft_store.load_json_strict(LAYOUT_PATH, None, _why_not)


def _with_defaults(saved):
    layout = json.loads(json.dumps(DEFAULTS))
    if saved:
        layout.update({k: v for k, v in saved.items() if k != "preset"})
        layout["preset"].update(saved.get("preset", {}))
    if backend() == "screens" and not layout.get("screens"):
        layout["screens"] = [{"size": [1920, 1080], "metres": 1920 / PIXELS_PER_METRE}]
    return layout


def load_layout():
    """The saved layout over DEFAULTS. A file that doesn't read gives the defaults, said once on
    stderr; saving is refused until it's fixed (save_layout)."""
    layout = Layout(_with_defaults(ft_store.load_json(LAYOUT_PATH, None, _why_not, who="ft-layout")))
    layout.base = json.loads(json.dumps(layout))
    return layout


_MISSING = object()


def save_layout(layout):
    """Write layout to frametop-layout.json, under a lock so writers take turns: a layout from
    load_layout() writes only the keys it changed, over the file as it is now (another program's
    changes to other keys stay); any other dict is written whole. A file that doesn't read is
    never written over: LayoutFileError. Written to a temp file of its own, flushed to disk and
    renamed (ft_store), so a reader never sees half a file."""
    with ft_store.locked(LAYOUT_PATH):   # .frametop-layout.json.lock; 10 s, then LayoutFileError
        current = read_layout_file()   # LayoutFileError: refused
        base = getattr(layout, "base", None)
        out = dict(layout)
        if current is not None and base is not None:
            out = _with_defaults(current)
            for k in set(layout) | set(base):
                if layout.get(k, _MISSING) != base.get(k, _MISSING):
                    if k in layout:
                        out[k] = layout[k]
                    else:
                        out.pop(k, None)
        ft_store.write_json(LAYOUT_PATH, out, indent=2, newline=False)
    if isinstance(layout, Layout):
        layout.base = json.loads(json.dumps(layout))


def save_on_the_way(layout):
    """save_layout for what arranging notes down on the way (remote display numbers, the panel
    size, the profile a start uses): when the file doesn't read or stays locked, that's logged
    and the arranging goes on; the file stays as it is."""
    try:
        save_layout(layout)
        return True
    except LayoutFileError as e:
        log(f"layout not saved: {e}")
        return False


def screen_entry(layout, i):
    screens = layout.get("screens", [])
    return screens[i] if i < len(screens) else {}


def screen_scale(layout, i):
    return float(screen_entry(layout, i).get("scale", 1.0))


def screen_pixels(layout, i):
    w, h = screen_entry(layout, i).get("size", [1920, 1080])
    return int(w), int(h)


def screen_metres(layout, i):
    w, _ = screen_pixels(layout, i)
    return float(screen_entry(layout, i).get("metres", w / PIXELS_PER_METRE))


ROLL = {"normal": 0.0, "left": 90.0, "right": -90.0}


def screen_rotation(layout, i):
    if backend() == "screens":
        return "normal"  # portrait screens are simply tall
    r = screen_entry(layout, i).get("rotation", "normal")
    return r if r in ROLL else "normal"


def screen_size(layout, i, panel_size=None):
    """A screen's size in VR (width, height) in metres."""
    if backend() == "screens":
        w, h = screen_pixels(layout, i)
        m = screen_metres(layout, i)
        return m, m * h / w
    w, h = panel_size or layout.get("panel_size") or DEFAULT_PANEL
    return (h, w) if screen_rotation(layout, i) != "normal" else (w, h)


def primary_screen(layout):
    """0-based index of the screen with the taskbar: the chosen one, or the biggest."""
    n = screen_count(layout)
    p = layout.get("primary")
    if isinstance(p, int) and 1 <= p <= n:
        return p - 1
    return max(range(n), key=lambda i: screen_pixels(layout, i)[0] * screen_pixels(layout, i)[1])


# ---------------------------------------------------------------- geometry
# The pure math (head frame, vectors, the screens' rows) is layout_geometry's, re-exported here.
# Replacing one of those names here (a test's patch) doesn't reach plan() or preview_panel(),
# which call layout_geometry's own: patch layout_geometry instead.

def plan(layout, count, panel_size=None):
    """Screen poses in the head frame: [{"pos": (x, y, z), "face": (yaw, pitch), "roll": deg}]."""
    if count <= 0:
        return []  # streams only: no screens of the desktop
    sizes = [screen_size(layout, i, panel_size) for i in range(count)]
    rolls = [ROLL[screen_rotation(layout, i)] for i in range(count)]
    return layout_geometry.place(layout, sizes, rolls)


# ---------------------------------------------------------------- preview (Display Settings)
# Everything in the layout's head frame: where you stood, and the way you faced, when the
# screens were last arranged (the "anchor", saved then in ANCHOR_PATH). A panel is its centre, its axes (x
# right, y up, z out of its front) and size; a curved one is a cylinder of radius "curve"
# round its front, its centre line where the flat one would be (screens/vr.cpp OnSurface).

def inferred_anchor(layout, g):
    """(eye, heading) the screens were arranged from, worked out from screen 1's pose now
    (parse_get) and where the layout puts it; None if it's pinned to a hand."""
    if g["hand"] != "none":
        return None
    t = plan(layout, screen_count(layout))[0]
    heading = yaw_pitch(tuple(-c for c in g["z"]))[0] - t["face"][0]
    return tuple(c - v for c, v in zip(g["center"], turn_yaw(t["pos"], heading))), heading


def save_anchor(eye, heading):
    """Where the screens were arranged from, for Display Settings' preview (which works it
    out from screen 1 without it, so a failed write only logs)."""
    try:
        ft_store.write_json(ANCHOR_PATH, {"eye": [round(v, 4) for v in eye], "heading": round(heading, 2)},
                            indent=None, newline=False)
    except OSError as e:
        log(f"couldn't save where the screens were arranged from: {e}")


def stored_anchor():
    try:
        with open(ANCHOR_PATH) as f:
            a = json.load(f)
        eye = tuple(float(v) for v in a["eye"])
        return (eye, float(a["heading"])) if len(eye) == 3 else None
    except (OSError, ValueError, TypeError, KeyError):
        return None


def clear_anchor():
    """At desktop start: the screens start over, so where they were arranged from is unknown
    until they're arranged again (the preview works it out from screen 1 meanwhile)."""
    try:
        os.remove(ANCHOR_PATH)
    except FileNotFoundError:
        pass
    except OSError as e:
        log(f"couldn't forget where the screens were arranged from: {e}")


def planned_panels(layout, count, displays=None):
    """The screens where the layout puts them (and, given displays, the remote displays that
    are on), as preview panels in the head frame."""
    out = []
    for i, t in enumerate(plan(layout, count)):
        w, h = screen_size(layout, i)
        entry = screen_entry(layout, i)
        out.append({"kind": "screen", "label": str(i + 1), "center": tuple(t["pos"]),
                    "axes": panel_axes(t["face"], t["roll"]), "width": w, "height": h,
                    "curve": float(entry.get("curve", 0) or 0), "hidden": bool(entry.get("hidden"))})
    for (n, host, d), t in zip(displays or [], plan_remotes(layout, count, displays or [])):
        if t is None or d.get("off"):
            continue
        w, h = remote_size(d)
        out.append({"kind": "remote", "label": remote_label(host, d), "center": tuple(t["pos"]),
                    "axes": panel_axes(t["face"], t["roll"]), "width": w, "height": h,
                    "curve": float(d.get("curve", 0) or 0), "hidden": bool(d.get("hidden"))})
    return out


def remote_label(host, d):
    return " ".join(filter(None, (host.get("name"), d.get("label") or d.get("id"))))


def read_room(ask, layout, windows=()):
    """What ft-screens shows now, through ask(text) -> reply or None: the head and every
    panel (screens, the floating windows given as [(panel, title)], connected remote
    displays) in world coordinates. None if ft-screens doesn't answer."""
    def get(n):
        reply = ask(f"get {n}")
        return parse_get(reply) if reply and reply.startswith("ok") else None
    reply = ask("screens")
    if not reply or not reply.startswith("ok"):
        return None
    head = ask("head")
    f = head.split() if head and head.startswith("ok") else []
    room = {"head": (tuple(map(float, f[1:4])), float(f[4])) if len(f) >= 5 else None, "panels": []}
    for i in range(int(reply.split()[1])):
        g = get(i + 1)
        if g:
            room["panels"].append({"kind": "screen", "label": str(i + 1), "number": i + 1, "pose": g,
                                   "hidden": bool(screen_entry(layout, i).get("hidden"))})
    by_number = {n: (host, d) for n, host, d in remote_displays(layout)}
    # Each one ft-screens shows, live or not: one connecting or lost still has its panel there.
    reply = ask("remotes") or ""
    for item in reply.split()[2:] if reply.startswith("ok") else []:
        try:
            n = int(item.split(":")[0])
        except ValueError:
            continue
        g = get(n)
        host, d = by_number.get(n, ({}, {"label": f"remote {n}"}))
        if g:
            room["panels"].append({"kind": "remote", "label": remote_label(host, d), "number": n, "pose": g,
                                   "hidden": bool(d.get("hidden"))})
    for n, title in windows:
        g = get(n)
        if g:
            room["panels"].append({"kind": "window", "label": title, "number": n, "pose": g, "hidden": False})
    return room


def preview(layout, room=None):
    """Display Settings' preview: {"live", "head": {"x", "y", "z", "yaw", "tracked"},
    "panels": [...], "planned": [...]} in the head frame (see preview_panel). Live (room from
    read_room): the panels where they are now, and the screens where the layout puts them as
    "planned". Otherwise the layout's screens and remote displays. The head is where you are
    ("tracked"), or with no head pose, where the screens were arranged from."""
    count = screen_count(layout)
    if not room or not room["panels"]:
        eye = (0.0, 0.0, 0.0)
        return {"live": False, "head": {"x": 0.0, "y": 0.0, "z": 0.0, "yaw": 0.0, "tracked": False}, "panels": [],
                "planned": [preview_panel(p, eye) for p in planned_panels(layout, count, remote_displays(layout))]}
    anchor = stored_anchor()
    if anchor is None:
        first = next((p["pose"] for p in room["panels"] if p["kind"] == "screen" and p["number"] == 1), None)
        anchor = (inferred_anchor(layout, first) if first else None) or room["head"]
    if anchor is None:
        return preview(layout)  # nothing to place the room by (screen 1 on a hand, the headset off)
    if room["head"]:
        eye = to_anchor(room["head"][0], anchor)
        yaw = _wrap(room["head"][1] - anchor[1])
    else:
        eye, yaw = (0.0, 0.0, 0.0), 0.0
    panels = []
    for p in room["panels"]:
        g = p["pose"]
        panels.append({"kind": p["kind"], "label": p["label"], "hidden": p["hidden"],
                       "center": to_anchor(g["center"], anchor),
                       "axes": tuple(to_anchor(g[k], anchor, point=False) for k in ("x", "y", "z")),
                       "width": g["metres"], "height": g["height"], "curve": g["curve"]})
    return {"live": True, "head": {"x": round(eye[0], 4), "y": round(eye[1], 4), "z": round(eye[2], 4),
                                   "yaw": round(yaw, 2), "tracked": bool(room["head"])},
            "panels": [preview_panel(p, eye, yaw) for p in panels],
            "planned": [preview_panel(p, eye, yaw) for p in planned_panels(layout, count)]}


class NoAnswer(RuntimeError):
    """The other side isn't there or didn't reply (as opposed to replying with an error)."""


class Socket:
    """Request/reply over an abstract datagram socket (ft-screens or the pointer helper)."""

    def __init__(self, address, what):
        self.address, self.what = address, what
        self.client = ftipc.Client()

    def ask(self, text, timeout=10.0):
        reply = self.client.ask(self.address, text, timeout)
        if reply is None:
            raise NoAnswer(f"{self.what} didn't answer ({self.client.why})")
        if not reply.startswith("ok"):
            raise RuntimeError(reply)
        return reply

    def close(self):
        self.client.close()


# ---------------------------------------------------------------- ft-screens

def screens_socket():
    return Socket(SCREENS, "ft-screens (the desktop's compositor) isn't running or")


def screen_args(layout=None):
    layout = layout or load_layout()
    args = []
    for i in range(screen_count(layout)):
        w, h = screen_pixels(layout, i)
        metres, s = screen_metres(layout, i), screen_scale(layout, i)
        value = f"{w}x{h}@{metres:.3f}"
        if abs(s - 1.0) > 1e-3:
            value += f"x{s:g}"
        args.append(f"--screen {value}")
    return " ".join(args)


def visibility(layout):
    v = dict(VISIBILITY)
    v.update(layout.get("visibility", {}))
    return v


def send_visibility(sock, layout):
    v = visibility(layout)
    sock.ask(f"visibility {v['mode']}")
    sock.ask(f"wrist {float(v['wrist_angle']):.1f}")
    sock.ask(f"gesture {v['gesture_hand']} {float(v['gesture_angle']):.1f}")
    sock.ask(f"controllers {v['controllers']}")
    sock.ask(f"ingames {v['in_games']}")


def curve_radius(layout, i):
    """Screen i's curve radius set by hand, in metres (Frametop Settings, its bar's menu); 0:
    automatic, its distance from the head when it's curved."""
    import ft_curveradius   # (the one reading of an entry's radius, with its bounds)
    return ft_curveradius.of(screen_entry(layout, i))


def send_curve_radii(sock, layout):
    """Each desktop screen's curve radius set by hand to ft-screens ("curveset"), which keeps
    it only while it runs. Before a "curve": that curves a screen at the radius set."""
    for i in range(screen_count(layout)):
        try:
            sock.ask(f"curveset {i + 1} {curve_radius(layout, i):.3f}")
        except RuntimeError as e:
            log(f"curve radius: {e}")  # an ft-screens from before curveset
            return


def send_hidden(sock, layout):
    """Screens hidden on their own (ft-screens' conceal/reveal)."""
    for i in range(screen_count(layout)):
        word = "conceal" if screen_entry(layout, i).get("hidden") else "reveal"
        try:
            sock.ask(f"{word} {i + 1}")
        except RuntimeError as e:
            log(f"screens hidden on their own: {e}")  # an ft-screens from before conceal
            return


# A show's first layout (off the VR layout's off list, before its stream): how long it waits for each PC's
# GET and POST. The send after the panel's back is a whole one.
SHOW_ASK_S, SHOW_POST_S = 1.0, 5.0

# One at a time: a hide or show and a profile's or the desktop's start, from loading the layout through
# the streams and panels following it, so none goes on from what another left half done (#23).
# After LOCK_PATH where both are held (and after ft_remoteaway's). Re-entrant within one thread of an
# ft-layout; another thread waits as another ft-layout does.
SHOWN_LOCK = LOCK_PATH + ".shown"
_shown_held = threading.local()


@contextlib.contextmanager
def shown_state():
    if getattr(_shown_held, "depth", 0):
        _shown_held.depth += 1
        try:
            yield
        finally:
            _shown_held.depth -= 1
        return
    with open(SHOWN_LOCK, "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        _shown_held.depth = 1
        try:
            yield
        finally:
            _shown_held.depth = 0


def set_hidden(which, hidden):
    """Hide (or show) screen N (1-based), a remote display's panel N or "all" on its own, the
    user's own: saved, and applied if the desktop runs, its joined row closing up or opening
    back out (`conceal N slide`, #23; a profile's or desktopless mode's hiding slides nothing).
    A PC display panel that puts its monitor away while hidden (ft_hostmonitors.put_away: a
    real monitor's with the switch on, a virtual monitor's) keeps its place in the layout file,
    its stream stops once its row has closed, and the PC's plan and VR layout turn the monitor
    off. Shown again, the plan turns the monitor on and the layout takes it off the VR layout's
    off list, and the PC says it's on, before its stream is asked for; then its panel
    comes back where it was and its row opens out once its picture is up (ft-screens), which
    sends the PC its layout again. Each panel goes on its own: one with nothing in ft-screens
    (disconnected, or put away already) is only saved, and one refused doesn't stop the rest
   . Held under shown_state."""
    with shown_state():
        _set_hidden(which, hidden)


def _set_hidden(which, hidden):
    import ft_hostmonitors
    import ft_desktopless
    forget_pc_spots()   # (a hidden panel's monitor goes off: the glow's kept answer of the PC is old)
    layout = load_layout()
    ft_desktopless.migrate(layout)   # (an older layout's mode-made hidden, before this one's: #23)
    n = screen_count(layout)
    remotes = {num: d for num, _, d in remote_displays(layout)}
    if which == "all":
        picked, picked_remote = range(n), list(remotes)
    elif which.isdigit() and int(which) in remotes:
        picked, picked_remote = [], [int(which)]
    else:
        picked, picked_remote = ([int(which) - 1] if which.isdigit() else []), []
    if not (picked or picked_remote) or not all(0 <= i < n for i in picked):
        raise RuntimeError(f"no screen {which} (1 to {n}, or a remote display's number)")
    host_of = {num: h for num, h, _ in remote_displays(layout)}
    was_away = [num for num in picked_remote if ft_hostmonitors.put_away(host_of[num], remotes[num])]
    for num in picked_remote:
        if hidden:
            remotes[num]["hidden"] = True
        else:
            remotes[num].pop("hidden", None)
    away = [num for num in picked_remote if ft_hostmonitors.put_away(host_of[num], remotes[num]) and num not in was_away]
    sock, running = None, {}
    try:
        sock = screens_socket()
        running = remotes_running(sock) or {}
        if [num for num in away if num in running]:   # (its place kept: the PC's layout has it there while its panel's gone, #23)
            eye, heading = remote_anchor(sock, layout)
            capture_remotes(sock, layout, eye, heading, only={remotes[num]["id"] for num in away if num in running})
    except RuntimeError as e:
        log(f"saved; not applied now: {e}")
    screens = layout.setdefault("screens", [])
    while len(screens) < n:
        screens.append({})
    for i in picked:
        if hidden:
            screens[i]["hidden"] = True
        else:
            screens[i].pop("hidden", None)
    save_layout(layout)
    hosts = list({id(host_of[num]): host_of[num] for num in away + was_away}.values())
    if sock is None:
        return

    def each(word, numbers):
        for num in numbers:
            try:
                sock.ask(f"{word} {num}" + (" slide" if word in ("conceal", "reveal") else ""))
            except RuntimeError as e:
                log(f"screen {num}: {word}: {e}")
    present = lambda num: num not in remotes or num in running   # (a remote display with a panel there)
    if hidden:
        each("conceal", [i + 1 for i in picked] + [num for num in picked_remote if present(num)])
        each("remote", [f"{num} stop" for num in away if num in running])   # (its row closed first: it's in it until now)
        if hosts:
            # the layout that names it hidden first, then the plan: with every real monitor hidden while a
            # virtual one streams, the PC takes a plan of them all off only once the layout says why
            # (#23)
            send_pc_layouts(hosts)
            sync_monitors(hosts)
        return
    back = [num for num in was_away if not remotes[num].get("off")]
    if hosts:
        sync_monitors(hosts)    # its monitor on in the plan,
        # off the VR layout's off list (waiting a little for a slow PC, not a whole send's 35 s and its
        # retry: the send after it's shown has it again, and the wait for its monitor below says if
        # it's on),
        send_pc_layouts(hosts, ask_timeout=SHOW_ASK_S, post_timeout=SHOW_POST_S)
        # and on, before its stream is asked for (else the PC refuses it); not on in time, it's hidden again
        # and stays to show: the PC told so, and the file left as it was, so the next show starts again
        # (each monitor on its own: one unplugged holds back only its own panel). A PC with no stream
        # holding its plan (a cold session) doesn't wait: the plan applies only under a stream's hold, and
        # the display launch of a monitor the plan turns on takes it first (ft_hostmonitors.on_of, cold)
        failed = []
        for h in hosts:
            mine = [num for num in back if host_of[num] is h]
            ids = [ft_hostmonitors.monitor_of(remotes[num]) for num in mine if ft_hostmonitors.monitor_of(remotes[num])]
            ready = set(ids) if not ids or not ft_hostmonitors.controls(h) else ft_hostmonitors.on_of(h, ids, log, cold=True)
            failed += [num for num in mine if ft_hostmonitors.monitor_of(remotes[num]) not in (ready | {None})]
        if failed:
            for num in failed:
                remotes[num]["hidden"] = True
                log(f"screen {num}: not shown: its monitor didn't come on; show it again to try")
            save_layout(layout)
            back = [num for num in back if num not in failed]
            again = list({id(host_of[num]): host_of[num] for num in failed}.values())
            send_pc_layouts(again)
            sync_monitors(again)
    new = set()
    for num in back:
        try:
            if start_remote(sock, num, host_of[num], remotes[num]) != "ok restored":
                new.add(remotes[num]["id"])
        except RuntimeError as e:
            log(f"remote display {remotes[num].get('id')}: {e}")
    if new:
        try:
            eye, heading = remote_anchor(sock, layout)
            place_remotes(sock, layout, native_count(layout), eye, heading, only=new)
        except RuntimeError as e:
            log(f"not placed now: {e}")
    each("reveal", [i + 1 for i in picked] + [num for num in picked_remote
                                              if (present(num) or num in back) and not remotes[num].get("hidden")])
    if hosts:
        send_pc_layouts(hosts)   # (and again once its row has opened: ft-screens' pc-layout)


def reconcile_streams(sock, layout, displays):
    """ft-screens following each of `displays` [(number, host, display)] (#23): one whose
    stream runs (ft_hostmonitors.streams) started (left alone if it runs) and placed if it's new; one put
    away while hidden stopped, its place kept (place_remotes parks it, keeping one ft-screens has this run:
    #23); one disconnected, nothing."""
    import ft_hostmonitors
    running = remotes_running(sock) or {}
    unplaced = set()
    for n, host, d in displays:
        if d.get("off"):
            continue
        if ft_hostmonitors.streams(host, d):
            if start_remote(sock, n, host, d) != "ok restored" and n not in running:
                unplaced.add(d["id"])
        else:
            if n in running:
                sock.ask(f"remote {n} stop")
            unplaced.add(d["id"])
    if unplaced:
        eye, heading = remote_anchor(sock, layout)
        place_remotes(sock, layout, native_count(layout), eye, heading, only=unplaced, keep_parked=True)
    return unplaced


def parse_get(reply):
    """ft-screens' "get": pose, size, curve, and the pin (hand and controller->screen)."""
    f = reply.split()[1:]
    g = list(map(float, f[:15]))
    out = {"center": tuple(g[0:3]), "x": tuple(g[3:6]), "y": tuple(g[6:9]), "z": tuple(g[9:12]),
           "metres": g[12], "height": g[13], "curve": g[14], "hand": f[15] if len(f) > 15 else "none"}
    if out["hand"] != "none" and len(f) >= 28:
        out["rel"] = [round(float(v), 5) for v in f[16:28]]
    return out


def screens_up(sock):
    """How many screens ft-screens has shown so far."""
    f = sock.ask("screens").split()
    return sum(1 for s in f[2:] if not s.split(":")[1].startswith("0x"))


def apply_screens(wait=0):
    layout = load_layout()
    count = native_count(layout)
    deadline = time.time() + wait
    while True:
        try:
            sock = screens_socket()
            if screens_up(sock) >= count or time.time() >= deadline:
                break
        except RuntimeError:
            if time.time() >= deadline:
                raise
        time.sleep(1)
    start_remotes(sock, layout)
    save_on_the_way(layout)  # screen numbers given to new remote displays
    try:
        f = sock.ask("head").split()
    except RuntimeError:
        # No head pose (the headset off or asleep): the screens aren't placed now, but the
        # visibility mode and the screens hidden on their own still reach ft-screens, which
        # otherwise keeps its defaults (always, nothing concealed) until a reset.
        send_visibility(sock, layout)
        if count:
            send_hidden(sock, layout)
        raise
    eye, heading = tuple(map(float, f[1:4])), float(f[4])
    send_visibility(sock, layout)
    if count:
        import ft_screensize   # (a profile's resolutions, if the screens have others now)
        ft_screensize.send_sizes(sock, [screen_pixels(layout, i) for i in range(count)])
        send_curve_radii(sock, layout)
    results = []
    for i, t in enumerate(plan(layout, count)):
        world = turn_yaw(t["pos"], heading)
        center = tuple(e + v for e, v in zip(eye, world))
        entry = screen_entry(layout, i)
        sock.ask(f"width {i + 1} {screen_metres(layout, i):.4f}")
        sock.ask(f"curve {i + 1} {float(entry.get('curve', 0)):.3f}")
        results.append(sock.ask("place %d %.4f %.4f %.4f %.3f %.3f %.3f" % (i + 1, *center, t["face"][0] + heading,
                                                                             t["face"][1], t["roll"])))
        if i == 0:
            arranged_round(sock, eye, heading)
        pin = entry.get("pin") if layout.get("mode") == "custom" else None
        if pin and len(pin.get("rel", [])) == 12:
            try:
                sock.ask(f"pin {i + 1} {pin['hand']} " + " ".join(f"{v:.5f}" for v in pin["rel"]))
            except RuntimeError as e:
                log(f"screen {i + 1}: {e}")  # that controller isn't on
    if count:
        send_hidden(sock, layout)
        import ft_joins   # the joins the layout kept; a preset places the panels apart
        ft_joins.send(sock, layout, count, layout.get("mode") == "custom")
    placed = place_remotes(sock, layout, count, eye, heading)
    send_pc_layouts(layout.get("hosts", []))   # (the KDE PCs' layouts, the panels placed)
    if not count and placed:
        arranged_round(sock, eye, heading)  # (streams only: the remote displays are what's round it)
    try:
        sock.ask("vrkeyboard close")  # the keyboard, if open, goes too: a reset starts over
    except RuntimeError:
        pass  # an older ft-screens
    save_anchor(eye, heading)
    if count:
        log(f"arranged {count} screen(s)")
    return results


def arranged_round(sock, eye, heading):
    """An apply placed its first panel round this head: a save is relative to it from here on
    (ft_arrangedfrom). Told next to that panel's own command, not when the head was read, so both
    are of one universe whatever SteamVR did while the screens took their sizes (up to 3 s), and
    its next change takes them along together. Not before a panel is placed either: an apply that
    places none (no screen it can place; streams only, no remote display) leaves them round where
    they were."""
    import ft_arrangedfrom
    ft_arrangedfrom.tell(sock, eye, heading, log)


def recenter_tiles(sock):
    """The tiled panels (pinned to the dashboard, so "recentre" leaves them): ft-screens puts
    their group in front of you as it is, its middle straight ahead."""
    try:
        sock.ask("tiles recentre")
    except NoAnswer:
        raise
    except RuntimeError:
        pass  # an older ft-screens


def recenter_lead(sock, layout):
    """(screen number, degrees to the left of straight ahead) of the panel a recenter goes by:
    the main screen (the one with the taskbar), or with that one hidden or pinned somewhere,
    the next of the layout's screens and connected remote displays, where the layout has it
    round you. None with none of them in the room."""
    count = native_count(layout)
    planned = [(i + 1, t) for i, t in enumerate(plan(layout, count))]
    if count:  # the main one first, the others in their order
        main = primary_screen(layout) + 1
        planned.sort(key=lambda p: p[0] != main)
    displays = remote_displays(layout)
    planned += [(n, t) for (n, _, d), t in zip(displays, plan_remotes(layout, count, displays))
                if not d.get("off") and t is not None and not d.get("window")]  # (a window: where you put it)
    hidden = set(sock.ask("concealed").split()[1:])
    for n, t in planned:
        x, _, z = t["pos"]
        if str(n) in hidden or math.hypot(x, z) < 0.3:  # (straight above: no way round you)
            continue
        try:
            if parse_get(sock.ask(f"get {n}"))["hand"] == "none":
                return n, round(yaw_pitch(t["pos"])[0], 2) + 0.0  # (no -0.0)
        except NoAnswer:
            raise
        except RuntimeError as e:
            log(f"recenter: screen {n} unavailable ({e})")
    return None


def saved_head_pins(sock, layout):
    """Those of the layout's screens and connected remote displays that are on the head now and that
    it saved there: (screen number, its place from the head as saved)."""
    custom = layout.get("mode") == "custom"
    saved = [(i + 1, screen_entry(layout, i).get("pin") if custom else None) for i in range(native_count(layout))]
    saved += [(n, d.get("pin")) for n, _, d in remote_displays(layout) if not d.get("off")]
    found = []
    for n, pin in saved:
        if not pin or pin.get("hand") != "head" or len(pin.get("rel", [])) != 12:
            continue
        try:
            if parse_get(sock.ask(f"get {n}"))["hand"] == "head":
                found.append((n, pin["rel"]))
        except NoAnswer:
            raise
        except RuntimeError as e:
            log(f"recenter: screen {n} unavailable ({e})")
    return found


def recenter_screens():
    """Turn and move everything in the room in one piece, so it's round where you are and
    the way you look now (ft-screens' "recentre"): every panel keeps its place among the
    others, its size and how far from you it is. One pinned to the head (Keep in View) is left
    in the room where you see it, unless the layout saved it pinned; one on a wrist or the
    dashboard stays on its pin; the tiled ones come round you as they are.

    The layout is only read: Reset must not change saved places, window state, hidden
    screens, or remote connections. How many panels of the room moved. A desktop that came up
    with no head pose (the headset off) was never arranged: that happens now instead."""
    layout = load_layout()
    name = layout.get("active") if layout.get("mode") == "custom" else None
    if name in layout.get("layouts", {}):
        use_named(layout, name)  # (this invocation's copy; not saved)
    sock = screens_socket()
    try:
        lead = recenter_lead(sock, layout)
        head_pins = saved_head_pins(sock, layout)
        # The head is sampled there: once, after the countdown, as everything moves.
        try:
            f = sock.ask("recentre %d %.2f" % lead if lead else "recentre").split()
        except RuntimeError as e:
            if "not arranged" not in str(e):
                raise
            log("recenter: nothing arranged since the desktop started: arranging")
            return apply_screens()
        moved, eye, heading = int(f[1]), tuple(map(float, f[2:5])), float(f[5])
        for n, rel in head_pins:
            try:
                sock.ask(f"pin {n} head " + " ".join(f"{v:.5f}" for v in rel))
            except NoAnswer:
                raise
            except RuntimeError as e:
                log(f"recenter: screen {n} not pinned again ({e})")
        recenter_tiles(sock)
        try:
            sock.ask("vrkeyboard close")  # the keyboard, if open, goes too, as with a full reset
        except RuntimeError:
            pass  # an older ft-screens
        if moved:
            save_anchor(eye, heading)  # (ft-screens' reset keeps where itself: ft_arrangedfrom)
        log(f"recentered {moved} panel(s); app windows and streams unchanged")
        return moved
    finally:
        sock.close()


def capture_screens():
    """Where the screens and the remote displays are, into the layout: relative to where they
    were last arranged from (ft_arrangedfrom), so in a room or in a temporary universe alike."""
    import ft_arrangedfrom
    layout = load_layout()
    sock = screens_socket()
    eye, heading = ft_arrangedfrom.saved_from(sock, log)
    screens = []
    for i in range(screen_count(layout)):
        g = parse_get(sock.ask(f"get {i + 1}"))
        entry = dict(screen_entry(layout, i))
        entry.update(relative_pose(g["center"], g["x"], g["z"], eye, heading))
        entry["metres"] = round(g["metres"], 4)  # resized by hand
        entry["curve"] = round(g["curve"], 3)
        entry.pop("pin", None)
        if "rel" in g:
            entry["pin"] = {"hand": g["hand"], "rel": g["rel"]}
        screens.append(entry)
    layout["screens"] = screens + layout.get("screens", [])[len(screens):]
    layout["mode"] = "custom"
    capture_remotes(sock, layout, eye, heading)
    import ft_joins   # (as ft-screens has them: the ones it said on each drop, and any it was told)
    ft_joins.capture(sock, layout, screen_count(layout))
    save_layout(layout)
    save_anchor(eye, heading)  # (the preview's copy: where that is in the room now)
    return screens


# ---------------------------------------------------------------- gamescope (dashboard panels)

def vrcmd(*args, timeout=10):
    # SteamVR's config folder: in the desktop, XDG_CONFIG_HOME is its own (docs/design.md).
    env = dict(os.environ, LD_LIBRARY_PATH=os.path.dirname(VRCMD), XDG_CONFIG_HOME=os.path.expanduser("~/.config"))
    try:
        return subprocess.run([VRCMD, *args], capture_output=True, text=True, timeout=timeout, env=env).stdout
    except (OSError, subprocess.TimeoutExpired):
        return ""


def screen_keys():
    """The screens' overlay keys, in window order. gamescope (PerWindow) names each
    window's overlay frametop.app.<window seq>; .app.0 is its default connector, which
    never gets a window. It must be skipped: docking an unknown key moves whatever
    panel the dashboard shows instead."""
    keys = []
    for m in re.finditer(r"^'(frametop\.app\.(\d+))' .*VROverlayType_Dashboard_Main", vrcmd("--overlays"), re.M):
        if int(m.group(2)) > 0:
            keys.append((int(m.group(2)), m.group(1)))
    return [k for _, k in sorted(keys)]


def visible_keys():
    return set(re.findall(r"^'([^']+)' .* visible VROverlayType", vrcmd("--overlays"), re.M))


def helper_measure(helper, key):
    f = list(map(float, helper.ask(f"measure {key}").split()[1:]))
    return {"center": tuple(f[0:3]), "size": (f[3], f[4]), "x": tuple(f[5:8]), "y": tuple(f[8:11]),
            "z": tuple(f[11:14])}


def float_screen(key):
    """Float a docked screen: dock it into the dashboard (which opens the dashboard; a
    floated panel takes its first position from it, and none exists while it's closed),
    float it, then close the dashboard (so the carry can't snap it back in). A new
    window starts docked in the dashboard, where a dashboard request is ignored as
    redundant (and doesn't open the dashboard), so it goes to theater first."""
    vrcmd("--dock-overlay", "theater", key)
    time.sleep(0.5)
    vrcmd("--dock-overlay", "dashboard", key)
    time.sleep(0.8)
    vrcmd("--dock-overlay", "world", key)
    time.sleep(0.8)
    vrcmd("--hidedashboard")
    time.sleep(0.8)


def apply_gamescope(wait=0):
    layout = load_layout()
    count = screen_count(layout)
    deadline = time.time() + wait
    keys = screen_keys()
    while len(keys) < count and time.time() < deadline:
        time.sleep(1)
        keys = screen_keys()
    if wait:
        time.sleep(3)  # let Plasma draw before the screens start moving
    if not keys:
        raise RuntimeError("no Frametop screens in SteamVR; is the desktop running?")
    keys = keys[:count]
    helper = Socket(HELPER, "the pointer helper (frametop-pointer.service)")
    f = helper.ask("head").split()
    eye, heading = tuple(map(float, f[1:4])), float(f[4])
    vrcmd("--hidedashboard")
    time.sleep(0.5)
    shown = visible_keys()
    size = None
    for key in keys:
        if key not in shown:
            float_screen(key)
        try:
            m = helper_measure(helper, key)
        except RuntimeError:
            float_screen(key)  # floating but without a position: float it again
            m = helper_measure(helper, key)
        # The landscape size: a screen's panel is always landscape before it's rolled.
        size = size or (tuple(sorted(m["size"], reverse=True)))
    results = []
    for key, t in zip(keys, plan(layout, len(keys), size)):
        center = tuple(e + v for e, v in zip(eye, turn_yaw(t["pos"], heading)))
        reply = helper.ask("place %s %.4f %.4f %.4f %.3f %.3f %.3f" % (key, *center, t["face"][0] + heading,
                                                                        t["face"][1], t["roll"]), timeout=30)
        log(reply)
        results.append(reply)
    if size and list(size) != layout.get("panel_size"):
        layout["panel_size"] = [round(size[0], 4), round(size[1], 4)]
        save_on_the_way(layout)
    return results


def capture_gamescope():
    layout = load_layout()
    helper = Socket(HELPER, "the pointer helper (frametop-pointer.service)")
    f = helper.ask("head").split()
    eye, heading = tuple(map(float, f[1:4])), float(f[4])
    shown = visible_keys()
    keys = [k for k in screen_keys() if k in shown]
    if not keys:
        raise RuntimeError("no floating screens to capture (screens docked in the dashboard don't count)")
    screens = []
    for i, key in enumerate(keys):
        m = helper_measure(helper, key)
        entry = dict(screen_entry(layout, i))
        entry.update(relative_pose(m["center"], m["x"], m["z"], eye, heading))
        screens.append(entry)
        layout["panel_size"] = [round(v, 4) for v in sorted(m["size"], reverse=True)]
    layout["screens"] = screens + layout.get("screens", [])[len(screens):]
    layout["mode"] = "custom"
    save_layout(layout)
    return screens



# ---------------------------------------------------------------- remote displays (docs/remote-displays.md)

def remote_displays(layout):
    """[(number, host, display)]: each display's screen number (its "screen", kept so it
    doesn't move when another is removed; or the first free one)."""
    entries = [(h, d) for h in layout.get("hosts", []) for d in h.get("displays", [])]
    used, out = set(), []
    for h, d in entries:
        n = d.get("screen")
        if isinstance(n, int) and REMOTE_FIRST <= n < REMOTE_FIRST + REMOTE_MAX and n not in used:
            used.add(n)
            d["_kept"] = True
    for h, d in entries:
        if not d.pop("_kept", False):
            free = [k for k in range(REMOTE_FIRST, REMOTE_FIRST + REMOTE_MAX) if k not in used]
            if not free:
                continue
            d["screen"] = free[0]
            used.add(free[0])
        out.append((d["screen"], h, d))
    return out


def find_display(layout, display_id):
    for n, host, d in remote_displays(layout):
        if d.get("id") == display_id:
            return n, host, d
    raise RuntimeError(f"no remote display {display_id!r}")


def stream_size(w, h):
    """A stream's size in pixels, rounded down to even numbers: hosts' encoders (NVENC's 4:2:0)
    send no video at all for an odd width or height, and the stream reconnects forever."""
    return max(2, int(w) // 2 * 2), max(2, int(h) // 2 * 2)


def remote_size(d):
    """A remote display's size in VR (width, height) in metres."""
    w, h = d.get("size", [2560, 1440])
    m = float(d.get("metres", max(1.0, w / REMOTE_PIXELS_PER_METRE)))
    return m, m * h / w


def plan_remotes(layout, count, displays):
    """The remote displays' poses in the head frame (as plan()): their own place, or else a
    row above the screens, hinged like the arc preset."""
    out = [None] * len(displays)
    for k, (_, _, d) in enumerate(displays):
        if "pos" in d:
            out[k] = {"pos": tuple(d["pos"]), "face": tuple(d.get("face", yaw_pitch(d["pos"]))),
                      "roll": float(d.get("roll", 0))}
    free = [k for k in range(len(displays)) if out[k] is None and not displays[k][2].get("off")]
    if not free:
        return out
    p = layout["preset"]
    dist = max(0.3, float(p.get("distance", 2.0)))
    gap = max(0.0, float(p.get("gap", 0.05)))
    span = lambda m, at: 2 * math.degrees(math.atan(m / 2 / at))
    top = 0.0
    for i, t in enumerate(plan(layout, count)):
        x, y, z = t["pos"]
        at = max(0.3, math.sqrt(x * x + y * y + z * z))
        top = max(top, math.degrees(math.atan2(y, math.hypot(x, z))) + span(screen_size(layout, i)[1], at) / 2)
    sizes = [remote_size(displays[k][2]) for k in free]
    pitch = top + span(gap, dist) + max(span(h, dist) for _, h in sizes) / 2
    cp, sp = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
    for k, (x, z, yaw) in zip(free, _chain([w for w, _ in sizes], dist, gap)):
        out[k] = {"pos": (x * cp, math.hypot(x, z) * sp, z * cp), "face": (yaw, pitch), "roll": 0.0}
    return out


def remotes_running(sock):
    """ft-screens' remote screens, {number: state}; None from an ft-screens without them.
    Raises NoAnswer when ft-screens isn't running: that's no sign of an old build."""
    try:
        fields = sock.ask("remotes").split()[2:]
    except NoAnswer:
        raise
    except RuntimeError:
        return None
    return {int(e.split(":")[0]): e.split(":")[2] for e in fields}


def is_apple_app(app):
    return isinstance(app, str) and app.startswith("apple:")


def app_ok(app):
    """A display's app as ft-screens takes it: '@' only in a Mac's (apple:virtual@2)."""
    return bool(re.fullmatch(r"[A-Za-z0-9{}._:@-]+" if is_apple_app(app) else r"[A-Za-z0-9{}._:-]+", app))


def display_target(host, d):
    """Where ft-stream or ft-appless reaches a display: the host's address, with its port when
    it isn't the backend's default (HOST:PORT)."""
    port = d.get("port")
    default_port = APPLE_PORT if is_apple_app(d.get("app")) else GAMESTREAM_PORT
    return f"{host['address']}:{int(port)}" if port and int(port) != default_port else host["address"]


def stream_settings(fps, bitrate, size=None):
    """For remote list: "@60 4000 kbit/s" (0 kbit/s is ft-stream's default for the size and fps),
    after a route's own size if it has one ("1920x1080@60 4000 kbit/s")."""
    at = f"{size[0]}x{size[1]}@{fps}" if size else f"@{fps}"
    return f"{at} {bitrate} kbit/s" if bitrate else f"{at} default bitrate"


def start_remote(sock, n, host, d):
    """Its stream (ft-screens starts it over only if the settings changed). ft-screens'
    reply: "ok restored" when its panel is back where it was before a disconnect."""
    w, h = stream_size(*d.get("size", [2560, 1440]))
    label = f"{host.get('name') or host['address']}: {d.get('label') or d['id']}"
    reply = sock.ask(f"remote {n} start {d['client']} {display_target(host, d)} {d['app']} {int(w)}x{int(h)} "
                     f"{int(d.get('fps', 60))} {int(d.get('bitrate', 0))} {remote_size(d)[0]:.3f} {tile_key(d)}{label}")
    if reply == "ok restored":
        # Back as it was, hidden or not as it was then: one shown or hidden while disconnected
        # (only saved, with no panel to tell) gets that now. utrack's fix (issue 81's branch).
        sock.ask(f"{'conceal' if d.get('hidden') else 'reveal'} {n}")
    if reply != "ok running":
        # A panel made or back where it was: its curve radius set by hand, which no placing may
        # follow to tell (auto-arrange off, no head pose, a restart for new settings).
        import ft_curveradius
        ft_curveradius.tell(sock, n, d)
    if d.get("window"):
        try:
            sock.ask(ft_windowscale.told(n, d))
        except RuntimeError as e:
            log(f"remote display {d['id']}: {e}")  # an ft-screens from before scales
    return reply


def tile_key(d):
    """A PC window panel's "key=APP " for ft-screens (desktopless keeps its app in "key", HOST|APP):
    its tiles remember the app, so the app's next window comes tiled, or in the room if it was put
    there (screens/remote.c). Other panels: none."""
    app = str(d.get("key") or "").partition("|")[2] if d.get("window") else ""
    app = re.sub(r"[^A-Za-z0-9._-]", "_", app)[:60]
    return f"key={app} " if app else ""


def park_remote(sock, n, d, t, eye, heading, keep=False):
    """A display hidden with its monitor put away (#23): no stream, so no panel, but ft-screens keeps
    its place (`park`) as a ghost its row closes over, until it's shown. `keep`: one it has
    already stays."""
    center = tuple(e + v for e, v in zip(eye, turn_yaw(t["pos"], heading)))
    w, h = remote_size(d)
    sock.ask("park %d %.4f %.4f %.4f %.3f %.3f %.3f %.4f %.4f %.3f" % (n, *center, t["face"][0] + heading, t["face"][1], t["roll"],
                                                                      w, h, float(d.get("curve", 0))) + (" keep" if keep else ""))


def place_remote(sock, n, d, t, eye, heading):
    center = tuple(e + v for e, v in zip(eye, turn_yaw(t["pos"], heading)))
    sock.ask(f"width {n} {remote_size(d)[0]:.4f}")
    import ft_curveradius   # (its radius set by hand, before the curve that takes it)
    ft_curveradius.tell(sock, n, d)
    sock.ask(f"curve {n} {float(d.get('curve', 0)):.3f}")
    sock.ask("place %d %.4f %.4f %.4f %.3f %.3f %.3f" % (n, *center, t["face"][0] + heading, t["face"][1], t["roll"]))
    pin = d.get("pin")
    if pin and len(pin.get("rel", [])) == 12:
        try:
            sock.ask(f"pin {n} {pin['hand']} " + " ".join(f"{v:.5f}" for v in pin["rel"]))
        except RuntimeError as e:
            log(f"remote display {d['id']}: {e}")  # that controller isn't on
    sock.ask(f"{'conceal' if d.get('hidden') else 'reveal'} {n}")


def host_answers(host, timeout=1.5):
    """Whether a host answers, at its address or its Steam Link dongle's (as its route allows):
    Vibepollo on its Web UI port, Sunshine instances on any of their displays' ports, a host
    paired by PIN on its GameStream port, or macOS Screen Sharing on port 5900."""
    route = host.get("route", "auto")
    addresses = ([] if route == "dongle" else [host.get("address")]) + \
        ([] if route == "network" else list(host.get("direct", [])))
    # A host paired by PIN may have no Web UI (issue 107): its GameStream port, then.
    apple = host.get("kind") == "apple" or any(is_apple_app(d.get("app")) for d in host.get("displays", []))
    ports = sorted({int(d["port"]) for d in host.get("displays", []) if d.get("port")}) or \
        [APPLE_PORT if apple else GAMESTREAM_PORT if host.get("kind") == "pin" else WEB_UI_PORT]
    for address in filter(None, addresses):
        for port in ports:
            try:
                with socket.create_connection((address, port), timeout=timeout):
                    return True
            except OSError:
                pass
    return False


def profile_remotes(layout, name):
    """Remote displays the profile has a place for go there; the others stay where they are."""
    remote = layout.get("profiles", {}).get(name, {}).get("remote", {})
    for _, _, d in remote_displays(layout):
        if d.get("id") in remote:
            for k in SPATIAL:
                d.pop(k, None)
            # (a profile from before it kept the radius leaves the display's as it is)
            d.update(json.loads(json.dumps({k: v for k, v in remote[d["id"]].items() if k in REMOTE_KEPT})))


def open_remotes(layout, name):
    """Connect the remote displays profile `name` was saved with (in the layout: apply starts
    their streams), each whose host answers now. A host that doesn't is skipped, and its
    displays stay disconnected."""
    remote = layout.get("profiles", {}).get(name, {}).get("remote", {})
    wanted = [(h, d) for _, h, d in remote_displays(layout) if d.get("id") in remote and d.get("off")]
    hosts = list({id(h): h for h, _ in wanted}.values())
    if not hosts:
        return
    with concurrent.futures.ThreadPoolExecutor(len(hosts)) as pool:
        up = dict(zip(map(id, hosts), pool.map(host_answers, hosts)))
    for h, d in wanted:
        if up[id(h)]:
            d.pop("off", None)
            log(f"remote display {d['id']}: connecting (profile {name!r})")
        else:
            log(f"remote display {d['id']}: {h.get('name') or h['address']} isn't answering; skipped")


def sync_monitors(hosts):
    """The hosts' monitors follow their display panels, for the ones whose switch is on
    (ft_hostmonitors: a PC's monitors), before their streams start; a host whose switch went off
    while it didn't answer gets its monitors back first."""
    import ft_hostmonitors   # (its own module: a PC's monitors)
    released = ft_hostmonitors.sync_all(hosts, log)
    for h in hosts:  # the caller's layout too, for a save of its own after this
        if h.get("name") in released:
            h.pop("monitors_release", None)
    if released:
        _set_release_owed(released, False)


PC_LAYOUT_LOCK = LOCK_PATH + ".pc-layout"


def send_pc_layouts(hosts, refresh=True, ask_timeout=None, post_timeout=None):
    """Each KDE PC's VR layout from its panels (ft_pclayout, #19), once they're placed: on connect,
    disconnect and remove, profile and desktop start, the headset back on (after the streams
    start, so none waits on it), a size or switch change, and when a PC panel's move ends (remote
    pc-layout). One ft-layout's sends at a time (PC_LAYOUT_LOCK), each numbered (its seq), so an
    older one never lands over a newer one. ft-screens is asked where the panels are only for a
    PC that answered. `ask_timeout`: how long each PC's GET waits (None: ft_pclayout's own), shorter where
    something waits on the send (the headset back on: the streams); `post_timeout`, its POST (None:
    ft_pclayout's own, POST_TIMEOUT_S), shorter where a later send follows anyway (a show)."""
    import ft_pclayout   # (its own module: a PC's KDE layout)
    forget_pc_spots()   # (the glow asks the PC afresh: what this sends changes it)
    if not any(ft_pclayout.applies(h) or pc_centre_word(h, None) for h in hosts):
        return
    learned = {}
    with open(PC_LAYOUT_LOCK, "w") as held:
        fcntl.flock(held, fcntl.LOCK_EX)
        pending = _send_pc_layouts(hosts, ft_pclayout, threading.Lock(), {}, learned,
                                   ft_pclayout.ASK_S if ask_timeout is None else ask_timeout,
                                   ft_pclayout.POST_TIMEOUT_S if post_timeout is None else post_timeout)
    if learned:
        remember_backends(learned)   # (after the PC layout lock: a hide holds the shown lock, then that one)
    if pending and refresh:
        refresh_pc_layouts(sorted(pending))


def refresh_pc_layouts(names, resized=None):
    """`ft-layout remote pc-refresh NAME...` on its own, for PCs whose layout went with a virtual monitor
    the PC hadn't made yet: it waits for the PC to make it and sends again (pc_refresh). `resized`:
    {PC name: {client: its output's state before its stream started over at another size}}, waited for
    too (ft_pclayout.pending_clients)."""
    extra = ["--resized=" + json.dumps(resized)] if resized else []
    try:
        subprocess.Popen([os.path.join(REPO, "layout", "ft-layout"), "remote", "pc-refresh", *names, *extra],
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         start_new_session=True)
    except OSError as e:
        log(f"{', '.join(names)}: KDE layout not sent again once the PC makes its virtual monitors: {e}")


PC_REFRESH_WAIT_S = 30.0   # how long pc-refresh waits for the PC to make a virtual monitor
PC_REFRESH_STEP_S = 1.0


def pc_refresh(names, resized=None):
    """Each named PC's layout sent again once the PC has made the virtual monitors a send sized by a
    guess, and the ones in `resized` ({PC name: {client: output state}}) anew (ft_pclayout.pending_clients):
    asked every PC_REFRESH_STEP_S for PC_REFRESH_WAIT_S at most. One the PC hasn't made by then is logged
    and left (its next send sizes it)."""
    resized = resized or {}
    import ft_hostmonitors
    import ft_pclayout
    deadline = time.monotonic() + PC_REFRESH_WAIT_S
    waiting = {h.get("name"): h for h in load_layout().get("hosts", []) if h.get("name") in names}
    while waiting:
        for name, host in list(waiting.items()):
            try:
                status, answer = ft_hostmonitors.ask(host, timeout=3.0)
            except (OSError, ValueError):
                status, answer = 0, None
            if status == 200 and isinstance(answer, dict) and not ft_pclayout.pending_clients(host, answer, resized.get(name)):
                del waiting[name]
                with shown_state():   # (its settings read and sent as one: K1, as pc-layout)
                    fresh = next((h for h in load_layout().get("hosts", []) if h.get("name") == name), None)
                    if fresh is not None:
                        send_pc_layouts([fresh], refresh=False)   # (one refresh: never a chain of them)
        if not waiting:
            return
        if time.monotonic() >= deadline:
            log(f"{', '.join(sorted(waiting))}: a virtual monitor not made in {PC_REFRESH_WAIT_S:.0f} s: "
                "its KDE layout keeps the size it guessed")
            return
        time.sleep(PC_REFRESH_STEP_S)


def resized_output(host, d):
    """{client: its live output's state} for a KDE PC's virtual monitor panel `d` whose stream is about to
    start over at another size (ft_pclayout.output_state), or None: not one, or the PC has none live (a
    send sizes it by a guess then, and waits for it as it is)."""
    import ft_hostmonitors
    import ft_pclayout
    if not ft_pclayout.is_virtual(d) or not d.get("client") or not host.get("name") or not ft_pclayout.applies(host):
        return None
    try:
        status, answer = ft_hostmonitors.ask(host, timeout=2.0)
    except (OSError, ValueError):
        return None
    if status != 200 or not isinstance(answer, dict) or answer.get("backend") != "kscreen":
        return None
    state = ft_pclayout.output_state(answer, d["client"])
    return {d["client"]: state} if state else None


def remember_backends(learned):
    """Saves each host's desktop as its Vibepollo answered ({name: "kscreen"|"hyprland"|"windows"}: the
    host's `backend`), which ft_hostmonitors.put_away goes by (a KDE PC's hidden panels put their
    monitors away), over the layout as it is now, under the hide and show lock (shown_state) as hides
    save theirs. A layout that can't be saved now is logged: it's learned again at the next send."""
    with shown_state():
        layout = load_layout()
        changed = False
        for h in layout.get("hosts", []):
            if h.get("name") in learned and h.get("backend") != learned[h["name"]]:
                h["backend"] = learned[h["name"]]
                changed = True
        if not changed:
            return
        try:
            save_layout(layout)
        except LayoutFileError as e:
            log(f"{', '.join(sorted(learned))}: their desktops not saved: {e}")


def _send_pc_layouts(hosts, ft_pclayout, lock, room, learned, ask_timeout, post_timeout):

    def connect():   # (under the lock)
        if not room:
            try:
                room["sock"] = screens_socket()
                room["anchor"] = remote_anchor(room["sock"], load_layout())
            except RuntimeError:
                room["sock"] = room["anchor"] = None

    def panels(host):
        with lock:   # (one conversation with ft-screens at a time; the head once)
            connect()
            return {d["id"]: pc_panel(room["sock"], room["anchor"], d) for d in host.get("displays", []) if not d.get("off")}

    def reference():
        with lock:   # (Screen 1's pose once, for every PC)
            connect()
            if "reference" not in room:
                room["reference"] = screen_1(room["sock"], room["anchor"])
            return room["reference"]

    def centre(host, answer):
        backend = answer.get("backend") if isinstance(answer, dict) else None
        if isinstance(backend, str) and backend != host.get("backend") and host.get("name"):
            with lock:
                learned[host["name"]] = host["backend"] = backend   # (this command's hosts too: put_away)
        word = pc_centre_word(host, answer)
        if word is None:
            return
        with lock:   # (a PC's panels' centre, or with no answer, only its panels: ft-screens keeps the centre it had)
            connect()
            if room["sock"] is None:
                return
            try:
                room["sock"].ask(word)
            except RuntimeError as e:
                log(f"{host.get('name') or host.get('address')}: centre panel not told: {e}")   # (an ft-screens before #50)
    # a PC of Frametop's Vibepollo with no display panel of its monitors left (the last set to another app):
    # no layout, but ft-screens hears it has none (#50)
    for h in {id(h): h for h in hosts}.values():
        if not ft_pclayout.applies(h):
            centre(h, None)
    return set(ft_pclayout.send_all(hosts, panels, log, centre=centre, ask_timeout=ask_timeout, post_timeout=post_timeout,
                                    reference=reference))


def pc_key(host):
    """The one name ft-screens' `centre` knows a PC by, from the PC alone, never its displays (their
    ports, apps or none: #50): its name (unique in the layout file) made plain, and a hash
    of it, so two names made plain alike stay apart."""
    raw = str(host.get("name") or host.get("address") or "")
    return f"{re.sub(r'[^A-Za-z0-9._-]', '_', raw)[:48]}.{hashlib.sha1(raw.encode()).hexdigest()[:8]}"


def pc_centre_word(host, answer):
    """ft-screens' `centre PC C M...` for a PC of Frametop's Vibepollo (ft_pclayout.centre_panel): the
    screen numbers of its primary monitor's panel (none: Screen 1 is their centre) and of all its
    display panels, so a swap or a resize's slide among them goes out from its primary monitor's panel
    (#50), and a panel left out isn't the PC's any more. `answer` None (the PC didn't answer): C is
    "keep", the centre ft-screens had. A PC with no display panel left (the last set to another app,
    or removed) gets `centre PC keep`, so none of its old panels' numbers goes by its centre. None:
    not such a PC."""
    import ft_pclayout
    if host.get("kind", "vibepollo") != "vibepollo":
        return None
    screen = {d["id"]: d.get("screen") for d in host.get("displays", []) if isinstance(d.get("screen"), int)}
    centre, ids = ft_pclayout.centre_panel(host, answer or {})
    members = [screen[i] for i in ids if i in screen]
    c = "keep" if answer is None else screen.get(centre) or "none"
    return " ".join(["centre", pc_key(host), str(c), *map(str, members)])


def screen_1(sock, anchor):
    """Screen 1's pose in the head frame (ft-screens' `get 1`), the reference a PC's wall is read from when
    its primary has no panel here (kde_layout.arrange's, K3), or None (no Screen 1, pinned, or no head
    pose: ft_pclayout.AHEAD then)."""
    import ft_pclayout
    if sock is None or anchor is None:
        return None
    try:
        g = parse_get(sock.ask("get 1"))
    except (RuntimeError, ValueError, IndexError):
        return None
    return ft_pclayout.head_panel(g, anchor) if g["hand"] == "none" else None


def pc_panel(sock, anchor, d):
    """A remote display's panel in the head frame for the PC's KDE layout: where ft-screens has it
    now, else (not running, pinned to a hand, no head pose) where the layout file keeps it."""
    import ft_pclayout
    n = d.get("screen")
    if sock is not None and anchor is not None and isinstance(n, int):
        try:
            g = parse_get(sock.ask(f"get {n}"))
            if g["hand"] == "none":
                return ft_pclayout.head_panel(g, anchor)
        except (RuntimeError, ValueError, IndexError):
            pass
    return ft_pclayout.saved_panel(d, remote_size(d))


def tell_pc_centres(sock, hosts):
    """Each PC's centre panel told to ft-screens (pc_centre_word), the PC asked (with no answer, only
    its panels). Nothing else is sent."""
    import ft_hostmonitors
    for host in hosts:
        if pc_centre_word(host, None) is None:
            continue
        try:
            status, answer = ft_hostmonitors.ask(host, timeout=5.0)
        except (OSError, ValueError):
            status, answer = 0, None
        word = pc_centre_word(host, answer if status == 200 and isinstance(answer, dict) else None)
        try:
            sock.ask(word)
        except RuntimeError as e:
            log(f"{host.get('name') or host.get('address')}: centre panel not told: {e}")


PC_SPOT_CACHE = os.path.join(os.environ.get("XDG_RUNTIME_DIR") or "/tmp", "frametop-pc-spot.json")
PC_SPOT_ASK_S = 0.8      # within ft-screens' 1.5 s before it asks again (vredgesnap.cpp kKdeAskMs)
PC_SPOT_KEEP_S = 10.0    # one drag's questions reuse the PC's answer this long


def forget_pc_spots():
    """The glow's kept answers of the PCs (PC_SPOT_CACHE) let go: a layout sent, a panel hidden or shown,
    or a host's switch changed makes them old (another monitor off or on, another frame)."""
    try:
        os.remove(PC_SPOT_CACHE)
    except FileNotFoundError:
        pass
    except OSError as e:
        log(f"pc-spot: its kept answer not let go: {e}")


def pc_monitors(host, now=None):
    """The PC's GET /api/frametop/monitors for the glow: kept for PC_SPOT_KEEP_S (one drag's
    questions ask once), asked in PC_SPOT_ASK_S at most. None: it didn't answer."""
    import ft_hostmonitors
    now = time.time() if now is None else now
    key = f"{host.get('address')}:{ft_hostmonitors.port_of(host)}"
    try:
        with open(PC_SPOT_CACHE) as f:
            kept = json.load(f)
    except (OSError, ValueError):
        kept = {}
    got = kept.get(key) if isinstance(kept, dict) else None
    if isinstance(got, dict) and 0 <= now - got.get("at", -1e9) < PC_SPOT_KEEP_S:
        return got.get("answer")
    try:
        status, answer = ft_hostmonitors.ask(host, timeout=PC_SPOT_ASK_S)
    except (OSError, ValueError):
        return None
    if status != 200 or not isinstance(answer, dict):
        return None
    try:
        ft_store.write_json(PC_SPOT_CACHE, {key: {"at": now, "answer": answer}}, indent=None, newline=False)
    except OSError:
        pass
    return answer


def pc_spot(sock, layout, n, pose, join=None, broken=(), gen=None, curve=None):
    """The glow's data for remote panel n (a screen number) dropped at `pose` (a 3x4's rows), with
    ft-screens' edge snap `join` (TO, REL, POINT; TO a screen number) and the panels whose joins to
    it break there (`broken`), at radius `curve`: where its PC's KDE layout puts it, told to
    ft-screens as a desktop screen's is (ft_joins.kde_spot: `kdespot N TO above|below POINT`, or
    `kdespot N none`, and `gen G`, the question's). Only for a KDE PC; none for a real monitor's
    panel with the PC's switch off. The word it sent."""
    import ft_pclayout
    word = f"kdespot {n} none"
    numbered = remote_displays(layout)
    id_of = {m: d.get("id") for m, _, d in numbered}
    found = next(((h, d) for m, h, d in numbered if m == n and not d.get("off")), None)
    answer = pc_monitors(found[0]) if found and ft_pclayout.applies(found[0]) else None
    if found and isinstance(answer, dict) and answer.get("backend") == "kscreen":
        host, d = found
        try:
            try:
                anchor = remote_anchor(sock, layout)
            except RuntimeError:
                anchor = None
            panels = {x["id"]: pc_panel(sock, anchor, x) for x in host.get("displays", []) if not x.get("off")}
            try:
                g = parse_get(sock.ask(f"get {n}")) if anchor is not None else None
            except (RuntimeError, ValueError, IndexError):
                g = None
            if g is not None:   # where it would drop, in place of where it is
                g.update(center=(pose[3], pose[7], pose[11]), x=(pose[0], pose[4], pose[8]), y=(pose[1], pose[5], pose[9]),
                         z=(pose[2], pose[6], pose[10]))
                if curve is not None:
                    g["curve"] = curve
                panels[d["id"]] = ft_pclayout.head_panel(g, anchor)
            to = (id_of.get(join[0]), join[1], join[2]) if join else None
            spot = ft_pclayout.kde_spot(host, answer, panels, d["id"], to, {id_of.get(m) for m in broken},
                                        screen_1(sock, anchor))
        except (KeyError, ValueError, TypeError, IndexError, ZeroDivisionError) as e:
            log(f"pc-spot: {e}")
            spot = None
        on = next((x.get("screen") for x in host.get("displays", []) if spot and x["id"] == spot[1]), None)
        if spot and on:
            word = f"kdespot {n} {on} {spot[0]} {spot[2]}"
    if gen is not None:
        word += f" gen {gen}"
    try:
        sock.ask(word)
    except RuntimeError as e:
        log(f"pc-spot: {e}")   # an ft-screens without the snap glow (#20)
    return word


def _set_release_owed(names, owed):
    """Saves (or clears) `monitors_release` on the named hosts, over the layout as it is now: a
    release can wait 20 s for its PC, and others may have saved meanwhile. A layout that can't be
    saved now is logged: the release is only sent again, or once more."""
    layout = load_layout()
    for h in layout.get("hosts", []):
        if h.get("name") in names:
            if owed:
                h["monitors_release"] = True
            else:
                h.pop("monitors_release", None)
    try:
        save_layout(layout)
    except LayoutFileError as e:
        log(f"monitors: {', '.join(sorted(names))} not saved: {e}")


def start_remotes(sock, layout, only=None):
    """Start the remote displays' streams (or just the ids in `only`; ft-screens leaves one
    running with the same settings alone), and stop the streams of ones no longer listed,
    disconnected ("off") or hidden with their monitors put away (ft_hostmonitors.streams). They
    start without a head pose too: placing them waits for one (place_remotes)."""
    displays = remote_displays(layout)
    running = remotes_running(sock)
    if running is None:
        if displays:
            log("remote displays: this ft-screens can't show them (build it again)")
        return False
    import ft_hostmonitors
    import ft_desktopless
    if ft_desktopless.migrate(layout):   # (an older layout's mode-made hidden isn't the user's: #23)
        save_layout(layout)
    streams = ft_hostmonitors.streams   # (connected, and not put away while hidden: #23)
    stopped = set(running) - {n for n, h, d in displays if streams(h, d)} if only is None else set()
    for n in stopped:
        sock.ask(f"remote {n} stop")
    starting = [h for _, h, d in displays if streams(h, d) and (only is None or d.get("id") in only)]
    sync_monitors(starting)
    for n, host, d in displays:
        if not streams(host, d):
            continue
        if only is None or d.get("id") in only:
            try:
                start_remote(sock, n, host, d)
            except RuntimeError as e:
                log(f"remote display {d.get('id')}: {e}")
    # PCs left with nothing connected get their monitors back; last, so that one that doesn't
    # answer holds up no stream.
    sync_monitors([h for n, h, _ in displays if n in stopped and not any(h is s for s in starting)])
    return True


def place_remotes(sock, layout, count, eye, heading, only=None, keep_parked=False):
    """The remote displays (those in `only`, or all) round this head. How many it placed. One hidden
    with its monitor put away is parked (park_remote); `keep_parked`, a place ft-screens has for it
    already this run stays."""
    import ft_hostmonitors
    displays = remote_displays(layout)
    placed = 0
    for (n, host, d), t in zip(displays, plan_remotes(layout, count, displays)):
        if d.get("off"):
            continue  # disconnected: no panel
        if only is None or d.get("id") in only:
            try:
                if not ft_hostmonitors.streams(host, d):
                    park_remote(sock, n, d, t, eye, heading, keep_parked)   # (put away while hidden: its place, no stream)
                    import ft_joins
                    ft_joins.send_remote(sock, layout, n, d, count)
                    continue
                place_remote(sock, n, d, t, eye, heading)
                import ft_joins
                ft_joins.send_remote(sock, layout, n, d, count)
                placed += 1
            except RuntimeError as e:
                log(f"remote display {d.get('id')}: {e}")
    if placed:
        log(f"arranged {placed} remote display(s)")
    return placed


def capture_remotes(sock, layout, eye, heading, only=None):
    """Where the remote displays are now (each one running, or those with ids in `only`) into
    their entries."""
    for n, _, d in remote_displays(layout):
        if only is not None and d.get("id") not in only:
            continue
        try:
            g = parse_get(sock.ask(f"get {n}"))
        except RuntimeError:
            continue  # not running
        d.update(relative_pose(g["center"], g["x"], g["z"], eye, heading))
        d["metres"] = round(g["metres"], 4)
        d["curve"] = round(g["curve"], 3)
        d.pop("pin", None)
        if "rel" in g:
            d["pin"] = {"hand": g["hand"], "rel": g["rel"]}


def in_container():
    return os.path.exists("/run/.containerenv")


def run_stream(*args, timeout=60, stdin=None):
    """ft-stream, in the container ft-screens runs in: "dev" for a clone, the release's own for a
    release (scripts/in-box). A missing "dev" made distrobox ask whether to create it, and the
    question hung until the timeout. `stdin`: text for it to read (a --login)."""
    r = subprocess.run(in_box([STREAM, *args]), capture_output=True, text=True, timeout=timeout, input=stdin)
    return r.returncode, r.stdout, r.stderr


def in_box(cmd):
    """cmd as it runs in ft-stream's container (scripts/in-box), from here."""
    return cmd if in_container() else [os.path.join(REPO, "scripts", "in-box"), *cmd]


def run_stream_live(*args, timeout=None):
    """run_stream for remote add --pin: what ft-stream prints goes on as it comes, and the wait
    ends with the time or remote cancel-pin (ft_pinpair)."""
    import ft_pinpair   # (its own module: the PIN's wait)
    return ft_pinpair.run_live(STREAM, args, in_box, timeout or ft_pinpair.PIN_PAIR_S)


def run_appless(*args, timeout=30, stdin=None):
    """ft-appless (macOS High Performance Screen Sharing), in ft-stream's container."""
    r = subprocess.run(in_box([APPLESS, *args]), capture_output=True, text=True, timeout=timeout, input=stdin)
    return r.returncode, r.stdout, r.stderr


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-") or "display"


def remote_anchor(sock, layout):
    """(eye, heading) to place remote displays from: the head, or with no head pose (the
    headset off), where the last arrangement was made from, worked out from where screen 1
    is and where the layout puts it."""
    try:
        f = sock.ask("head").split()
        return tuple(map(float, f[1:4])), float(f[4])
    except RuntimeError:
        if not native_count(layout):  # streams only: no screen 1 to work it out from
            anchor = stored_anchor()
            if anchor is None:
                raise RuntimeError("no head pose, and nothing arranged yet")
            return anchor
        anchor = inferred_anchor(layout, parse_get(sock.ask("get 1")))
        if anchor is None:
            raise RuntimeError("no head pose, and screen 1 is pinned")
        return anchor


def start_remotes_now(layout, only):
    """Start and place remote displays now, if the desktop runs."""
    try:
        sock = screens_socket()
        if not start_remotes(sock, layout, only):
            return
        eye, heading = remote_anchor(sock, layout)
        place_remotes(sock, layout, native_count(layout), eye, heading, only=only)
        send_pc_layouts(layout.get("hosts", []))
    except NoAnswer as e:
        log(f"saved; not started now: {e}")
    except RuntimeError as e:
        log(f"not placed now: {e}")


def remote_add_save(layout, host_name, address, port, d, kind=None):
    """remote add's new display d, saved under its host (added when it's new, as `kind`)."""
    host = next((h for h in layout.setdefault("hosts", []) if h.get("name") == host_name), None)
    if host is None:
        host = {"name": host_name, "address": address, "displays": []}
        if kind:
            host["kind"] = kind
        layout["hosts"].append(host)
    host["address"] = address
    if port:
        d["port"] = port
    host["displays"].append(d)
    remote_displays(layout)  # gives it a screen number
    save_layout(layout)


def remote_command(args):
    """ft-layout remote list|monitors|auth|add|set|host|connect|disconnect|remove (see the usage).
    Connect, disconnect and a host's settings (its monitors switch) hold the hide and show lock from
    reading the layout through its streams and the PC's layout (#23), and so does a drop's pc-layout,
    from reading its hosts' settings through its send: a switch turned meanwhile goes wholly before or
    after it, never between, so its older settings can't go with a newer seq (K1)."""
    if args and args[0] in ("connect", "disconnect", "host", "pc-layout"):
        with shown_state():
            return _remote_command(args)
    return _remote_command(args)


def _remote_command(args):
    what = args[0] if args else ""
    if what == "list" and len(args) == 1:
        layout = load_layout()
        try:
            running = remotes_running(screens_socket()) or {}
        except RuntimeError:
            running = {}
        for n, host, d in remote_displays(layout):
            w, h = d.get("size", [2560, 1440])
            state = "disconnected" if d.get("off") else running.get(n, "off")
            state += f" route {host.get('route', 'auto')}{' mic' if host.get('mic') else ''}"
            lent = host_input.lent(host)
            state += "" if not lent else " input" if len(lent) == 2 else f" input-{next(iter(lent))}"
            state += " clipboard" if host.get("clipboard") else ""
            kb, km = ft_remotekeys.effective_keyboard(host, d)
            if kb:
                state += f" kb {kb}"
            if km:
                state += " keymap " + ",".join(f"{src}:{dst}" for src, dst in km.items())
            routes = "".join(f", {r} {stream_settings(fps, kbps, size)}"
                             for r, (size, fps, kbps) in ft_routes.settings(d).items())
            print(f"{n} {d['id']} {host.get('name')} {display_target(host, d)} {d['app']} {w}x{h}"
                  f"{stream_settings(d.get('fps', 60), d.get('bitrate', 0))}{routes} "
                  f"{state}{' hidden' if d.get('hidden') else ''}  {d.get('label', '')}")
        return
    if what == "host" and len(args) >= 3:
        layout = load_layout()
        host = next((h for h in layout.get("hosts", []) if h.get("name") == args[1]), None)
        if host is None:
            raise RuntimeError(f"no host called {args[1]!r}")
        restart = False
        monitors = None  # the switch, when this sets it
        for kv in args[2:]:
            k, _, v = kv.partition("=")
            if k == "route" and v in ("auto", "network", "dongle"):
                host["route"] = v
                restart = True
            elif k == "direct" and (v == "none" or re.fullmatch(r"[A-Za-z0-9.:-]+(,[A-Za-z0-9.:-]+)*", v)):
                host["direct"] = [] if v == "none" else v.split(",")
                restart = True
            elif k == "mic" and v in ("on", "off"):
                host["mic"] = v == "on"  # the stream playing its sound looks every 3 s
            elif k == "input" and v in host_input.WORDS:
                host["input"] = host_input.value(host_input.WORDS[v])  # its streams look every 3 s
            elif k == "clipboard" and v in ("on", "off"):
                host["clipboard"] = v == "on"  # its streams look every 3 s
            elif k == "windows" and (v == "off" or (v.isdigit() and 1024 < int(v) < 65535)):
                if v == "off":
                    host.pop("windows", None)  # its window panels stay until closed
                else:
                    kept = host["windows"] if isinstance(host.get("windows"), dict) else {}  # (its apps' scales)
                    host["windows"] = {**kept, "port": int(v)}  # its Frametop windows instance (ft-layout window)
            elif k == "monitors" and v in ("on", "off"):
                monitors = host["monitors"] = v == "on"  # its monitors follow its display panels (ft_hostmonitors)
                host.pop("monitors_release", None)
            elif ft_remotekeys.apply_keyboard_kv(host, k, v):
                pass  # ft-appless reloads kb_layout and keymap within 2 s
            else:
                raise RuntimeError(f"remote host: {kv!r}? (route=auto|network|dongle direct=ADDRESS[,ADDRESS]|none "
                                   "mic=on|off input=on|off|keyboard|mouse clipboard=on|off windows=PORT|off monitors=on|off "
                                   "kb_layout=qwerty|dvorak|dvorak-qwerty-cmd|colemak|none keymap=FROM:TO[,...]|none)")
        save_layout(layout)
        if monitors is not None:
            import ft_hostmonitors   # (its own module: a PC's monitors)
            forget_pc_spots()   # (a real monitor's panel shows a KDE snap only with the switch on)
            # a hidden real monitor's panel puts its monitor away only with the switch on: its stream
            # stops before the plan turns the monitor off, and starts once it's the PC's own (#23)
            mine = [(n, h, d) for n, h, d in remote_displays(layout) if h is host and d.get("hidden") is True]
            try:
                sock = screens_socket() if mine else None
            except RuntimeError as e:
                sock = None
                log(f"its hidden displays: {e}")
            if monitors:
                if sock:
                    reconcile_streams(sock, layout, mine)
                ft_hostmonitors.sync(host, log)
                send_pc_layouts([host])  # its real monitors follow VR
            else:
                if not ft_hostmonitors.release(host, log):
                    _set_release_owed({host.get("name")}, True)  # asked again before its next display stream
                send_pc_layouts([host])  # (back to their desk places: that layout first, and the PC says they're on,
                ids = [ft_hostmonitors.monitor_of(d) for _, _, d in mine if ft_hostmonitors.monitor_of(d)]
                # before a hidden one's stream is asked for: #23)
                if sock and ft_hostmonitors.wait_on(host, ids, log, force=True):
                    reconcile_streams(sock, layout, mine)
        if not restart:
            return
        # Its streams start over the new way, their panels where they are (ft-screens keeps
        # their places across a stop in the same run).
        try:
            sock = screens_socket()
            running = remotes_running(sock) or {}
            for n, h, d in remote_displays(layout):
                if h is host and n in running and not d.get("off"):
                    sock.ask(f"remote {n} stop again")   # (not its end: its PC keeps its session)
                    start_remote(sock, n, h, d)
                    log(f"{d['id']}: starting over")
        except RuntimeError as e:
            log(f"saved; not applied now: {e}")
        return
    if what in ("connect", "disconnect") and len(args) >= 2:
        layout = load_layout()
        found = [find_display(layout, i) for i in args[1:]]
        if what == "disconnect":
            # A window panel has nothing to come back to: its window goes back on the PC now,
            # so the PC's cursor and the window don't wait a minute on an output nobody sees.
            import ft_windows   # (its own module: the host's windows API)
            for _, host, d in [f for f in found if f[2].get("window")]:
                ft_windows.window_close(layout, host, d)
                log(f"disconnected {d['id']}")
            found = [f for f in found if not f[2].get("window")]
            if not found:
                return
        for _, _, d in found:
            if what == "connect":
                d.pop("off", None)
            else:
                d["off"] = True
        save_layout(layout)
        if what == "connect":
            sync_monitors([h for _, h, _ in found])  # a monitor turned off for this panel comes back first
            # Back where it was if ft-screens still knows (this run); else placed like the
            # others, from where you look now. One hidden with its monitor put away gets no stream
            # (no virtual monitor made while it's hidden: #23), only its place.
            try:
                sock = screens_socket()
                unplaced = reconcile_streams(sock, layout, found)
            except RuntimeError as e:
                log(f"saved; not started now: {e}")
                return
            for _, _, d in found:
                log(f"connected {d['id']}" + ("" if d["id"] in unplaced else " (where it was)"))
            send_pc_layouts([h for _, h, _ in found])  # placed now: their KDE PCs' layouts follow
            return
        try:
            sock = screens_socket()
            for n, _, d in found:
                sock.ask(f"remote {n} stop")
                log(f"disconnected {d['id']}")
        except RuntimeError as e:
            log(f"saved; not stopped now: {e}")
        # Its monitor goes off while the others stream; after the last one, they all go back.
        sync_monitors([h for _, h, _ in found])
        send_pc_layouts([h for _, h, _ in found])
        return
    if what == "pc-layout":
        # (ft-screens) remote panels N... (screen numbers) moved: their KDE PCs' layouts follow
        if not all(a.isdigit() for a in args[1:]):
            raise RuntimeError("remote pc-layout [N...]")
        layout = load_layout()
        moved = {int(a) for a in args[1:]}
        hosts = [h for n, h, d in remote_displays(layout) if not moved or n in moved]
        return send_pc_layouts(hosts)
    if what == "pc-centre":
        # (ft-screens) a PC display panel N... went live with its PC's centre panel unknown (the PC asleep
        # when its layout went): the PC asked again, and ft-screens told (#50)
        if not args[1:] or not all(a.isdigit() for a in args[1:]):
            raise RuntimeError("remote pc-centre N...")
        layout = load_layout()
        live = {int(a) for a in args[1:]}
        hosts = list({id(h): h for n, h, d in remote_displays(layout) if n in live}.values())
        return tell_pc_centres(screens_socket(), hosts)
    if what == "pc-refresh":
        # (ft-layout's own) a KDE PC's layout sent again once the PC has made its pending virtual monitors
        names = [a for a in args[1:] if not a.startswith("--resized=")]
        resized = next((json.loads(a.partition("=")[2]) for a in args[1:] if a.startswith("--resized=")), None)
        if not names or (resized is not None and not isinstance(resized, dict)):
            raise RuntimeError("remote pc-refresh NAME... [--resized=JSON]")
        return pc_refresh(set(names), resized)
    if what == "pc-spot":
        # (ft-screens) where a dragged PC panel would snap in its PC's KDE layout: its glow, asked
        # as kde-spot asks for a desktop screen
        import ft_joins
        n, pose, join, broken, gen, curve = ft_joins.parse_spot(args[1:])
        return pc_spot(screens_socket(), load_layout(), n, pose, join, broken, gen, curve)
    if what == "away":
        import ft_remoteaway   # (its own module: the streams wait while the headset is off)
        return ft_remoteaway.command(sys.modules[__name__], args[1:])
    if what in ("kwin-windows", "kwin-add", "kwin-size"):
        import ft_kwinwindows   # (its own module: a KDE PC's windows, KWin Window Stream)
        return ft_kwinwindows.command(what, args[1:])
    if what == "cancel-pin" and len(args) == 1:
        import ft_pinpair   # ends a remote add --pin that waits for its PIN
        return print("cancelled" if ft_pinpair.cancel() else "no pairing waits for a PIN")
    if what == "monitors" and len(args) == 2:
        code, out, err = run_stream("monitors", args[1])
        if code:
            raise RuntimeError(err.strip() or out.strip() or "ft-stream monitors failed")
        print(out.strip())
        return
    if what == "auth" and len(args) >= 2:
        code, out, err = run_appless("auth", *args[1:], timeout=30, stdin=sys.stdin.read())
        if code:
            raise RuntimeError((err or out).strip() or "ft-appless auth failed")
        print(out.strip())
        return
    if what == "add" and len(args) >= 4:
        host_name, address, app = args[1], args[2], args[3]
        rest = args[4:]
        login = "--login" in rest  # the Web UI login on stdin: a Sunshine instance's pairing
        pin = "--pin" in rest  # a PIN typed in on the host: any Moonlight host (issue 107)
        rest = [a for a in rest if a not in ("--login", "--pin")]
        opts = dict(zip(rest[0::2], rest[1::2]))
        unknown = set(opts) - {"--size", "--fps", "--bitrate", "--label", "--client", "--port"}
        if unknown or len(rest) % 2 or (login and pin):
            raise RuntimeError("remote add: options are --size WxH --fps F --bitrate KBPS --label TEXT --client NAME "
                               "--port PORT, and --login or --pin")
        if not re.fullmatch(r"[A-Za-z0-9.:-]+", address) or not app_ok(app):
            raise RuntimeError("remote add: the address or app has other characters")
        if pin and is_apple_app(app):
            raise RuntimeError("remote add: --pin is for a Moonlight host; a Mac signs in with --login")
        known = next((h for h in load_layout().get("hosts", []) if h.get("name") == host_name), None)
        if known and (known.get("kind") == "apple") != is_apple_app(app):
            raise RuntimeError(f"remote add: {host_name} is {'a Mac' if known.get('kind') == 'apple' else 'a Moonlight host'}; "
                               "its displays all use the same kind of app")
        port = opts.get("--port", "")
        if port and not (port.isdigit() and 1024 < int(port) < 65535):
            raise RuntimeError("remote add: --port is a port number")
        port = int(port) if port else 0
        # Every option is checked here, before pairing: a bad one leaves no client on the host.
        for k in ("--fps", "--bitrate"):
            if k in opts and not opts[k].isdigit():
                raise RuntimeError(f"remote add: {k} is a whole number, not {opts[k]!r}")
        fps, bitrate = int(opts.get("--fps", 60)), int(opts.get("--bitrate", 0))
        if "--size" in opts and not re.fullmatch(r"\d+x\d+", opts["--size"].lower()):
            raise RuntimeError(f"remote add: --size is WxH, not {opts['--size']!r}")
        layout = load_layout()
        displays = remote_displays(layout)
        if len(displays) >= REMOTE_MAX:
            raise RuntimeError(f"at most {REMOTE_MAX} remote displays")
        apple = is_apple_app(app)
        if opts.get("--label"):
            label = opts["--label"]
        elif app == "monitor" or app.startswith("apple:virtual"):
            label = "Virtual"
        elif app == "apple:physical":
            label = "Main"
        else:
            label = app.split(":", 1)[-1]
        ids = {d["id"] for _, _, d in displays}
        display_id = base = slug(f"{host_name}-{label}")
        for k in range(2, 100):
            if display_id not in ids:
                break
            display_id = f"{base}-{k}"
        client = opts.get("--client") or f"frametop-{display_id}"
        if not re.fullmatch(r"[A-Za-z0-9._-]+", client):
            raise RuntimeError("remote add: the client name has other characters")
        if apple:
            size = [3840, 2160] if app in ("apple:virtual", "apple:virtual@2") else [1920, 1080]
        else:
            size = [2560, 1440]
        if "--size" in opts:
            size = list(stream_size(*(int(v) for v in opts["--size"].lower().split("x"))))
        elif app.startswith("display:"):  # the monitor's own resolution
            code, out, _ = run_stream("monitors", address)
            try:
                for m in (json.loads(out[out.index("["):]) if code == 0 else []):
                    if m.get("device_id") == app[8:]:
                        res = m["info"]["resolution"]
                        size = [int(res["width"]), int(res["height"])]
            except (ValueError, KeyError, TypeError):
                pass
        target = f"{address}:{port}" if port else address
        if apple:
            # A Mac's Screen Sharing: its login, checked over SRP and kept by ft-appless (0600),
            # or the one it has. Nothing goes on the Mac, so there's nothing to undo below.
            code, out, err = (run_appless("auth", target, "--login", timeout=30, stdin=sys.stdin.read()) if login
                              else run_appless("check", target, timeout=10))
            if code:
                raise RuntimeError(f"authenticating with {address} failed: {(err or out).strip()}")
        elif login:
            code, out, err = run_stream("pair", target, "--id", client, "--login", timeout=30, stdin=sys.stdin.read())
        elif pin:
            import ft_pinpair
            code, out, err = run_stream_live("pair", target, "--id", client, "--pin")
            if code == ft_pinpair.TIMED_OUT:
                err = f"no PIN typed in on the host within {ft_pinpair.PIN_PAIR_S // 60} minutes"
            elif code == ft_pinpair.CANCELLED:
                err = "cancelled"
        else:
            code, out, err = run_stream("pair", target, "--id", client, timeout=30)
        if code:
            raise RuntimeError(f"pairing {client} with {address} failed: {(err or out).strip()}")
        log(out.strip().splitlines()[-1] if out.strip() else f"ready for {address}" if apple else f"paired {client}")
        try:
            # The layout as it is now: a pairing can take minutes (a PIN), and what changed
            # meanwhile (another host added, a panel moved) stays.
            layout = load_layout()
            displays = remote_displays(layout)
            if len(displays) >= REMOTE_MAX:
                raise RuntimeError(f"at most {REMOTE_MAX} remote displays")
            ids = {d["id"] for _, _, d in displays}
            for k in range(2, 100):
                if display_id not in ids:
                    break
                display_id = f"{base}-{k}"
            remote_add_save(layout, host_name, address, port, {
                "id": display_id, "client": client, "app": app, "label": label, "size": size, "fps": fps,
                "bitrate": bitrate, "metres": round(max(1.0, size[0] / REMOTE_PIXELS_PER_METRE), 3)},
                kind="apple" if apple else "pin" if pin else None)
        except BaseException:
            if apple:
                raise
            # Nothing saved: the client just paired would be left on the host with no display,
            # unless a display saved during the wait uses that client name too.
            try:
                shared = any(d.get("client") == client for _, _, d in remote_displays(load_layout()))
            except Exception:
                shared = False
            if shared:
                log(f"kept {client}'s pairing, which another display uses")
                raise
            code, out, err = run_stream("unpair", target, "--id", client, timeout=30)
            if code:
                log(f"unpairing {client} from {address} failed too: {(err or out).strip()}")
            else:
                log(f"unpaired {client}: the display wasn't saved")
            raise
        print(display_id)
        start_remotes_now(layout, {display_id})
        return
    if what == "set" and len(args) >= 3:
        layout = load_layout()
        n, host, d = find_display(layout, args[1])
        rerouted = False
        for kv in args[2:]:
            k, _, v = kv.partition("=")
            route, dot, key = k.partition(".")
            if d.get("window") and k in ("mode", "scale"):
                raise RuntimeError("remote set: a window's scale is ft-layout window scale N SCALE" if k == "scale" else
                                   "remote set: a window has no monitor of its own to put in a mode")
            if k == "size" and re.fullmatch(r"\d+x\d+", v.lower()):
                d["size"] = list(stream_size(*(int(x) for x in v.lower().split("x"))))
                if d.get("window"):
                    import ft_windows   # (its own module: the host's windows API)
                    ft_windows.fit_scale(d)
            elif k in ("fps", "bitrate") and v.isdigit():
                d[k] = int(v)
            elif k == "label" and v:
                d["label"] = v
            elif k == "metres" and re.fullmatch(r"\d+(\.\d+)?", v) and 0.15 <= float(v) <= 12:
                d["metres"] = float(v)
            elif k == "app" and app_ok(v):
                d["app"] = v
            elif k == "mode" and (v == "own" or re.fullmatch(r"\d+x\d+@\d+", v)):
                # The mode its monitor is put in (a host whose monitors follow its panels); a
                # size= after it is the stream's, for a monitor turned a quarter.
                if v == "own":
                    d.pop("mode", None)
                else:
                    w, h, mhz = (int(x) for x in re.split(r"[x@]", v))
                    d["mode"] = {"width": w, "height": h, "refresh_mhz": mhz}
                    d["size"] = list(stream_size(w, h))
            elif k == "scale" and (v == "own" or (re.fullmatch(r"\d+(\.\d+)?", v) and 0.5 <= float(v) <= 4)):
                # Its monitor's scale on the PC (a host whose monitors follow its panels): the
                # PC's desktop size, not the stream's.
                if v == "own":
                    d.pop("scale", None)
                else:
                    d["scale"] = float(v)
            elif dot and route in ft_routes.NAMES and ft_routes.parsed(key, v)[0]:
                # (a size there is the stream's through that route alone: the panel stays as wide as it is)
                ft_routes.keep(d, route, key, ft_routes.parsed(key, v)[1])
                rerouted = True
            elif ft_remotekeys.apply_keyboard_kv(d, k, v):
                pass  # ft-appless reloads kb_layout and keymap within 2 s
            else:
                raise RuntimeError(f"remote set: {kv!r}? (size=WxH fps=F bitrate=KBPS label=TEXT app=APP metres=M "
                                   f"mode=WxH@MHZ|own scale=0.5..4|own {ft_routes.USAGE} "
                                   "kb_layout=qwerty|dvorak|dvorak-qwerty-cmd|colemak|none keymap=FROM:TO[,...]|none)")
        save_layout(layout)
        keys = {kv.partition("=")[0] for kv in args[2:]}
        if keys & {"size", "mode", "scale", "app"}:
            sync_monitors([host])  # another size, mode or scale, or another monitor: before the stream starts over
            send_pc_layouts([host])  # (its size in KDE)
        # Disconnected: the new settings are for its next connection. A scale changes the PC's
        # desktop, not the stream, so the stream goes on.
        import ft_hostmonitors
        if not ft_hostmonitors.streams(host, d) or keys == {"scale"}:   # (put away while hidden: its next show)
            return
        # A virtual monitor's stream starting over at another size: the layout just sent sized it by its
        # output as it is, which stays live until the replacement makes it anew; sent again once it has.
        resized = resized_output(host, d) if keys & {"size", "mode"} or any(k.endswith(".size") for k in keys) else None
        try:
            sock = screens_socket()
            if rerouted and n in (remotes_running(sock) or {}):
                # ft-screens starts a stream over only when what it passes changes, and a route's
                # settings are ft-stream/ft-appless's own, so it starts over here, its panel where it is
                # (not its end: its PC keeps its session).
                sock.ask(f"remote {n} stop again")
            start_remote(sock, n, host, d)  # starts over with the new settings
        except RuntimeError as e:
            log(f"saved; not applied now: {e}")
            return
        if resized:
            refresh_pc_layouts([host["name"]], {host["name"]: resized})
        return
    if what == "remove" and len(args) == 2:
        layout = load_layout()
        n, host, d = find_display(layout, args[1])
        try:
            screens_socket().ask(f"remote {n} stop")
            time.sleep(2)  # its stream releases a Remote Monitor or SLVirtualDisplay on the way out
        except RuntimeError:
            pass
        host["displays"].remove(d)  # the host stays (Frametop Settings removes hosts)
        for profile in layout.get("profiles", {}).values():
            profile.get("remote", {}).pop(d["id"], None)
        save_layout(layout)
        sync_monitors([host])  # its monitor goes off while the host's other panels stream
        send_pc_layouts([host])
        if is_apple_app(d.get("app")):
            # A Mac keeps no pairing; its login stays for its other displays, until Frametop
            # Settings forgets the host (ft_hostsignin.forget).
            log(f"removed {d['id']}")
            return
        # A KDE PC's window panels use one of its displays' clients (ft_kwinwindows): the pairing
        # stays while another panel of the host uses it.
        if any(other.get("client") == d["client"] for other in host.get("displays", [])):
            log(f"removed {d['id']}; kept {d['client']}'s pairing, which another panel uses")
            return
        code, out, err = run_stream("unpair", display_target(host, d), "--id", d["client"], timeout=30)
        said = (out or err).strip().splitlines()
        log(f"removed {d['id']}; {said[-1] if said else f'unpair exited {code}'}")
        return
    raise RuntimeError("remote list | monitors ADDRESS | auth ADDRESS [options] | add HOST ADDRESS APP [options] | "
                       "set ID KEY=VALUE... | host NAME route=...|direct=...|mic=...|input=...|clipboard=...|monitors=...|kb_layout=...|keymap=... | "
                       "connect ID... | disconnect ID... | away on|off | remove ID"
                       " | kwin-windows HOST | kwin-add HOST WINDOW [options] | kwin-size N WxH METRES")


def apply(wait=0):
    return apply_screens(wait) if backend() == "screens" else apply_gamescope(wait)


def capture():
    """Where the screens are now as the custom layout. It's no longer a named one's until
    `save NAME` (placed by hand since)."""
    screens = capture_screens() if backend() == "screens" else capture_gamescope()
    layout = load_layout()
    if layout.pop("active", None) is not None:
        save_layout(layout)
    return screens


# ---------------------------------------------------------------- named layouts

def layout_names(layout):
    return sorted(layout.get("layouts", {}), key=str.casefold)


def check_name(name):
    name = " ".join(name.split())
    if not name or len(name) > 40:
        raise RuntimeError("a layout's name needs 1 to 40 characters")
    return name


def save_named(layout, name):
    """The custom arrangement (as captured) under `name`, replacing one of that name, and
    in use."""
    name = check_name(name)
    screens = [s for s in layout.get("screens", [])[:screen_count(layout)] if "pos" in s]
    if not screens:
        raise RuntimeError("nothing to save: no arrangement captured")
    named = [{k: s[k] for k in SPATIAL if k in s} for s in screens]
    if backend() == "screens":
        for i, (entry, s) in enumerate(zip(named, screens)):
            entry["size"] = list(screen_pixels(layout, i))
            entry["curve_radius"] = round(max(0.0, float(s.get("curve_radius", 0) or 0)), 3)
    layout.setdefault("layouts", {})[name] = named
    # The remote displays connected now, like the apps open now.
    # (their radius set by hand too, 0 for automatic, as a desktop screen's above)
    import ft_curveradius
    remote = {d["id"]: dict({k: d[k] for k in SPATIAL if k in d}, curve_radius=round(ft_curveradius.of(d), 3))
              for _, _, d in remote_displays(layout) if not d.get("off") and "pos" in d}
    profile = layout.setdefault("profiles", {}).setdefault(name, {})
    if remote:
        profile["remote"] = remote
    else:
        profile.pop("remote", None)
    layout["mode"], layout["active"] = "custom", name
    return name


def use_named(layout, name):
    """Make a named layout the custom arrangement (not arranged yet). A layout saved with
    fewer screens leaves the others where the preset would put them, or where they were
    saved last; one saved with more keeps its extra screens for later. A screen's resolution
    and its curve radius set by hand become the ones the layout was saved with (apply_screens
    sends them); a layout saved before they kept them leaves them as they are."""
    saved = layout.get("layouts", {}).get(name)
    if saved is None:
        raise RuntimeError(f"no layout called {name!r}")
    count = screen_count(layout)
    preset = plan(dict(layout, mode="preset"), count)
    screens = layout.setdefault("screens", [])
    while len(screens) < count:
        screens.append({})
    for i in range(count):
        if i < len(saved):
            for k in SPATIAL:
                screens[i].pop(k, None)
            screens[i].update(json.loads(json.dumps({k: v for k, v in saved[i].items() if k in SCREEN_KEPT})))
        elif "pos" not in screens[i]:
            screens[i].update({"pos": list(preset[i]["pos"]), "face": list(preset[i]["face"]),
                               "roll": preset[i]["roll"]})
    profile_remotes(layout, name)
    layout["mode"], layout["active"] = "custom", name


def rename_named(layout, old, new):
    new = check_name(new)
    named = layout.get("layouts", {})
    if old not in named:
        raise RuntimeError(f"no layout called {old!r}")
    if new != old and new in named:
        raise RuntimeError(f"there's already a layout called {new!r}")
    named[new] = named.pop(old)
    profiles = layout.get("profiles", {})
    if old in profiles:
        profiles[new] = profiles.pop(old)
    if layout.get("default_profile") == old:
        layout["default_profile"] = new
    if layout.get("active") == old:
        layout["active"] = new
    return new


def delete_named(layout, name):
    """The screens stay where the layout put them, as an unnamed custom arrangement."""
    if layout.get("layouts", {}).pop(name, None) is None:
        raise RuntimeError(f"no layout called {name!r}")
    layout.get("profiles", {}).pop(name, None)
    if layout.get("default_profile") == name:
        layout.pop("default_profile")
    if layout.get("active") == name:
        layout.pop("active")


# ---------------------------------------------------------------- profiles (docs/profiles.md)

# The settings apps Frametop Settings replaced (DEE-344), which profiles kept (user, 2026-10-28):
# a profile saved with one open leaves it out now (ft-floatd's open_profile, and its list in
# Frametop Settings). Their windows were saved by desktop file name ("app"), or, with none
# matching, by command line and window class (Remote Access, a GTK app: org.frametop.RemoteAccess).
RETIRED_APPS = ("ft-input-settings", "ft-display-settings", "ft-remote-displays", "ft-remote-settings",
                "org.frametop.RemoteAccess")


def retired_entry(entry):
    """Whether a profile's window entry is one of the retired settings apps."""
    if entry.get("app") in RETIRED_APPS or entry.get("class") in RETIRED_APPS:
        return True
    return any(os.path.basename(str(arg)) in RETIRED_APPS for arg in entry.get("cmd") or [])


def ask_float(text, timeout=6.0):
    """ft-floatd (floating windows, in the desktop's session); None if it isn't running."""
    return ftipc.ask(FLOAT, text, timeout)


def capture_profile(layout, name):
    """The desktop's apps and hidden screens into profile `name` (kept as they were if
    ft-floatd doesn't answer)."""
    hidden = [i + 1 for i in range(screen_count(layout)) if screen_entry(layout, i).get("hidden")]
    profile = layout.setdefault("profiles", {}).setdefault(name, {})
    profile["hidden"] = hidden
    remote = profile.get("remote", {})  # the ones connected (save_named)
    for _, _, d in remote_displays(layout):
        if d["id"] in remote:
            remote[d["id"]]["hidden"] = bool(d.get("hidden"))
    import ft_desktopless
    ft_desktopless.capture(layout, profile)
    capture_tiles(layout, profile, name)
    reply = ask_float("windows")
    if reply and reply.startswith("ok "):
        profile["windows"] = json.loads(reply[3:])
        log(f"profile {name!r}: {len(profile['windows'])} windows, hidden screens {hidden or 'none'}")
    else:
        log(f"profile {name!r}: the apps weren't saved ({reply or 'ft-floatd is not running'})")


def tile_panels(layout):
    """{panel number: what it is} for the panels a profile keeps the dashboard tiles of
    (layout_tiles.py): the desktop's screens and the remote displays connected."""
    panels = {i + 1: f"screen:{i + 1}" for i in range(native_count(layout))}
    panels.update((n, f"remote:{d['id']}") for n, _, d in remote_displays(layout) if not d.get("off") and d.get("id"))
    return panels


def tile_memory_keys(layout):
    """{a profile's tile key: ft-screens' tile memory's} for the desktop's screens and every remote
    display, connected or not (screens/vr.cpp's TileKnown names them by what is streamed)."""
    keys = {f"screen:{i + 1}": f"screen:{i + 1}" for i in range(native_count(layout))}
    for _, h, d in remote_displays(layout):
        if d.get("id") and d.get("app") and h.get("address"):
            keys[f"remote:{d['id']}"] = f"remote:{display_target(h, d)}/{d['app']}"
    return keys


def capture_tiles(layout, profile, name):
    """The screens anchored to the dashboard now, and where they tile, into a profile (kept as
    they were if ft-screens doesn't answer, or is older than the tiles)."""
    if backend() != "screens":
        return
    import layout_tiles
    try:
        profile["tiles"] = layout_tiles.capture(screens_socket().ask, tile_panels(layout))
    except (RuntimeError, ValueError) as e:
        log(f"profile {name!r}: the dashboard tiles weren't saved ({e})")


def use_tiles(layout, name):
    """A profile's dashboard tiles back, after its screens are placed (a profile saved before
    them leaves the tiles as they are)."""
    saved = layout.get("profiles", {}).get(name, {}).get("tiles")
    if backend() != "screens" or not isinstance(saved, list):
        return
    import layout_tiles
    saved = [t for t in saved if isinstance(t, list) and len(t) == 2 and all(isinstance(v, str) for v in t)]
    try:
        for reply in layout_tiles.restore(screens_socket().ask, saved, tile_panels(layout), tile_memory_keys(layout)):
            if ", " in reply:   # "ok N set, M not": ones it couldn't place
                log(f"dashboard tiles: {reply[3:]}")
    except RuntimeError as e:
        log(f"dashboard tiles: {e}")


def use_hidden(layout, name):
    """A profile's hidden screens as the screens' own setting (applied with the arrangement)."""
    profile = layout.get("profiles", {}).get(name)
    if profile is None:
        return
    hidden = set(profile.get("hidden", []))
    screens = layout.setdefault("screens", [])
    for i in range(screen_count(layout)):
        while len(screens) <= i:
            screens.append({})
        if i + 1 in hidden:
            screens[i]["hidden"] = True
        else:
            screens[i].pop("hidden", None)
    remote = profile.get("remote", {})
    for _, _, d in remote_displays(layout):
        if "hidden" in remote.get(d.get("id"), {}):
            if remote[d["id"]]["hidden"]:
                d["hidden"] = True
            else:
                d.pop("hidden", None)


def open_apps(name, wait=0):
    """Have ft-floatd open a profile's apps (waiting up to `wait` seconds for it to start)."""
    if not load_layout().get("profiles", {}).get(name, {}).get("windows"):
        return
    deadline = time.time() + wait
    while True:
        reply = ask_float(f"profile {name}")
        if reply is not None or time.time() >= deadline:
            break
        time.sleep(1)
    log(f"apps: {reply or 'ft-floatd is not running'}")


def launcher_name(name):
    slug = re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-") or "profile"
    return f"frametop-profile-{slug}.desktop"


def write_launchers(layout):
    """A launcher entry for each profile (SteamVR's Launch a program list, the Application
    Launcher, KRunner), and none for ones that are gone."""
    os.makedirs(LAUNCHERS, exist_ok=True)
    want = {}
    for name in layout_names(layout):
        # Quoted for Exec (\" \` \$ \\), then each backslash doubled for the key file.
        quoted = ('"' + re.sub(r'(["`$\\])', r"\\\1", name) + '"').replace("\\", "\\\\")
        want[launcher_name(name)] = "\n".join([
            "[Desktop Entry]", "Type=Application", f"Name=Frametop: {name}",
            "Comment=Open the Frametop desktop in this profile: its screens and apps",
            f"Exec={os.path.join(REPO, 'layout', 'ft-layout')} open {quoted}",
            "Icon=preferences-desktop-display", "Categories=Utility;", "X-Frametop-Profile=true", ""])
    for f in os.listdir(LAUNCHERS):
        if f.startswith("frametop-profile-") and f.endswith(".desktop") and f not in want:
            os.remove(os.path.join(LAUNCHERS, f))
    for f, text in want.items():
        path = os.path.join(LAUNCHERS, f)
        try:
            with open(path) as old:
                if old.read() == text:
                    continue
        except OSError:
            pass
        with open(path, "w") as out:
            out.write(text)


def start_profile(layout):
    """The profile the desktop starts with: FT_PROFILE, else default_profile."""
    name = os.environ.get("FT_PROFILE") or layout.get("default_profile")
    return name if name and name in layout.get("layouts", {}) else None


def desktop_running():
    if quick_only():
        return False  # Quick Access alone: the desktop is closed
    try:
        screens_socket().ask("screens", timeout=2)
        return True
    except RuntimeError:
        return False


def run_session(setenv, what):
    """The session script in its own unit, frametop-desktop (as desktops.sh start does), with
    setenv's NAME=VALUE settings."""
    if subprocess.run(["pgrep", "-x", "vrcompositor"], capture_output=True).returncode != 0:
        raise RuntimeError("SteamVR isn't running")
    subprocess.run(["systemctl", "--user", "reset-failed", "frametop-desktop"], capture_output=True)
    session = os.path.join(REPO, "session", "frametop-session.sh")
    r = subprocess.run(["systemd-run", "--user", "--collect", "--quiet", "--unit", "frametop-desktop"] +
                       [f"--setenv={e}" for e in setenv] +
                       ["bash", "-c", f'exec "{session}" > /tmp/frametop-session.log 2>&1'],
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"couldn't start {what}: {r.stderr.strip()}")


def start_desktop(profile):
    """Start the Frametop desktop in a profile (as desktops.sh start does)."""
    run_session([f"FT_PROFILE={profile}"], "the desktop")
    log(f"starting the desktop in {profile!r}")


def session_running():
    """Whether a Frametop session runs or is starting: the desktop (either backend) or streams
    only. Its unit is there before ft-screens is (the container takes seconds to start)."""
    return any(subprocess.run(argv, capture_output=True).returncode == 0 for argv in (
        ["pgrep", "-x", "ft-screens"], ["pgrep", "-f", "[v]r-overlay-key frametop "],
        ["systemctl", "--user", "is-active", "--quiet", "frametop-desktop"]))


def streams_command(args):
    """ft-layout streams start|stop: the remote displays without the desktop."""
    if args == ["start"]:
        if backend() != "screens":
            raise RuntimeError("streaming without the desktop needs the screens backend (BACKEND=screens)")
        if session_running():
            log("streams only" if streams_only() else "the Frametop desktop is running: its remote displays stream there")
            return 0
        run_session(["FT_STREAMS_ONLY=1"], "the streams")
        log("streaming the connected remote displays without the desktop")
        return 0
    if args == ["stop"]:
        if not streams_only():
            # Never the desktop: stopping it closes its windows.
            log("not streaming without the desktop" + (" (the Frametop desktop is running)" if session_running() else ""))
            return 0
        r = subprocess.run(["systemctl", "--user", "stop", "frametop-desktop"], capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"couldn't stop the streams: {r.stderr.strip()}")
        log("stopped streaming")
        return 0
    log("usage: ft-layout streams start|stop")
    return 2


# ---------------------------------------------------------------- KWin (scale, positions, primary)

def nested_env():
    """Environment of the running Frametop Plasma session (its private bus and runtime dir)."""
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open(f"/proc/{pid}/comm") as f:
                if f.read().strip() != "plasmashell":
                    continue
            with open(f"/proc/{pid}/environ", "rb") as f:
                env = dict(e.split("=", 1) for e in f.read().decode(errors="replace").split("\0") if "=" in e)
        except OSError:
            continue
        if env.get("XDG_RUNTIME_DIR", "").endswith("/frametop"):
            keep = ("DBUS_SESSION_BUS_ADDRESS", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XDG_CONFIG_HOME")
            return dict(os.environ, **{k: env[k] for k in keep if k in env})
    return None


def kwin_on_host():
    """Whether KWin's step goes to the host from this run (#60): ft-screens runs in Frametop's container
    and starts its ft-layout runs there, in the container's own user namespace, where the desktop's
    /proc/<pid>/environ can't be read (nested_env finds no desktop) and there's no kscreen-doctor. The
    host has both, as an ssh shell or Frametop Settings does. Not in streams only: no KWin anywhere."""
    return fthost.in_container() and not streams_only() and nested_env() is None


def scale_host_command():
    """`ft-layout scale` as it runs on the host, from the container. host-spawn itself where the
    container has it: distrobox-host-exec downloads it first when it wants a newer one, with no deadline
    (#60), and its session bus is the host's under /run/host, as distrobox-host-exec gives it.
    Else distrobox-host-exec (fthost); with neither, an error that says so."""
    me = os.path.join(REPO, "layout", "ft-layout")
    spawn = shutil.which("host-spawn")
    if spawn:
        return ["env", "-C", os.path.expanduser("~"),
                f"DBUS_SESSION_BUS_ADDRESS=unix:path=/run/host/run/user/{os.getuid()}/bus", spawn, "--no-pty", me, "scale",
                "--within", f"{HOST_SCALE_WITHIN:g}"]
    cmd = fthost.host_command(me, "scale", "--within", f"{HOST_SCALE_WITHIN:g}")
    if cmd[0] == me:
        raise RuntimeError("the Frametop desktop can't be reached from Frametop's container: "
                           "no host-spawn or distrobox-host-exec to run ft-layout scale on the host")
    return cmd


def scale_from_container():
    """`ft-layout scale` on the host (scale_host_command), one at a time: asked for while one is on its
    way (HOST_SCALE_PENDING held), it's asked for again (HOST_SCALE_AGAIN) and that one runs it once more
    after its own. The host run ends itself at HOST_SCALE_WITHIN (scale_within): flatpak's session helper
    keeps it going when its launcher here ends (#60). This side waits HOST_SCALE_TIMEOUT,
    then ends the launcher and whatever it started here (a download of host-spawn) and gives up waiting.
    The host run's own deadline (HOST_SCALE_DEADLINE_EXIT) counts as a timeout too. Asked for again behind
    a run that timed out, it still goes, once (S3); one asked for behind that one too, if it times out as
    well, is dropped, said in the log. Exit status: the host run's; 1 on a timeout."""
    cmd = scale_host_command()
    open(HOST_SCALE_AGAIN, "w").close()
    status, timeouts = 0, 0
    while True:
        with open(HOST_SCALE_PENDING, "w") as pending:
            if not take_lock(pending):
                log("kwin: a run on the host is already under way; it does this one too")
                return 0
            while os.path.exists(HOST_SCALE_AGAIN):
                if timeouts > 1:
                    try:
                        os.unlink(HOST_SCALE_AGAIN)
                    except FileNotFoundError:
                        pass
                    log("kwin: the host didn't answer twice; dropped the run asked for meanwhile")
                    return 1
                try:
                    os.unlink(HOST_SCALE_AGAIN)
                except FileNotFoundError:
                    pass
                try:
                    proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, start_new_session=True)
                except OSError as e:
                    log(f"kwin: can't run on the host: {e}")
                    return 1
                try:
                    status = proc.wait(timeout=HOST_SCALE_TIMEOUT)
                except subprocess.TimeoutExpired:
                    if proc.pid > 0:
                        try:
                            os.killpg(proc.pid, signal.SIGKILL)
                        except OSError:
                            pass
                    proc.wait()
                    log(f"kwin: gave up waiting {HOST_SCALE_TIMEOUT:g} s for ft-layout scale on the host "
                        f"(it ends itself at {HOST_SCALE_WITHIN:g} s)")
                    status, timeouts = 1, timeouts + 1
                if status == HOST_SCALE_DEADLINE_EXIT:   # (the host's own deadline: a timeout too, #60)
                    status, timeouts = 1, timeouts + 1
        if not os.path.exists(HOST_SCALE_AGAIN):   # (asked for after the last look, while this held it)
            return status


class ScaleDeadline(BaseException):
    """scale_within's alarm: a BaseException, so no `except` in the KWin step (RuntimeError, OSError)
    takes it for its own; subprocess.run ends its child (kscreen-doctor) on the way out."""


def scale_within(argv, seconds):
    """`ft-layout scale --within SECONDS`, as the container starts it on the host: main(argv), ended at
    `seconds` with what it started, its hold on the layout lock let go. Flatpak's session helper keeps a
    host command going after its launcher in the container is gone (#60), so the deadline is
    the host run's own."""
    def ring(signum, frame):
        raise ScaleDeadline()
    before = signal.signal(signal.SIGALRM, ring)
    try:
        signal.setitimer(signal.ITIMER_REAL, seconds)
        return main(argv)
    except ScaleDeadline:
        log(f"kwin: ft-layout scale didn't finish in {seconds:g} s; ended")
        return HOST_SCALE_DEADLINE_EXIT
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
        signal.signal(signal.SIGALRM, before)


def outputs(env):
    """KWin's outputs for the screens, in screen order (WL-0, WL-1, ...)."""
    try:
        data = json.loads(subprocess.run(["kscreen-doctor", "-j"], capture_output=True, text=True, env=env,
                                         timeout=10).stdout)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return []
    outs = [o for o in data.get("outputs", []) if o.get("connected")]
    if backend() == "screens":
        # Outputs after the screens are spares for floating windows (ft-floatd places them).
        count = screen_count()
        outs = [o for o in outs if not re.fullmatch(r"WL-(\d+)", o.get("name", "")) or
                int(o["name"][3:]) < count]
    return sorted(outs, key=lambda o: [int(t) if t.isdigit() else t for t in re.split(r"(\d+)", o.get("name", ""))])


KSCREEN_ROTATION = {1: "normal", 2: "left", 4: "inverted", 8: "right"}  # kscreen-doctor -j "rotation"


def disabled_screens(layout, count):
    """The 0-based screens whose KWin outputs are off: those hidden on their own (#23, the user's
    decision: like a PC's monitor, and KWin moves their windows to the screens left), but never
    every one: with all of them hidden, the taskbar's screen (primary_screen) stays on."""
    hidden = {i for i in range(count) if screen_entry(layout, i).get("hidden")}
    if count and len(hidden) == count:
        hidden.discard(primary_screen(layout))
    return hidden


def arrangement(sizes, layout=None):
    """KWin's output positions for the screens of logical `sizes` [(w, h)], by the KDE layout rule
    (kde_layout.py) from where they are around you, centred on Screen 1 (the centre panel; while
    it's hidden, the screen joined to it nearest it, #23): {0-based index: (x, y)}, for each screen
    whose output is on. A hidden screen's output is off (disabled_screens); those pinned to a wrist
    or to your head (Keep in View) are left out of it and go after it, at its right end. None when
    there's nothing to go by (gamescope, no ft-screens)."""
    layout = layout or load_layout()
    got = kde_arranged(sizes, layout)
    if got is None:
        return None
    off = disabled_screens(layout, len(sizes))
    return kde_layout.parked(got["positions"], dict(enumerate(sizes)), sorted(set(got["off"]) - off))


def kde_arranged(sizes, layout=None, moved=None, sock=None):
    """kde_layout.arrange_joined's result for the Frame desktop's screens as they are round you now
    (arrangement), or None. `moved`: (0-based index, its "get", its join (to, rel, point) 1-based or
    None[, the screens (1-based) whose joins to it won't hold there]): that screen where a hand would
    drop it (ft_joins.kde_spot, the edge snap's glow), its joins as the drop will leave them."""
    if backend() != "screens":
        return None
    layout = layout or load_layout()
    try:
        sock = sock or screens_socket()
        eye = tuple(map(float, sock.ask("head").split()[1:4]))
        gets = [parse_get(sock.ask(f"get {i + 1}")) for i in range(len(sizes))]
        import ft_joins
        live = ft_joins.live(sock)
    except (RuntimeError, ValueError, IndexError):
        return None
    if moved is not None:
        i, get, join, *rest = moved
        gets[i] = get
        live = dict(live or {})
        if join:
            live[i + 1] = join
        else:
            live.pop(i + 1, None)
        for m in (rest[0] if rest else ()):   # (joins to it the drop breaks: edgesnap::Holds)
            if m in live and live[m][0] == i + 1:
                del live[m]
    joins = ft_joins.kde_joins(layout, live, len(sizes))
    monitors = [{"name": i, "size": sizes[i], "panel": g if g["hand"] == "none" else None,   # (pinned: none)
                 "hidden": bool(screen_entry(layout, i).get("hidden"))} for i, g in enumerate(gets)]
    screen_1 = 0   # the centre panel: the Frame's desktop has no primary monitor (GLOSSARY.md)
    # (screens joined in VR at the snap points they're snapped at there: ft-screens' joins, or the file's)
    return kde_layout.arrange_joined(monitors, eye, screen_1, joins)


def send_layout_scales(layout, count):
    """The layout's scale for each screen to ft-screens. It gives KWin 6.6 that as its
    preferred scale, with a logical configure size, and undoes it on pointer input (panel
    pixels / scale), which KWin's nested backend doesn't."""
    if backend() != "screens":
        return
    sock = screens_socket()
    for i in range(count):
        sock.ask(f"scale {i + 1} {screen_scale(layout, i):g}")


def kwin_scales(layout=None):
    """Each screen's scale in KWin, by output name (WL-0, ...): with ft-screens, the layout's,
    which send_layout_scales gives KWin. Read these, not kscreen-doctor's: from 6.6 it shows a
    nested output's stored scale setting, 1 whatever its scale is. Empty with gamescope."""
    if backend() != "screens":
        return {}
    layout = layout or load_layout()
    return {f"WL-{i}": screen_scale(layout, i) for i in range(screen_count(layout))}


def logical_size(o, scale=None):
    """An output's size in logical units. kscreen's "size" is in pixels (already turned for a
    rotation); positions are logical, the pixels divided by the scale (KWin rounds up): this
    one, or kscreen's."""
    s = scale or float(o.get("scale", 1))
    return (math.ceil(o["size"]["width"] / s - 1e-6), math.ceil(o["size"]["height"] / s - 1e-6))


def mode_size(o):
    """Current mode's pixel size, falling back to kscreen's rotated pixel size."""
    mode = next((m for m in o.get("modes", []) if m.get("id") == o.get("currentModeId")), {})
    size = mode.get("size") or o.get("size") or {}
    w, h = size.get("width", 0), size.get("height", 0)
    if mode.get("size") and KSCREEN_ROTATION.get(o.get("rotation"), "normal") in ("left", "right"):
        w, h = h, w
    return w, h


def apply_scales():
    """Per-screen scale and rotation, positions side by side, and the primary screen (the
    taskbar goes there) to KWin, which keeps them in the session's config."""
    env = nested_env()
    if not env:
        raise RuntimeError("the Frametop desktop isn't running")
    layout = load_layout()
    count = screen_count(layout)
    send_layout_scales(layout, count)
    args = []
    outs = outputs(env)
    off = disabled_screens(layout, len(outs)) if backend() == "screens" else set()
    for i, o in enumerate(outs):
        s = screen_scale(layout, i)
        if i in off:   # hidden on its own: its output off (#23)
            if o.get("enabled", True):
                args.append(f"output.{o['id']}.disable")
            continue
        if not o.get("enabled", True) and backend() == "screens":   # (outputs() leaves the spares out there)
            args.append(f"output.{o['id']}.enable")
        if abs((o.get("scale") or 1.0) - s) > 0.01:
            args.append(f"output.{o['id']}.scale.{s:g}")
        rot = screen_rotation(layout, i)
        if KSCREEN_ROTATION.get(o.get("rotation"), "normal") != rot:
            args.append(f"output.{o['id']}.rotation.{rot}")
    if outs and min(primary_screen(layout), len(outs) - 1) not in off:   # (hidden: KWin hands the taskbar on)
        p = outs[min(primary_screen(layout), len(outs) - 1)]
        if p.get("priority") != 1:
            args.append(f"output.{p['id']}.priority.1")
    if args:
        subprocess.run(["kscreen-doctor", *args], capture_output=True, env=env, timeout=20)
    # Laid out as you see the screens around you (arrangement: the KDE layout rule), so the
    # pointer and dragged windows cross to the screen you see next to this one.
    outs = outputs(env)
    # KWin's scale isn't read back for ft-screens. From 6.6 kscreen-doctor shows a nested
    # output's stored scale setting, 1 whatever its scale is, and ft-screens would give KWin
    # that as the scale to have. Positions use the layout's scales for the same reason, and
    # because a configure may still be pending.
    sizes = []
    for i, o in enumerate(outs):
        if not o.get("size") and i not in off:
            continue
        w, h = mode_size(o)
        s = screen_scale(layout, i)
        # (rounded up, as KWin does: logical_size)
        sizes.append((math.ceil(w / s - 1e-6), math.ceil(h / s - 1e-6)) if w and h else
                     logical_size(o) if o.get("size") else (1, 1))   # (an output off: no size, none needed)
    if len(sizes) == len(outs) and outs:
        want = arrangement(sizes, layout)
        on = sorted(set(range(len(outs))) - off)
        if not want or sorted(want) != on:
            # Nothing to go by (no head pose with the headset off, say): keep KWin's order, in
            # one row, each centred on the tallest.
            tallest, x, want = max(h for _, h in sizes), 0, {}
            for i in sorted(on, key=lambda i: (outs[i].get("pos", {}).get("x", 0), outs[i].get("pos", {}).get("y", 0))):
                want[i] = (x, (tallest - sizes[i][1]) // 2)
                x += sizes[i][0]
        moves = []
        for i, o in enumerate(outs):
            if i not in off and (o.get("pos", {}).get("x"), o.get("pos", {}).get("y")) != tuple(want[i]):
                moves.append(f"output.{o['id']}.position.{want[i][0]},{want[i][1]}")
        if moves:
            subprocess.run(["kscreen-doctor", *moves], capture_output=True, env=env, timeout=20)
            args += moves
    return args


def editing_panels():
    """Held from loading the layout to saving it by a run that changes one panel in a list of them
    ("screens", a host's "displays"): ft-screens starts two at once when a grab between two panels
    resized both (screens/vrresizeboth.cpp), and save_layout writes a changed key whole, so the
    later one put the other's panel back as it was. Another lock than LOCK_PATH's: `scale`, which
    ft-screens runs after a resize too, waits on that one."""
    return ft_store.locked(LOCK_PATH + ".panels")


def take_lock(lock, wait=0):
    """The one-ft-layout-at-a-time lock on the open file `lock`, waiting up to `wait` seconds for
    another to finish. False: it's still held."""
    deadline = time.monotonic() + wait
    while True:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return True
        except BlockingIOError:
            if time.monotonic() >= deadline:
                return False
            time.sleep(0.25)


def kwin_follow():
    """KWin's outputs after the screens moved, if the desktop is up."""
    try:
        changes = apply_scales()
        log("kwin: " + (" ".join(changes) if changes else "unchanged"))
    except RuntimeError as e:
        if not kwin_on_host():
            log(f"kwin: {e}")
            return
        # `ft-layout scale` here, which takes it to the host (scale_from_container), started, not waited
        # on: this run holds the layout lock, which the host's run waits for.
        try:
            subprocess.Popen([os.path.join(REPO, "layout", "ft-layout"), "scale"], stdin=subprocess.DEVNULL,
                             start_new_session=True)
            log("kwin: on the host")
        except OSError as err:
            log(f"kwin: {err}")


def remote_view():
    """Where the primary screen sits in the workspace (all screens' bounding box), in
    logical units: "x y width height workspace_width workspace_height". The VNC bridge
    (session/vnc-bridge.sh) shows that part of krdp's workspace stream."""
    env = nested_env()
    if not env:
        raise RuntimeError("the Frametop desktop isn't running")
    outs = [o for o in outputs(env) if o.get("enabled", True) and o.get("size") and o.get("pos")]
    if not outs:
        raise RuntimeError("the Frametop desktop has no screens yet")
    scales = kwin_scales()
    rects = [(o["pos"]["x"], o["pos"]["y"], *logical_size(o, scales.get(o.get("name")))) for o in outs]
    left, top = min(r[0] for r in rects), min(r[1] for r in rects)
    right, bottom = max(r[0] + r[2] for r in rects), max(r[1] + r[3] for r in rects)
    p = next((i for i, o in enumerate(outs) if o.get("priority") == 1), 0)
    x, y, w, h = rects[p]
    return f"{x - left} {y - top} {w} {h} {right - left} {bottom - top}"


def reset_countdown():
    """Give a hand-triggered reset time to face forward, even without the optional overlay."""
    started = time.monotonic()
    try:
        if not os.access(RESET_TIMER, os.X_OK):
            raise FileNotFoundError(f"countdown helper unavailable: {RESET_TIMER}")
        # in-box cannot forward the host timeout to its container child. Give the
        # helper an absolute expiry so a late container start cannot show stale UI.
        command = [RESET_TIMER, "--deadline", f"{started + 6:.9f}"]
        if not in_container():
            command = [os.path.join(REPO, "scripts", "in-box"), *command]
        result = subprocess.run(command, timeout=6, check=False)
        if result.returncode:
            log("visible countdown unavailable; continuing the delayed reset")
    except (OSError, subprocess.TimeoutExpired) as e:
        log(f"visible countdown unavailable: {e}; continuing the delayed reset")
    remaining = 3 - (time.monotonic() - started)
    if remaining > 0:
        time.sleep(remaining)


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        print(__doc__.split("Usage")[1].split("\n", 1)[1])
        return 0 if len(argv) >= 2 else 2
    cmd = argv[1]
    if cmd == "scale" and argv[2:3] == ["--within"]:   # (on the host, from the container: scale_host_command)
        try:
            seconds = float(argv[3])
        except (IndexError, ValueError):
            print("usage: ft-layout scale [--within SECONDS]", file=sys.stderr)
            return 2
        return scale_within(argv[:2], seconds)
    if cmd == "scale" and kwin_on_host():   # (in ft-screens' container: on the host, which waits for the lock)
        try:
            return scale_from_container()
        except RuntimeError as e:
            log(f"error: {e}")
            return 1
    try:
        if cmd == "plan":
            layout = load_layout()
            print(json.dumps(plan(layout, screen_count(layout))))
        elif cmd == "screen-args":
            print(screen_args())
        elif cmd == "remote-view":
            print(remote_view())
        elif cmd == "toggle":
            log(screens_socket().ask("toggle"))
        elif cmd in ("hide", "show") and len(argv) == 3:
            set_hidden(argv[2], cmd == "hide")
        elif cmd == "desktopless":
            import ft_desktopless   # (its own module: docs/desktopless.md)
            ft_desktopless.command(argv[2:])
        elif cmd == "hidden":
            layout = load_layout()
            print(" ".join(str(i + 1) for i in range(screen_count(layout)) if screen_entry(layout, i).get("hidden")))
        elif cmd == "layouts":
            layout = load_layout()
            for name in layout_names(layout):
                print(("* " if name == layout.get("active") and layout.get("mode") == "custom" else "  ") + name)
        elif cmd in ("rename", "delete") and len(argv) == (4 if cmd == "rename" else 3):
            layout = load_layout()
            if cmd == "rename":
                rename_named(layout, argv[2], argv[3])
            else:
                delete_named(layout, argv[2])
            save_layout(layout)
            write_launchers(layout)
        elif cmd == "launchers":
            write_launchers(load_layout())
        elif cmd == "default" and len(argv) == 3:
            layout = load_layout()
            if argv[2] == "none":
                layout.pop("default_profile", None)
            elif argv[2] in layout.get("layouts", {}):
                layout["default_profile"] = argv[2]
            else:
                raise RuntimeError(f"no profile called {argv[2]!r}")
            save_layout(layout)
        elif cmd == "open" and len(argv) == 3:
            if argv[2] not in load_layout().get("layouts", {}):
                raise RuntimeError(f"no profile called {argv[2]!r}")
            if streams_only():
                raise RuntimeError("streaming without the desktop: stop streaming (Frametop Settings, Remote displays) to "
                                   "start the desktop in a profile")
            if desktop_running():
                return main([argv[0], "use", argv[2]])
            start_desktop(argv[2])
        elif cmd == "start":
            # Desktop start (the session script): the profile it starts with, or the arrangement.
            clear_anchor()
            layout = load_layout()
            name = start_profile(layout)
            import ft_desktopless
            wait = float(argv[argv.index("--wait") + 1]) if "--wait" in argv else 60
            if not name:
                status = main([argv[0], "apply"] + argv[2:])
                ft_desktopless.resume(wait=wait)  # desktopless mode on again (docs/desktopless.md)
                return status
            with open(LOCK_PATH, "w") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX)
                # the profile's hidden states saved and followed in one go, with no hide or show between
                # (#23)
                with shown_state():
                    layout = load_layout()
                    use_named(layout, name)
                    use_hidden(layout, name)
                    mode = ft_desktopless.use_profile(layout, name)
                    open_remotes(layout, name)
                    save_on_the_way(layout)
                    log(f"starting in profile {name!r}")
                    try:
                        apply(wait)
                    except RuntimeError as e:   # (no head pose with the headset off): the scales still go
                        log(f"not arranged now: {e}")
                use_tiles(layout, name)
                if streams_only():
                    ft_desktopless.resume(name, mode=mode)
                    return 0  # no KWin to scale, no Plasma to open apps in
                for _ in range(30):  # Plasma may still be starting
                    try:
                        log("kwin: " + (" ".join(apply_scales()) or "unchanged"))
                        break
                    except RuntimeError as e:
                        last = e
                        time.sleep(1)
                else:
                    log(f"kwin: {last}")
            open_apps(name, wait=90)  # ft-floatd starts with Plasma
            ft_desktopless.resume(name, wait=90, mode=mode)  # after its apps: they float too
        elif cmd == "reset":
            # Keep a separate lock through the reset so repeated clicks cannot queue jumps.
            with open(LOCK_PATH + ".reset-delay", "w") as reset_lock:
                try:
                    fcntl.flock(reset_lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    log("a delayed reset is already running")
                    return 1
                log("resetting the layout in 3 seconds; look straight ahead")
                reset_countdown()
                if backend() == "screens":
                    with open(LOCK_PATH, "w") as layout_lock:
                        try:
                            fcntl.flock(layout_lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                        except BlockingIOError:
                            log("another ft-layout is already running")
                            return 1
                        if recenter_screens():
                            kwin_follow()  # Plasma's screen arrangement follows where they are now
                    return 0
                layout = load_layout()
                name = layout.get("active") if layout.get("mode") == "custom" else None
                return main([argv[0], "use", name] if name in layout.get("layouts", {}) else [argv[0], "apply"])
        elif cmd == "remote":
            remote_command(argv[2:])
        elif cmd == "screen-size":
            import ft_screensize   # (its own module: a desktop screen's edge set its resolution)
            ft_screensize.command(argv[2:])
        elif cmd == "join":
            import ft_joins   # (its own module: panels joined in VR, edgesnap.h)
            ft_joins.command(argv[2:])
        elif cmd == "kde-spot":
            import ft_joins
            ft_joins.kde_spot_command(argv[2:])
        elif cmd == "curve-radius":
            import ft_curveradius   # (its own module: a display's curve radius set in its bar's menu)
            ft_curveradius.command(argv[2:])
        elif cmd == "window":
            import ft_windows   # (its own module: the host's windows API)
            ft_windows.window_command(argv[2:])
        elif cmd == "streams":
            return streams_command(argv[2:])
        elif cmd in ("pin", "unpin") and len(argv) >= 3:
            log(screens_socket().ask(" ".join(argv[1:])))
            kwin_follow()  # pinned screens go last
        elif cmd in ("apply", "capture", "scale") or (cmd in ("save", "use") and len(argv) == 3):
            with open(LOCK_PATH, "w") as lock, contextlib.ExitStack() as held:
                if not take_lock(lock, SCALE_LOCK_WAIT if cmd == "scale" else 0):
                    log("another ft-layout is already running")
                    return 1
                if cmd in ("apply", "use"):   # (they follow the hidden states: one at a time with a hide or show, #23)
                    held.enter_context(shown_state())
                if cmd == "apply":
                    wait = float(argv[argv.index("--wait") + 1]) if "--wait" in argv else 0
                    if wait and not load_layout().get("auto", True):
                        log("auto-arrange is off")
                        if backend() == "screens":  # the visibility settings apply anyway
                            try:
                                sock = screens_socket()
                                deadline = time.time() + wait
                                while screens_up(sock) < native_count() and time.time() < deadline:
                                    time.sleep(1)
                                send_visibility(sock, load_layout())
                                if native_count():
                                    send_hidden(sock, load_layout())
                                    send_curve_radii(sock, load_layout())  # (a setting, not the arrangement)
                                layout = load_layout()
                                if start_remotes(sock, layout):  # streams start, arranged or not
                                    save_layout(layout)
                                    send_pc_layouts(layout.get("hosts", []))
                            except RuntimeError as e:
                                log(f"visibility: {e}")
                    else:
                        layout = load_layout()
                        name = layout.get("active") if layout.get("mode") == "custom" else None
                        if name in layout.get("profiles", {}):
                            # Arranged as the profile in use: its remote displays too.
                            profile_remotes(layout, name)
                            open_remotes(layout, name)
                            save_on_the_way(layout)
                        try:
                            apply(wait)
                        except RuntimeError as e:
                            if not wait:
                                raise
                            # Desktop start with the headset off (no head pose): KWin's scales must
                            # still reach ft-screens, or every click on a scaled screen lands at
                            # scale x its distance from the top-left (2026-10-11: 1.25, hundreds of
                            # pixels off on the native screen).
                            log(f"not arranged now: {e}")
                    if streams_only():
                        pass  # no KWin
                    elif not wait:
                        kwin_follow()
                    else:
                        # KWin keeps these, but new screens or a changed layout need them once.
                        for _ in range(30):  # Plasma may still be starting
                            try:
                                log("kwin: " + (" ".join(apply_scales()) or "unchanged"))
                                break
                            except RuntimeError as e:
                                last = e
                                time.sleep(1)
                        else:
                            log(f"kwin: {last}")
                elif cmd == "capture":
                    for i, s in enumerate(capture()):
                        log(f"screen {i + 1}: {s}")
                    kwin_follow()
                elif cmd == "save":
                    check_name(argv[2])
                    capture()
                    layout = load_layout()
                    name = save_named(layout, argv[2])
                    capture_profile(layout, name)
                    save_layout(layout)
                    write_launchers(layout)
                    log(f"saved layout {name!r}")
                    kwin_follow()
                elif cmd == "use":
                    layout = load_layout()
                    import ft_desktopless
                    use_named(layout, argv[2])
                    use_hidden(layout, argv[2])
                    mode = ft_desktopless.use_profile(layout, argv[2])
                    open_remotes(layout, argv[2])
                    save_layout(layout)
                    log(f"using layout {argv[2]!r}")
                    try:
                        apply()
                    except RuntimeError as e:
                        log(f"not arranged now: {e}")
                        try:  # the screens stay put, but the profile's hidden ones still hide
                            send_hidden(screens_socket(), layout)
                        except RuntimeError:
                            pass
                    else:
                        kwin_follow()
                    use_tiles(layout, argv[2])  # (anchoring needs no head pose)
                    open_apps(argv[2])  # floating windows go relative to the screens, wherever they are
                    ft_desktopless.resume(argv[2], wait=10, mode=mode)
                else:
                    changes = apply_scales()
                    log("kwin: " + (" ".join(changes) if changes else "unchanged"))
        else:
            print(f"unknown command: {cmd}", file=sys.stderr)
            return 2
    except RuntimeError as e:
        log(f"error: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.modules.setdefault("ft_layout", sys.modules[__name__])  # (ft_desktopless: this module, not a second copy)
    sys.exit(main(sys.argv))
