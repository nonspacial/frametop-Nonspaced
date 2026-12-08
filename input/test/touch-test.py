#!/usr/bin/env python3
"""Offline test of the controller touch feed for the pointer helper's handoff arbiter
(input/game_pause.py TouchTracker): which "ctl ..." datagrams go out for made-up web socket
messages; of the right hand's face buttons it reports for the touch modifiers (faces, touched and
down); and of the touch set the relay sends ft-screens (input/touchmods.py), with made-up times. Nothing connects to SteamVR or
sends anything. input/test/keys-test.py runs them through the relay.

  input/test/touch-test.py
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import game_pause as gp  # noqa: E402
import touchmods as tm  # noqa: E402

failures = []


def check(label, got, want):
    ok = got == want
    print(("ok    " if ok else "FAIL  ") + label + ("" if ok else f": got {got!r}, want {want!r}"), flush=True)
    if not ok:
        failures.append(label)


LEFT, RIGHT, BENCH = "/user/hand/left", "/user/hand/right", "/devices/cv/frame_testbench_right"
FULL = {"/input/trigger/click": False, "/input/trigger/touch": False, "/input/thumbrest/touch": False,
        "/input/handgrip1/touch": False, "/input/grip/value": 0}

t = gp.TouchTracker()
check("first lookup: nothing yet", t.set_sides({LEFT: "left", RIGHT: "right"}), [])
check("the first (full) message: the touch state", t.feed(LEFT, FULL), ["ctl left touch 0"])
check("a held click in the first message isn't a press",
      t.feed(RIGHT, dict(FULL, **{"/input/trigger/click": True})), ["ctl right touch 0"])
check("thumbrest touched", t.feed(LEFT, {"/input/thumbrest/touch": True}), ["ctl left touch 1"])
check("a second sensor: no change to send", t.feed(LEFT, {"/input/handgrip1/touch": True}), [])
check("one let go, one still touched: nothing", t.feed(LEFT, {"/input/thumbrest/touch": False}), [])
check("both let go", t.feed(LEFT, {"/input/handgrip1/touch": False}), ["ctl left touch 0"])
check("a value change alone: nothing", t.feed(LEFT, {"/input/grip/value": 0.3}), [])
check("a click going down: press (and its touch)",
      t.feed(LEFT, {"/input/trigger/click": True, "/input/trigger/touch": True}), ["ctl left press", "ctl left touch 1"])
check("still down: no second press", t.feed(LEFT, {"/input/trigger/click": True}), [])
check("up, then down again: press", [t.feed(LEFT, {"/input/trigger/click": False}),
                                     t.feed(LEFT, {"/input/trigger/click": True})], [[], ["ctl left press"]])
check("an unknown device: nothing", t.feed("/devices/cv/other", {"/input/a/touch": True}), [])
# a second controller on the right (the testbench's), touched while the real one isn't
check("another right controller appears", t.set_sides({LEFT: "left", RIGHT: "right", BENCH: "right"}), [])
check("its first message", t.feed(BENCH, FULL), [])
check("it's touched: right touch 1", t.feed(BENCH, {"/input/thumbrest/touch": True}), ["ctl right touch 1"])
check("snapshot", t.snapshot(), ["ctl left touch 1", "ctl right touch 1"])
check("it goes: right still has one, nothing gone; its touch went with it",
      t.set_sides({LEFT: "left", RIGHT: "right"}), ["ctl right touch 0"])
check("the next right message: nothing new", t.feed(RIGHT, {"/input/grip/value": 0.1}), [])
check("the left controller goes: gone", t.set_sides({RIGHT: "right"}), ["ctl left gone"])
check("it comes back: its first message is a baseline",
      [t.set_sides({LEFT: "left", RIGHT: "right"}), t.feed(LEFT, dict(FULL, **{"/input/trigger/click": True}))],
      [[], ["ctl left touch 0"]])

# The right hand's face buttons, per button, for the touch modifiers; the folded bit is as before.
t = gp.TouchTracker()
t.set_sides({LEFT: "left", RIGHT: "right"})
check("faces: none at first", t.faces("right"), frozenset())
t.feed(RIGHT, dict(FULL, **{"/input/a/touch": True, "/input/x/touch": True, "/input/b/touch": False}))
check("A and X touched in the first message", t.faces("right"), frozenset({"a", "x"}))
check("...and the hand's folded bit stays", t.snapshot(), ["ctl left touch 0", "ctl right touch 1"])
t.feed(RIGHT, {"/input/x/touch": False, "/input/y/touch": True})
check("X let go, Y touched", t.faces("right"), frozenset({"a", "y"}))
t.feed(LEFT, {"/input/a/touch": True})
check("the left hand's touches are its own", (t.faces("left"), t.faces("right")), (frozenset({"a"}), frozenset({"a", "y"})))
t.set_sides({LEFT: "left"})
check("the right controller goes: its touches go with it", t.faces("right"), frozenset())

# A right controller switched off with Y touched sends no last release, and
# SteamVR keeps listing it, not connected: its touches and clicks count for nothing, and when it's back,
# its next message is a baseline (a click down in it isn't a press), its stale state gone.
t = gp.TouchTracker()
t.set_sides({LEFT: "left", RIGHT: "right"})
t.feed(RIGHT, dict(FULL, **{"/input/y/touch": True}))
check("Y touched", t.faces("right"), frozenset({"y"}))
check("the right one listed, not connected: nothing back, and the helper hears the side isn't touched",
      t.connected({LEFT}), (set(), ["ctl right touch 0"]))
check("...and its Y counts for nothing", t.faces("right"), frozenset())
check("...nor does a sleeping controller's one answer with Y in it", (t.feed(RIGHT, {"/input/y/touch": True}), t.faces("right")),
      ([], frozenset()))
check("connected again: it's back (asked for its whole state)", t.connected({LEFT, RIGHT}), ({RIGHT}, []))
check("...with nothing of before", t.faces("right"), frozenset())
check("...and its first message a baseline (a click down in it is no press; the helper heard touch 0 as it went)",
      t.feed(RIGHT, dict(FULL, **{"/input/trigger/click": True})), [])
check("...then it counts again", (t.feed(RIGHT, {"/input/y/touch": True}), t.faces("right")),
      (["ctl right touch 1"], frozenset({"y"})))

t.set_sides({LEFT: "left", RIGHT: "right"})
t.feed(RIGHT, {"/input/a/click": True, "/input/a/touch": True})
check("faces' clicks: A down", t.faces("right", clicks=True), frozenset({"a"}))
t.feed(RIGHT, {"/input/a/click": False})
check("...and up", t.faces("right", clicks=True), frozenset())

# Two right controllers (the testbench's beside the real one), the touched one goes but
# stays listed: the helper hears the side isn't touched now, though the other said nothing. Not while
# another of the side is touched.
t = gp.TouchTracker()
t.set_sides({LEFT: "left", RIGHT: "right", BENCH: "right"})
t.feed(BENCH, FULL)
check("the real right controller touched", t.feed(RIGHT, dict(FULL, **{"/input/a/touch": True})), ["ctl right touch 1"])
check("it goes, the testbench's untouched: right touch 0", t.connected({LEFT, BENCH}), (set(), ["ctl right touch 0"]))
check("...and back: nothing new", t.connected({LEFT, RIGHT, BENCH}), ({RIGHT}, []))
t.feed(RIGHT, dict(FULL, **{"/input/a/touch": True}))
t.feed(BENCH, {"/input/thumbrest/touch": True})
check("both touched, the real one goes: still touched, nothing", t.connected({LEFT, BENCH}), (set(), []))

# The reader's datagrams for the relay: a click and its touch from one snapshot go in one "vrtouch",
# the buttons down after the touch set, so the press takes that touch out though it came with it, and
# what's down stays known while it's down (a button held can't count again: TouchSet.held).
class Sock:
    def __init__(self):
        self.sent = []

    def sendto(self, data, addr):
        self.sent.append(data.decode())


w = gp.ControllerWatch(lambda m: None)
w.sock = Sock()
w.tracker.set_sides({RIGHT: "right"})
w.tracker.feed(RIGHT, {"/input/a/click": True, "/input/a/touch": True, "/input/x/touch": True})
w.say_faces()
check("a click and its touch in one snapshot: one datagram, touch then what's down", w.sock.sent, ["vrtouch right a x down a"])
w.sock.sent.clear()
w.tracker.feed(RIGHT, {"/input/a/touch": False})
w.say_faces()
w.tracker.feed(RIGHT, {"/input/a/touch": True})
w.say_faces()
check("its touch chatters while it's down: what's down goes with each", w.sock.sent, ["vrtouch right x down a", "vrtouch right a x down a"])
w.sock.sent.clear()
w.tracker.feed(RIGHT, {"/input/a/click": False})
w.say_faces()
check("the click up, touches as they were: the set, nothing down", w.sock.sent, ["vrtouch right a x"])
w.sock.sent.clear()
w.tracker.feed(RIGHT, {"/input/a/click": True})
w.say_faces()
check("pressed again, still touched: down again", w.sock.sent, ["vrtouch right a x down a"])
w.sock.sent.clear()
w.tracker.feed(RIGHT, {"/input/x/touch": False, "/input/a/click": False})
w.say_faces()
check("a touch let go: the set", w.sock.sent, ["vrtouch right a"])

# The touch set for ft-screens (TouchSet), at made-up times: a touch counts after DEBOUNCE, a let-go at once.
s = tm.TouchSet()
s.touch({"a"}, 0.0)
check("a touch: nothing before DEBOUNCE", s.due(0.05), None)
check("...and waits for it", round(s.timeout(0.05), 3), round(tm.DEBOUNCE - 0.05, 3))
check("...then the set", s.due(tm.DEBOUNCE), "touch a")
s.failed(0.1)
check("ft-screens' socket full: not again before RETRY", s.due(0.1 + tm.RETRY / 2), None)
check("...and the wait is the rest of RETRY", round(s.timeout(0.1 + tm.RETRY / 2), 3), round(tm.RETRY / 2, 3))
check("...then due again", s.due(0.1 + tm.RETRY), "touch a")
s.delivered(0.1 + tm.RETRY)
check("delivered: nothing new, nothing", s.due(0.5), None)
t0 = 0.1 + tm.RETRY + tm.RESEND
check("said again each RESEND while not empty", s.due(t0), "touch a")
s.failed(t0)
check("a resend the socket had no room for: no busy loop on the RESEND it's past (waits RETRY)",
      (s.due(t0 + 0.001), round(s.timeout(t0 + 0.001), 3)), (None, round(tm.RETRY - 0.001, 3)))
check("...then again", s.due(t0 + tm.RETRY), "touch a")
s.delivered(t0 + tm.RETRY)

# A set ft-screens had no room for, and then what's wanted is what it has already (A touched, then
# pressed: out): nothing is due, the retry is off, nothing waits (no zero wait, no queue held back).
r = tm.TouchSet()
r.touch({"a"}, 0.0)
check("touch a due", r.due(tm.DEBOUNCE), "touch a")
r.failed(tm.DEBOUNCE)
r.press("a")
check("A pressed: wanted is what was said (nothing): nothing due, even past RETRY",
      (r.due(tm.DEBOUNCE + 2 * tm.RETRY), r.waiting(), r.timeout(tm.DEBOUNCE + 2 * tm.RETRY)), (None, False, 3600.0))
s.touch(set(), 2.0)
check("let go: at once", s.due(2.0), "touch")
s.failed(2.0)
check("the let-go not delivered: due again after RETRY, not taken as said", s.due(2.0 + tm.RETRY), "touch")
s.delivered(2.0 + tm.RETRY)
check("empty: not said again", s.due(5.0), None)
check("nothing waits: the wait is long", s.timeout(5.0), 3600.0)
def said(at):
    """due(), delivered at once."""
    msg = s.due(at)
    if msg is not None:
        s.delivered(at)
    return msg


for at in (6.0, 6.06):
    s.touch({"a"}, at)
    s.touch(set(), at + 0.03)
check("chatter shorter than DEBOUNCE: nothing", said(7.0), None)
s.touch({"x", "a", "y"}, 8.0)
check("a chord, in the set's order", said(8.1), "touch a x y")
s.block(True)
check("paused or a VR game: empty", said(8.2), "touch")
s.block(False)
check("...and back", said(8.3), "touch a x y")
s.press("x")
check("X pressed while touched: out", said(8.4), "touch a y")
s.touch({"a", "x", "y"}, 8.5)
check("...while it stays touched", said(8.6), None)
s.touch({"a", "y"}, 8.7)
s.touch({"a", "x", "y"}, 8.8)
check("let go and touched again: back", said(8.9), "touch a x y")
s.press("b")
check("a press of one that isn't touched: nothing", said(9.0), None)

# A held down, its touch sensor chatters (off, and on again for longer than
# DEBOUNCE): it stays out while it's down; up, and let go and touched again, it counts again.
s.touch(set(), 10.0)
said(10.0)
s.touch({"a"}, 10.0)
s.held({"a"})
check("A touched and down in one snapshot: never in the set", said(10.2), None)
s.touch(set(), 10.3)
s.touch({"a"}, 10.31)
check("A's touch chatters, still down, 80 ms on: still out (it was \"touch a\")", said(10.31 + tm.DEBOUNCE + 0.05), None)
s.held(set())
check("A up, still touched: still out", said(10.6), None)
s.touch(set(), 10.7)
s.touch({"a"}, 10.8)
check("let go and touched again: back", said(10.8 + tm.DEBOUNCE), "touch a")
s.held({"a"})
check("pressed while it counts: out", said(11.0), "touch")
s.held(set())
s.touch(set(), 11.1)
check("up and let go: nothing", said(11.2), None)
s.touch({"a"}, 11.3)
check("...and touched again, it counts again", said(11.3 + tm.DEBOUNCE), "touch a")

# Mapped buttons behind a touch set ft-screens hasn't had yet (AfterTouch). The left
# hand's go at once; the right's wait, in order, and go once the set has gone. A full queue takes no new
# press, but the release of every press it took, or let go at once, is kept; a press it had no room for goes
# with its release.
q = tm.AfterTouch()
check("nothing waits: a right button goes at once", q.hold("right/a", 1, False), False)
check("a touch set waits: the left d-pad's press goes at once", q.hold("left/dpad_down", 1, True), False)
check("...and the right's waits", (q.hold("right/b", 1, True), q.take(True)), (True, []))
check("...and so does the release of A, whose press went", q.hold("right/a", 0, True), True)
check("...the left's release goes at once too", q.hold("left/dpad_down", 0, True), False)
check("the set went: the right's, in order", q.take(False), [("right/b", 1), ("right/a", 0)])
for _ in range(tm.QUEUE // 2 - 1):
    q.hold("right/b", 1, True), q.hold("right/b", 0, True)
q.hold("right/b", 1, True)
check("one place left: a press takes it", q.hold("right/x", 1, True), True)
check("full: the next press goes missing", q.hold("right/y", 1, True), True)
check("...a release of one it took is kept, past QUEUE", (q.hold("right/b", 0, True), q.hold("right/x", 0, True)), (True, True))
check("...and the missing press's release goes missing with it", q.hold("right/y", 0, True), True)
got = q.take(False)
check("the set went: every press it took, each with its release, and nothing of Y",
      (len(got), [b for b, _ in got if b == "right/y"]), (tm.QUEUE + 2, []))
check("...the last ones in order", got[-3:], [("right/x", 1), ("right/b", 0), ("right/x", 0)])
check("Y pressed again later: it goes", q.hold("right/y", 1, False), False)

# What ft-screens hears, and when a mapping acts (the relay's keys of A's mapping go to
# ft-screens too), through touchmods.button and tell as the relay calls them. A touched A pressed while
# ft-screens' socket is full: its cancel ("touch") is owed. A let go and touched again, past DEBOUNCE, the set
# is back to what ft-screens had ("touch a"), but the cancel still goes first, then A's mapping, then the
# newer set: before, the mapping went with Shift still held there, and no cancel ever went.
wire, room = [], [True]
ts, aq, ks = tm.TouchSet(), tm.AfterTouch(), tm.Keys()


def send(msg):
    if room[0]:
        wire.append(msg)
    return room[0]


def act(name, value):
    wire.append(f"{name} {value}")


def reader(touched, down, at):
    """The controller reader's "vrtouch right ...", as the relay takes it."""
    ts.touch(set(touched), at)
    ts.held(set(down))
    tm.tell(ts, aq, ks, at, send, act)


