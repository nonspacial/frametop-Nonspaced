"""Touch modifiers: a thumb resting on the right controller's A holds Shift, on B Ctrl and on X Alt,
as a keyboard's would, on the Frametop panel the right laser is on (the input relay runs it;
input-relay.py's "Touch modifiers"). Y's touch is move-all's, which ft-screens will read itself.

The touches come from the controller reader (game_pause.ControllerWatch, vrserver's web socket,
which takes nothing from games or SteamVR): "vrtouch right a x", the right hand's face buttons
touched now, on each change. The Frame's buttons chatter (a resting thumb gave bursts of touched
and let go within 0.1 s, and one near A and X touched both: issue #10's log), so a touch counts
once it has lasted DEBOUNCE; a let-go counts at once. Two at once are a chord (A and B: Shift+Ctrl).

ft-screens decides where they go (screens/touchmods.h): the seventh word of its "keyboard" report
names the right laser's target, the Frame's desktop or a remote display's stream, or "none" (off
Frametop's panels, on Steam's or SteamVR's, paused, the screens hidden). The keys go to it as
"key <code> <value> touch <target>", the target it last said, and ft-screens puts a press where the
touch keys are already down, else on that target, and a release where its press went. When the target changes, what is down comes up
first (on the target it went down on, ft-screens' ledger), then goes down again on the new one if
it's still touched. Nothing is down while Frametop is paused or the target is none.

An Alt that goes up alone, with nothing after its press (no key, mouse button, scroll or laser
click, no other touch key going down), would be a tap, which opens an app's menu bar. So, as for a
bound Meta tap (input-relay.py, KEY_F24), F24 goes down and up before its release. Only Alt's: a
Shift or Ctrl tap does nothing, and with them held a terminal would type the F24. release_keys lets go of
everything; a button still touched then holds nothing until it's let go and touched again, so a
touch sensor that sticks can't keep a modifier down."""

DEBOUNCE = 0.08  # a touch counts once it has lasted this long (s)
KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_LEFTALT, KEY_F24 = 29, 42, 56, 194
# The right hand's buttons and their modifiers, in the order a chord's keys go down.
KEYS = {"a": KEY_LEFTSHIFT, "b": KEY_LEFTCTRL, "x": KEY_LEFTALT}
FACE = ("a", "b", "x", "y")  # the right hand's face buttons a "vrtouch" may name
TAP_GUARD = (KEY_LEFTALT,)  # a lone one gets F24 before its release (see the top)


class TouchMods:
    """The touch modifiers' state. Each call that can change what is held returns the keys to send
    ft-screens, in order, as (code, value, target): a press names the target it goes to, a release
    None (it goes where its press went)."""

    def __init__(self):
        self.since = {}  # button -> when its touch began (touched now)
        self.on = set()  # buttons touched for DEBOUNCE or longer
        self.spent = set()  # touched through a release_keys: nothing until let go
        self.target = None  # ft-screens' word for the right laser's target; None: none
        self.paused = False
        self.down = []  # the keys down, in the order they went down
        self.down_on = None  # the target they went down on
        self.busy = set()  # keys down that something came after (a key, a click): their release is no tap

    def touch(self, buttons, now):
        """The right hand's face buttons touched now (a set of FACE names)."""
        for b in KEYS:
            if b not in buttons:
                self.since.pop(b, None)
                self.on.discard(b)
                self.spent.discard(b)
            elif b not in self.since:
                self.since[b] = now
        return self.tick(now)

    def tick(self, now):
        """A touch that has lasted DEBOUNCE counts."""
        self.on |= {b for b, t in self.since.items() if now - t >= DEBOUNCE - 1e-6}
        return self.update()

    def timeout(self, now):
        """Seconds until a touch counts (for the relay's wait), or a long time."""
        waits = [t + DEBOUNCE - now for b, t in self.since.items() if b not in self.on]
        return max(0.0, min(waits)) if waits else 3600.0

    def gate(self, target):
        """ft-screens' word: where the touch keys go now (None: nowhere)."""
        self.target = target
        return self.update()

    def pause(self, on):
        self.paused = on
        return self.update()

    def something(self):
        """A key, a mouse button, a scroll or a laser click (ft-screens' "notap"): a touch key's
        release isn't a tap."""
        self.busy.update(self.down)

    def letgo(self):
        """ft-screens let go of every key ("keys release"): what was down is forgotten, and a button
        still touched holds nothing until it's let go."""
        self.down, self.down_on = [], None
        self.busy.clear()
        self.spent |= set(self.since)

    def wanted(self):
        if self.paused or self.target is None:
            return []
        return [KEYS[b] for b in KEYS if b in self.on and b not in self.spent]

    def update(self):
        want = self.wanted()
        out = []
        moved = self.down_on != self.target
        for code in [c for c in reversed(self.down) if moved or c not in want]:
            if code in TAP_GUARD and code not in self.busy and self.down == [code]:
                # alone since it went down, and alone now: a tap there
                out += [(KEY_F24, 1, self.down_on), (KEY_F24, 0, None)]
            self.busy.discard(code)
            self.down.remove(code)
            out.append((code, 0, None))
        for code in [c for c in want if c not in self.down]:
            if not self.down:
                self.down_on = self.target
            self.busy.update(self.down)  # (a chord: what went down first isn't alone)
            self.down.append(code)
            out.append((code, 1, self.down_on))
        if not self.down:
            self.down_on = None
        return out
