#!/usr/bin/env python3
"""Offline test of the controller touch feed for the pointer helper's handoff arbiter
(input/game_pause.py TouchTracker): which "ctl ..." datagrams go out for made-up web socket
messages; of the right hand's face buttons it reports for the touch modifiers (faces); and of the
touch modifiers' keys (input/touchmods.py), with made-up times. Nothing connects to SteamVR or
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

# The touch modifiers' keys (TouchMods), at made-up times: a touch counts after DEBOUNCE, a let-go at once.
SHIFT, CTRL, ALT, F24 = tm.KEY_LEFTSHIFT, tm.KEY_LEFTCTRL, tm.KEY_LEFTALT, tm.KEY_F24
mods = tm.TouchMods()
check("a press names its target, a release none", (mods.gate("desktop"), mods.touch({"x"}, 0.0), mods.tick(0.1),
                                                     mods.gate("remote1")),
      ([], [], [(ALT, 1, "desktop")], [(F24, 1, "desktop"), (F24, 0, None), (ALT, 0, None), (ALT, 1, "remote1")]))


class Keys:
    """TouchMods' keys as (code, value), for the checks below."""

    def __init__(self):
        self.mods = tm.TouchMods()

    def __getattr__(self, name):
        call = getattr(self.mods, name)
        return lambda *a: (lambda out: [(c, v) for c, v, _ in out] if isinstance(out, list) else out)(call(*a))


m = Keys()
check("with a target, a touch holds nothing before DEBOUNCE", (m.gate("desktop"), m.touch({"a"}, 0.0)), ([], []))
check("...and waits for it", round(m.timeout(0.05), 3), round(tm.DEBOUNCE - 0.05, 3))
check("...then Shift goes down", m.tick(tm.DEBOUNCE), [(SHIFT, 1)])
check("let go: Shift up at once, no F24 (a Shift tap does nothing)", m.touch(set(), 1.0), [(SHIFT, 0)])
check("chatter shorter than DEBOUNCE: nothing",
      [m.touch({"a"}, 2.0), m.tick(2.05), m.touch(set(), 2.06), m.touch({"a"}, 2.07), m.tick(2.12), m.touch(set(), 2.13),
       m.tick(3.0)], [[], [], [], [], [], [], []])
check("nothing waits: the wait is long", m.timeout(3.0), 3600.0)
check("A and B: a chord, in order", (m.touch({"a", "b"}, 4.0), m.tick(4.1)), ([], [(SHIFT, 1), (CTRL, 1)]))
check("B let go, then A: each up as it goes", (m.touch({"a"}, 4.5), m.touch(set(), 4.6)), ([(CTRL, 0)], [(SHIFT, 0)]))
check("a lone Alt: F24 before its release", (m.touch({"x"}, 5.0), m.tick(5.1), m.touch(set(), 5.5)),
      ([], [(ALT, 1)], [(F24, 1), (F24, 0), (ALT, 0)]))
m.touch({"x"}, 6.0)
m.tick(6.1)
m.something()
check("Alt with a click in between: no F24", m.touch(set(), 6.5), [(ALT, 0)])
check("Alt in a chord: no F24", (m.touch({"x", "a"}, 7.0), m.tick(7.1), m.touch(set(), 7.5)),
      ([], [(SHIFT, 1), (ALT, 1)], [(ALT, 0), (SHIFT, 0)]))
check("Y holds no key", (m.touch({"y"}, 8.0), m.tick(9.0)), ([], []))
m.touch(set(), 9.5)
check("off the panels: nothing held", (m.gate(None), m.touch({"a"}, 10.0), m.tick(10.1)), ([], [], []))
check("the laser comes onto a panel while touched: Shift down there", m.gate("desktop"), [(SHIFT, 1)])
check("the target changes: up there, then down on the new one", m.gate("remote3"), [(SHIFT, 0), (SHIFT, 1)])
check("the same target again: nothing", m.gate("remote3"), [])
check("paused: up", m.pause(True), [(SHIFT, 0)])
check("resumed, still touched: down again", m.pause(False), [(SHIFT, 1)])
m.touch({"a", "x"}, 11.0)
m.tick(11.1)
m.touch({"x"}, 11.2)
check("a lone Alt (Shift let go before it): the target leaving gives it F24 too",
      m.gate(None), [(F24, 1), (F24, 0), (ALT, 0)])
m.touch(set(), 11.5)
m.gate("desktop")
m.touch({"x"}, 12.0)
check("Alt down", m.tick(12.1), [(ALT, 1)])
m.letgo()
check("keys release (ft-screens let go): still touched, nothing until it's let go",
      [m.tick(12.5), m.gate("remote1"), m.touch({"x"}, 13.0)], [[], [], []])
check("let go and touched again: Alt again", (m.touch(set(), 13.5), m.touch({"x"}, 14.0), m.tick(14.1)), ([], [], [(ALT, 1)]))

if failures:
    print(f"{len(failures)} failed")
    sys.exit(1)
print("all passed")