reader("a", "", 0.0)
tm.tell(ts, aq, ks, tm.DEBOUNCE, send, act)
room[0] = False                                   # ft-screens' socket fills
tm.button(ts, aq, ks, "right/a", 1, 0.2, send, act)   # A's press: its cancel can't go, the mapping waits
reader("a", "a", 0.2)
tm.button(ts, aq, ks, "right/a", 0, 0.3, send, act)
reader("a", "", 0.3)
reader("", "", 0.4)                               # let go...
reader("a", "", 0.5)                              # ...and touched again
tm.tell(ts, aq, ks, 0.5 + tm.DEBOUNCE, send, act)
room[0] = True                                    # room again
tm.tell(ts, aq, ks, 0.5 + tm.DEBOUNCE + tm.RETRY, send, act)
check("the owed cancel, then A's mapping, then the newer set",
      wire, ["touch a", "touch", "right/a 1", "right/a 0", "touch a"])
check("...and nothing waits after", (ts.due(1.0), ts.waiting(), aq.queue), (None, False, []))

# A's mapping is keys:30 (its keys for ft-screens go through Keys, as the relay's
# to_screens does), and ft-screens' socket has room for `free` datagrams as A is pressed. The cancel, then the
# key down and up, each once, in order, whatever had no room going as there's room again, and nothing newer
# before them.
for free in (2, 1):
    wire, room = [], [None]
    ts, aq, ks = tm.TouchSet(), tm.AfterTouch(), tm.Keys()

    def send(msg):
        if room[0] is not None:
            if room[0] <= 0:
                return False
            room[0] -= 1
        wire.append(msg)
        return True

    def act(name, value):
        if value:
            for v in (1, 0):
                if ks.takes():
                    ks.put(30, v, send, at)
                elif send(f"key 30 {v}"):   # (as the relay sent them before)
                    pass

    at = 0.0
    ts.touch({"a", "b"}, at)
    at = tm.DEBOUNCE
    tm.tell(ts, aq, ks, at, send, act)
    room[0] = free
    at = 0.2
    tm.button(ts, aq, ks, "right/a", 1, at, send, act)
    ts.held({"a"})
    tm.button(ts, aq, ks, "right/a", 0, at, send, act)
    ts.held(set())
    ts.touch({"b"}, 0.25)                         # A let go meanwhile: a newer set
    at = 0.25
    tm.tell(ts, aq, ks, at, send, act)
    check(f"room for {free}: the wait is RETRY's, not a busy loop on the newer set", round(tm.timeout(ts, ks, at), 3),
          tm.RETRY)
    room[0] = None
    at += tm.RETRY
    tm.tell(ts, aq, ks, at, send, act)
    check(f"room for {free} as A's pressed: the cancel, A's key down and up once each, then the newer set",
          wire, ["touch a b", "touch b", "key 30 1", "key 30 0"])
    check(f"room for {free}: nothing waits after", (ks.queue, ts.waiting(), aq.queue), ([], False, []))

