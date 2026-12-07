"""Touch modifiers: a thumb resting on the right controller's A holds Shift, on B Ctrl and on X Alt,
as a keyboard's would, on the Frametop panel the right laser is on, and Y's touch is move-all's (the
input relay runs this; input-relay.py's "Touch modifiers"). This is the relay's part: which of the
right hand's face buttons are touched. ft-screens decides what that holds and where
(screens/touchmods.h), so the button-to-modifier map is there alone.

The touches come from the controller reader (game_pause.ControllerWatch, vrserver's web socket,
which takes nothing from games or SteamVR): "vrtouch right a x down a", the right hand's face buttons
touched now and those down now, on each change. The Frame's buttons chatter (a resting thumb gave bursts of touched
and let go within 0.1 s, and one near A and X touched both: issue #10's log), so a touch counts
once it has lasted DEBOUNCE; a let-go counts at once. The set goes to ft-screens as "touch a x" on
each change, and every RESEND while it isn't empty: ft-screens takes a set it hasn't heard for 3 s
as empty, so a relay that dies holds nothing for long.

Nothing is touched while Frametop is paused or a VR game runs (with pause_auto off it runs
unpaused), so a thumb resting on a button never holds a modifier in a game. A face button pressed
while touched is out of the set until it's let go, and goes out before its press does anything, so
pressing A keeps doing what A's mapping does, without Shift. One held down stays out, whatever its
touch sensor says meanwhile: its chatter (touch off and on again with the button still down) mustn't
count it again (council round 1: an offline replay sent "touch a" 80 ms in, A's click down).

A mapped right-hand button waits behind a set ft-screens' socket had no room for (AfterTouch), and a
touched button's press needs ft-screens to hear its cancel before its mapping acts, even if the touches
go back to what ft-screens has meanwhile (owe): the cancel, then the mapping, then the newer set, in that
order (tell, council round 3, R4)."""

DEBOUNCE = 0.08  # a touch counts once it has lasted this long (s)
QUEUE = 32  # mapped right-hand buttons that may wait behind a touch set (AfterTouch): presses wait while there's room
RESEND = 1.0  # a set that isn't empty goes to ft-screens again this often (s)
RETRY = 0.05  # a set ft-screens' socket had no room for goes again this soon (s)
FACE = ("a", "b", "x", "y")  # the right hand's face buttons, in the order the set names them


class TouchSet:
    """The right hand's face buttons touched, as ft-screens hears them: touch() and press() as they
    come, block() for a pause or a VR game; due() is the "touch ..." datagram to send now, if any."""

    def __init__(self):
        self.since = {}  # button -> when its touch began (touched now)
        self.on = set()  # buttons touched for DEBOUNCE or longer
        self.pressed = set()  # pressed while touched: out until let go
        self.down = set()  # down now, as the reader says: out, and stays out until up and let go
        self.blocked = False  # paused, or a VR game runs
        self.sent, self.sent_at = frozenset(), None  # the set ft-screens was told last, and when
        self.due_set = None  # the set due() gave, until delivered() says it went
        self.retry_at = None  # ft-screens' socket had no room for it (failed): due again then, not before
        self.owed = []  # sets ft-screens must hear, oldest first, before what waits behind each (owe)
        self.owed_n = 0  # how many were ever owed...
        self.paid = 0  # ...and how many of those went

    def touch(self, buttons, now):
        """The face buttons touched now (a set of FACE names)."""
        for b in FACE:
            if b not in buttons:
                self.since.pop(b, None)
                self.on.discard(b)
                if b not in self.down:  # (still down: its touch chattering, still out)
                    self.pressed.discard(b)
            elif b not in self.since:
                self.since[b] = now

    def press(self, button):
        """A face button was pressed (a mapped one's "vrbtn"): if touched, it's out until let go. True if it
        was touched (its mapping needs ft-screens to hear that first)."""
        if button in self.since:
            self.pressed.add(button)
            return True
        return False

    def owe(self):
        """What comes next needs ft-screens to hear the set as it is now (a touched button's press, its touch
        out), however the touches change before it goes: it's due before anything newer, and what waits
        behind it waits for it (the number to give AfterTouch.hold). Without it, a press whose cancel didn't
        go, then its button let go and touched again, found the set back where ft-screens had it, and its
        mapping went with the modifier still held there (council round 3, R4)."""
        cur = self.current()
        if not self.owed or self.owed[-1] != cur:
            self.owed.append(cur)
            self.owed_n += 1
        return self.owed_n

    def held(self, buttons):
        """The face buttons down now (the reader's clicks): each is out, and stays out until it's up and
        its touch let go, whatever its touch does while it's down."""
        self.down = set(buttons) & set(FACE)
        self.pressed |= self.down
        self.pressed -= {b for b in self.pressed if b not in self.down and b not in self.since}

    def block(self, on):
        self.blocked = bool(on)

    def tick(self, now):
        """A touch that has lasted DEBOUNCE counts."""
        self.on |= {b for b, t in self.since.items() if now - t >= DEBOUNCE - 1e-6}

    def current(self):
        return frozenset() if self.blocked else frozenset(self.on - self.pressed)

    def due(self, now):
        """The datagram ft-screens should get now: on a change, and every RESEND while not empty. It
        counts as said only once delivered() says it went: until then it's due again."""
        self.tick(now)
        if self.owed:  # a set something waits for: before any newer one
            if self.retry_at is not None and now < self.retry_at - 1e-6:
                return None
            self.due_set = self.owed[0]
            return " ".join(["touch", *(b for b in FACE if b in self.due_set)])
        cur = self.current()
        if cur == self.sent and not (cur and self.sent_at is not None and now - self.sent_at >= RESEND - 1e-6):
            # ft-screens has what's wanted already (a set that didn't go was taken back): nothing is
            # due, and nothing waits for a retry
            self.due_set = self.retry_at = None
            return None
        if self.retry_at is not None and now < self.retry_at - 1e-6:
            return None
        self.due_set = cur
        return " ".join(["touch", *(b for b in FACE if b in cur)])

    def delivered(self, now):
        """The datagram due() gave reached ft-screens (or nothing's there to hold anything)."""
        if self.due_set is not None:
            if self.owed and self.owed[0] == self.due_set:
                self.owed.pop(0)
                self.paid += 1
            self.sent, self.sent_at, self.due_set = self.due_set, now, None
        self.retry_at = None

    def failed(self, now):
        """ft-screens' socket had no room for the datagram due() gave: it's due again RETRY from now,
        whatever deadline it's past (a resend's), so the relay doesn't spin on it meanwhile."""
        self.retry_at = now + RETRY

    def waiting(self):
        """A set ft-screens hasn't had yet waits for room in its socket: what depends on it waits too."""
        return self.retry_at is not None

    def timeout(self, now):
        """Seconds until something is due (a touch counting, or a resend), or a long time."""
        waits = [t + DEBOUNCE - now for b, t in self.since.items() if b not in self.on]
        if self.retry_at is not None:
            waits.append(self.retry_at - now)  # (and not the resend's, which it may be past)
        elif self.owed:
            waits.append(0.0)
        elif self.sent and self.sent_at is not None:
            waits.append(self.sent_at + RESEND - now)
        return max(0.0, min(waits)) if waits else 3600.0