# A full queue of a mapping's keys takes no new key-down, nor its key-up, but every other key-up.
ks, wire = tm.Keys(), []
ks.acting = 1
for code in range(1, tm.KEYS + 1):
    ks.put(code, 1, lambda m: False, 0.0)
check("Keys: a key-down past KEYS is lost", ks.put(500, 1, lambda m: False, 0.0), False)
check("...and so is its key-up, but another's waits", (ks.put(500, 0, lambda m: False, 0.0), ks.put(1, 0, lambda m: False, 0.0)),
      (False, True))

# The key-up of a key-down the full queue turned away comes to Keys after the queue has gone too (takes), so it's
# lost with its loss, and the next tap of that key sends both.
ks, wire = tm.Keys(), []
ks.queue = ["key 48 0"] * tm.KEYS
check("Keys: a key-down past KEYS is lost", ks.put(30, 1, lambda m: False, 0.0), False)
ks.queue = []
check("...its key-up still comes here, and goes nowhere", (ks.takes(30, 0), ks.put(30, 0, wire.append, 0.0), ks.takes(30, 0)),
      (True, False, False))
ks.acting = 1
check("...and the next tap sends both", (ks.put(30, 1, lambda m: wire.append(m) or tm.SENT, 0.0),
                                         ks.put(30, 0, lambda m: wire.append(m) or tm.SENT, 0.0), wire), (True, True, ["key 30 1", "key 30 0"]))
# A key to nobody (ft-screens isn't running) is lost, as one sent straight there is; one that waits behind others
# waits.
ks = tm.Keys()
ks.acting = 1
check("Keys: a key to nobody: lost, nothing waits", (ks.put(30, 1, lambda m: tm.NOBODY, 0.0), ks.queue), (False, []))
ks.queue = ["key 48 0"]
ks.retry_at = 1.0
check("...one behind a key that waits: waits", (ks.put(30, 1, lambda m: tm.NOBODY, 0.0), ks.queue), (True, ["key 48 0", "key 30 1"]))

if failures:
    print(f"{len(failures)} failed")
    sys.exit(1)
print("all passed")