class AfterTouch:
    """Mapped controller buttons waiting behind a touch set ft-screens' socket had no room for (the relay's
    vr_button). A right face button pressed while touched must find its touch modifier gone first, so its
    mapping waits for that set, and the right hand's other buttons wait behind it to keep their order. The
    left hand's go at once: no touch of theirs is in the set (council round 2, R4: its d-pad's dictate_hold
    or a keys: mapping waited too, and a full queue could keep a press and drop its release). A full queue
    (QUEUE) takes no new press, but always the release of every press it took or let go now: a press that
    went is never left without its release, and one that found no room goes with its release."""

    def __init__(self):
        self.queue = []  # (button, value, the owed sets it needs gone: TouchSet.owe), in order
        self.lost = set()  # buttons whose press found the queue full: their release goes nowhere either

    def hold(self, button, value, waiting, need=0):
        """A mapped controller button (VR_BUTTONS' "right/a"), pressed (1) or released (0), while a touch set
        waits for ft-screens or not, needing `need` owed sets gone (TouchSet.owe): True if it waits here (or
        went missing with its press), False if its mapping goes now."""
        if not button.startswith("right/"):
            return False
        if not value and button in self.lost:
            self.lost.discard(button)
            return True
        if not (waiting or self.queue):
            return False
        if value and len(self.queue) >= QUEUE:
            self.lost.add(button)
            return True
        self.queue.append((button, value, need))
        return True

    def take(self, waiting, paid=0):
        """The buttons that waited, in order, once ft-screens has the touch set (nothing waits for it) and the
        owed sets each needs (`paid`: TouchSet.paid)."""
        if waiting:
            return []
        n = 0
        while n < len(self.queue) and self.queue[n][2] <= paid:
            n += 1
        out, self.queue = self.queue[:n], self.queue[n:]
        return [(b, v) for b, v, _ in out]


def tell(touch, after, now, send, act):
    """ft-screens hears touch set `touch` (a TouchSet) when it's due, by send(msg), False if its socket had no
    room; then the mapped buttons that waited behind it (`after`, an AfterTouch) act, act(button, value), in
    order. A set something waits for goes first, what waited for it next, and then the touches since (owe)."""
    while True:
        msg = touch.due(now)
        if msg is not None:
            if not send(msg):
                touch.failed(now)  # due again after RETRY, a let-go included
                return
            touch.delivered(now)
        # (just sent, or ft-screens had it already: the set that didn't go was taken back)
        for button, value in after.take(touch.waiting(), touch.paid):
            act(button, value)
        if msg is None:
            return


def button(touch, after, name, value, now, send, act):
    """A mapped controller button (VR_BUTTONS' "right/a") from the pointer helper, pressed (1) or released (0):
    its mapping acts, act(name, value), now or once ft-screens has what it needs. A touched face button's
    press takes its touch out first (ft-screens processes its datagrams in order), so the press does what
    its mapping does, without Shift: if that set can't go yet, it's owed, and the mapping waits for it."""
    side, _, face = name.partition("/")
    if value == 1 and side == "right" and face in FACE:
        touched = touch.press(face)
        tell(touch, after, now, send, act)
        if touched and touch.waiting():
            touch.owe()
    if not after.hold(name, value, touch.waiting(), touch.owed_n):
        act(name, value)

