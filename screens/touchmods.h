#ifndef FT_TOUCHMODS_H
#define FT_TOUCHMODS_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <linux/input-event-codes.h>
// Touch modifiers (issue #14's spec, #27): a thumb resting on the right controller's A holds Shift,
// on B Ctrl and on X Alt, as a keyboard's would, on the Frametop panel the right laser is on. Y's
// touch arms move-all (#29): either hand's trigger on a panel moves every panel as one. The input relay reads the touches (game_pause.ControllerWatch, vrserver's web
// socket) and waits out the buttons' chatter (input/touchmods.py); it says the touch set here as
// "touch a x" on each change and every second, an empty one while paused or in a VR game, and takes
// a face button out of it while it's pressed. Everything after that is ft-screens', and this header
// is its pure part, so its test runs anywhere (screens/tests/touchmods-test.c):
//   - where they go (ft_touch_target): the right laser's target: a desktop screen, a remote display's
//     stream, or nowhere (off our panels, paused, a VR game, the screens hidden, gamepad mode);
//   - what a touch set holds there (ft_touch_decide): the modifiers, in the order they go down, the
//     tinted beam's colours (#28: screens/vrbeam.cpp draws it), and whether move-all is armed. The group
//     resize (#30) adds its answer to the decision;
//   - what a laser's trigger is with Y touched (ft_touch_press, ft_touch_release; #29): either hand's
//     press on one of our panels starts Move All Windows there (vrlayoutgrab.cpp) and never reaches the
//     app, and nor does its release;
//   - the keys that takes (struct ft_touch, ft_touch_update): down on the target, up on the target
//     they went down on when it changes or the touch ends, then down on the new one; F24 before a
//     lone Alt's release so the app doesn't open its menu bar (as the relay does for a bound Meta
//     tap), but not with another modifier held there (a terminal would type it);
//   - who holds a key on a target (struct ft_holds): a keyboard, a mapped button's keys and a touch
//     may hold the same modifier, and it stays down there while any of them does.
// Every key that goes down comes up on the target it went down on (docs/charts/G3-input-Keys.tla,
// config Touch).

enum { FT_TOUCH_A = 1, FT_TOUCH_B = 2, FT_TOUCH_X = 4, FT_TOUCH_Y = 8 };  // the right hand's face buttons, touched

// A target: the Frame's desktop (its KWin screens are one seat: which of them doesn't matter), a
// remote display's stream (its screen's index, 0 up), or none.
#define FT_TOUCH_NONE (-1)
#define FT_TOUCH_DESKTOP (-2)

// What ft-screens knows of the right laser now.
struct ft_touch_view {
    int panel;     // the panel its laser is on (-1: none; a bar, a control or Steam's panels are none)
    bool remote;   // that panel is a remote display's stream
    bool shown;    // the screens show (ft_vr_screens_shown: not hidden, not PIN locked)
    bool paused;   // Frametop is paused for a VR game
    bool gamepad;  // gamepad mode: the thumbs rest on the face buttons to play
    bool game;     // a VR game runs (g_gameRunning), paused or not: the relay's word may be late or gone
    bool carrying; // Move All Windows carries the room (Y's or the bar menu's): the touch holds no modifier
};

static inline int ft_touch_target(const struct ft_touch_view *v) {
    if (v->panel < 0 || !v->shown || v->paused || v->gamepad || v->game) return FT_TOUCH_NONE;
    return v->remote ? v->panel : FT_TOUCH_DESKTOP;
}

// A laser action on panel `panel` (remote: a remote display's; gsapp: a gamescope app's) counts the
// touch modifiers held on target `on` (Alt+click carrying a window, a carry's Ctrl and Alt modes):
// only on their own target. A gamescope app's panel is never one (gamescope isn't KWin).
static inline bool ft_touch_on_panel(int on, int panel, bool remote, bool gsapp) {
    if (on == FT_TOUCH_DESKTOP) return !remote && !gsapp;
    return on >= 0 && remote && panel == on;
}

// The relay's touch set, from the words after "touch": the face buttons it names ("a", "b", "x", "y").
static inline unsigned ft_touch_buttons(const char *words) {
    static const char names[] = "abxy";
    unsigned set = 0;
    for (const char *w = words; *w;) {
        while (*w == ' ') ++w;
        const char *end = w;
        while (*end && *end != ' ') ++end;
        if (end - w == 1)
            for (int i = 0; i < 4; ++i)
                if (*w == names[i]) set |= 1u << i;
        w = end;
    }
    return set;
}

// Each button's modifier, in the order a chord's go down. Left-hand codes: Right Alt is AltGr on
// many layouts. Y holds none.
static const struct { unsigned button; uint32_t code; } ft_touch_mods[] = {
    {FT_TOUCH_A, KEY_LEFTSHIFT}, {FT_TOUCH_B, KEY_LEFTCTRL}, {FT_TOUCH_X, KEY_LEFTALT}};
#define FT_TOUCH_MODS (sizeof ft_touch_mods / sizeof *ft_touch_mods)

static inline bool ft_touch_is_mod(uint32_t code) {
    for (unsigned i = 0; i < FT_TOUCH_MODS; ++i)
        if (ft_touch_mods[i].code == code) return true;
    return false;
}

// The tinted beam (#28): while a touch holds something or arms move-all, ft-screens draws a thin beam over SteamVR's laser,
// from the right controller's tip to where it hits the panel (screens/vrbeam.cpp, laserbeam.h), in the
// touched buttons' colours: one colour, or a chord's alternating along it in this order from the
// controller. With nothing touched, or the gate shut, there's none and SteamVR's laser is as it was.
// None of them is white (the resize edges) or cyan (the snap and swap glow, the carried panel's aqua).
static const struct { unsigned button; uint32_t rgb; } ft_touch_beam_colours[] = {
    {FT_TOUCH_A, 0xFFE01Au},   // Shift: yellow
    {FT_TOUCH_B, 0x2EE04Bu},   // Ctrl: green
    {FT_TOUCH_X, 0xFF8214u},   // Alt: orange
    {FT_TOUCH_Y, 0xFF28C8u}};  // move-all: fuchsia, carry-all's border (softglow.h's kFuchsia)
#define FT_TOUCH_BEAMS (sizeof ft_touch_beam_colours / sizeof *ft_touch_beam_colours)

struct ft_touch_decision {
    int target;                      // where they go (FT_TOUCH_NONE: nowhere, and nothing is held)
    uint32_t hold[FT_TOUCH_MODS];    // the modifiers to hold, in order
    unsigned n;
    uint32_t beam[FT_TOUCH_BEAMS];   // the beam's colours (0xRRGGBB), in order from the controller
    unsigned beams;                  // ...how many (0: no beam)
    bool armed;                      // Y is touched there: a trigger on a panel moves everything (ft_touch_press)
};

// Y with a modifier (a thumb across Y and X) holds both, and the trigger is move-all's (ft_touch_press):
// no modified click reaches the app. While Move All Windows carries, the touch holds no modifier at all
// (what was down comes up on its target, and goes down again after if still touched): the thumb on its
// way from Y to the stick, to push or pull the set, brushes A, B and X. The beam then shows Y's colour
// alone, what's in force.
static inline struct ft_touch_decision ft_touch_decide(unsigned touched, const struct ft_touch_view *v) {
    struct ft_touch_decision d;
    memset(&d, 0, sizeof d);
    d.target = ft_touch_target(v);
    if (d.target == FT_TOUCH_NONE) return d;
    d.armed = (touched & FT_TOUCH_Y) != 0;
    if (v->carrying) touched &= FT_TOUCH_Y;
    for (unsigned i = 0; i < FT_TOUCH_MODS; ++i)
        if (touched & ft_touch_mods[i].button) d.hold[d.n++] = ft_touch_mods[i].code;
    for (unsigned i = 0; i < FT_TOUCH_BEAMS; ++i)
        if (touched & ft_touch_beam_colours[i].button) d.beam[d.beams++] = ft_touch_beam_colours[i].rgb;
    return d;
}

// ---------------------------------------------------------------- move-all (#29)

// Y touched arms move-all. A laser's press is its trigger's (OpenVR's left mouse button) by either hand's
// controller (the touch is always the right's, the aim either: decision #8), on one of our panels, judged
// by where that laser is (`aim`: its panel, with the touch gate's view), not the right laser's. Then:
//   FT_PRESS_MOVEALL  Move All Windows starts there, held by that controller (vrlayoutgrab.cpp). Its
//                     release is the carry's (the bar's release catcher, vrbarhold.cpp's BarClaims), and
//                     the thumbstick pushes and pulls the set (CarryWheel);
//   FT_PRESS_EATEN    the panel can't be held for it (pinned to the head, a wrist or the dashboard on its
//                     own, glued to another, or already moved): nothing moves;
//   FT_PRESS_APP      anything else: the press is the app's, as without the touch.
// MOVEALL and EATEN use the press up: the app never gets it, and its release comes back to
// ft_touch_release to be used up too. Off our panels (no `aim` target: nothing, Steam's dashboard, a
// bar), or with the gate shut (paused, hidden, gamepad mode, a VR game), it does nothing. Lifting Y
// mid-carry doesn't end it: the thumb leaves Y for the stick. Only the trigger's release does.
enum ft_touch_press_is { FT_PRESS_APP, FT_PRESS_MOVEALL, FT_PRESS_EATEN };

// The devices whose trigger press was used up: their release is too (one bit per OpenVR device index).
struct ft_touch_clicks { uint64_t eaten; };

static inline uint64_t ft_touch_device_bit(unsigned dev) { return dev < 64 ? 1ull << dev : 0; }

static inline enum ft_touch_press_is ft_touch_press(struct ft_touch_clicks *c, unsigned touched, const struct ft_touch_view *aim,
                                                    unsigned dev, bool controller, bool trigger, bool holdable) {
    if (!trigger) return FT_PRESS_APP;
    c->eaten &= ~ft_touch_device_bit(dev);   // (a mark left by a carry whose release the catcher took)
    if (!controller || !(touched & FT_TOUCH_Y) || ft_touch_target(aim) == FT_TOUCH_NONE) return FT_PRESS_APP;
    c->eaten |= ft_touch_device_bit(dev);
    return holdable ? FT_PRESS_MOVEALL : FT_PRESS_EATEN;
}

// A laser's release on one of our panels: true if its press was used up (ft_touch_press), so it is too.
static inline bool ft_touch_release(struct ft_touch_clicks *c, unsigned dev, bool trigger) {
    const uint64_t bit = ft_touch_device_bit(dev);
    if (!trigger || !(c->eaten & bit)) return false;
    c->eaten &= ~bit;
    return true;
}

// ---------------------------------------------------------------- the keys a touch set takes

struct ft_touch {
    unsigned touched;  // the relay's touch set (FT_TOUCH_*)
    unsigned spent;    // touched through a "keys release": they hold nothing until let go
    int on;            // the target the keys are down on (FT_TOUCH_NONE with none down)
    unsigned n;
    struct {
        uint32_t code;
        bool alone;    // nothing came after its press: its release would be a tap
        bool routed;   // its press reached the target (ft_touch_routed)
    } down[FT_TOUCH_MODS];   // in the order they went down
};

static inline void ft_touch_init(struct ft_touch *t) {
    memset(t, 0, sizeof *t);
    t->on = FT_TOUCH_NONE;
}

// The relay's touch set came. A button let go is no longer spent.
static inline void ft_touch_heard(struct ft_touch *t, unsigned touched) {
    t->spent &= touched;
    t->touched = touched;
}

// ft-screens let go of every key ("keys release"): what was down is forgotten, and a button still
// touched holds nothing until it's let go, so a touch sensor that sticks can't keep a modifier down.
static inline void ft_touch_letgo(struct ft_touch *t) {
    t->n = 0, t->on = FT_TOUCH_NONE;
    t->spent = t->touched;
}

static inline void ft_touch_not_alone(struct ft_touch *t) {
    for (unsigned i = 0; i < t->n; ++i) t->down[i].alone = false;
}

// A key, a mouse button, a laser's click or a scroll reached `target`: if that's where they're down,
// no release of those is a tap. Input that went elsewhere (typing on a PC) changes nothing here.
static inline void ft_touch_input(struct ft_touch *t, int target) {
    if (t->n && t->on == target) ft_touch_not_alone(t);
}

// Target `target` let go of every key (a remote screen's blur, the desktop's screen closing): what
// was down there is forgotten, and goes down again with the next update if it's still wanted.
static inline void ft_touch_forget(struct ft_touch *t, int target) {
    if (t->on == target) t->n = 0, t->on = FT_TOUCH_NONE;
}

// A press the caller didn't put on the target after all (a 3D mouse's carry took it): its release
// then goes nowhere either.
static inline void ft_touch_routed(struct ft_touch *t, uint32_t code, bool routed) {
    for (unsigned i = 0; i < t->n; ++i)
        if (t->down[i].code == code) t->down[i].routed = routed;
}

// The relay's own F24 (a bound Meta tap's guard, input-relay.py) may go to `target`: no touch modifier
// is down there. One that is already keeps the tap from being one, and a terminal would type the F24.
static inline bool ft_touch_f24_ok(const struct ft_touch *t, int target) { return !t->n || t->on != target; }

struct ft_touch_key {
    uint32_t code;
    int value;    // 1 down, 0 up
    int target;   // where it goes
    bool routed;  // a release: its press reached the target (a press: true until ft_touch_routed says)
};
struct ft_touch_step {
    unsigned n;
    struct ft_touch_key key[2 * FT_TOUCH_MODS + 2];   // the releases, a lone Alt's F24, the presses
};

static inline void ft_touch_key_add(struct ft_touch_step *s, uint32_t code, int value, int target, bool routed) {
    struct ft_touch_key *k = &s->key[s->n++];
    k->code = code, k->value = value, k->target = target, k->routed = routed;
}

// The touch set in force: a spent button holds nothing, tints nothing and arms nothing.
static inline unsigned ft_touch_set(const struct ft_touch *t) { return t->touched & ~t->spent; }

// What the touch set wants now: the keys ft_touch_update brings down, the beam, and move-all.
static inline struct ft_touch_decision ft_touch_now(const struct ft_touch *t, const struct ft_touch_view *v) {
    return ft_touch_decide(ft_touch_set(t), v);
}

// The keys that bring what's down in line with the touch set and the view, in order. `others`: another
// source (a keyboard, a mapped button) holds a modifier where they're down now (ft_holds_other_mods).
static inline struct ft_touch_step ft_touch_update(struct ft_touch *t, const struct ft_touch_view *v, bool others) {
    struct ft_touch_step s;
    memset(&s, 0, sizeof s);
    const struct ft_touch_decision d = ft_touch_now(t, v);
    const bool moved = t->n && t->on != d.target;
    for (unsigned i = t->n; i-- > 0;) {
        bool wanted = false;
        for (unsigned j = 0; j < d.n; ++j) wanted |= d.hold[j] == t->down[i].code;
        if (wanted && !moved) continue;
        // alone since it went down, alone now, and nothing else held there: a tap there
        if (t->down[i].code == KEY_LEFTALT && t->down[i].alone && t->n == 1 && !others) {
            ft_touch_key_add(&s, KEY_F24, 1, t->on, true);
            ft_touch_key_add(&s, KEY_F24, 0, t->on, true);
        }
        ft_touch_key_add(&s, t->down[i].code, 0, t->on, t->down[i].routed);
        for (unsigned j = i + 1; j < t->n; ++j) t->down[j - 1] = t->down[j];
        --t->n;
    }
    if (!t->n) t->on = FT_TOUCH_NONE;
    for (unsigned j = 0; j < d.n; ++j) {
        bool there = false;
        for (unsigned i = 0; i < t->n; ++i) there |= t->down[i].code == d.hold[j];
        if (there) continue;
        if (!t->n) t->on = d.target;
        ft_touch_not_alone(t);   // (a chord: what went down first isn't alone)
        t->down[t->n].code = d.hold[j], t->down[t->n].alone = true, t->down[t->n].routed = true, ++t->n;
        ft_touch_key_add(&s, d.hold[j], 1, t->on, true);
    }
    return s;
}

// ---------------------------------------------------------------- who holds a key, per target

// The sources that can hold a modifier on a target: the relay's keys (a keyboard, a mapped button's
// keys:, Full Keyboard) and a touch. A key goes down on a target with the first to hold it there and
// comes up with the last; a source's own press or release of it otherwise changes nothing there.
enum { FT_BY_KEYS = 1, FT_BY_TOUCH = 2 };
#define FT_HOLDS_MAX 32   // the modifiers, and on a remote screen every key held there

struct ft_hold { int target; uint32_t code; unsigned by; };
struct ft_holds {
    unsigned n;
    struct ft_hold h[FT_HOLDS_MAX];
};

static inline int ft_holds_find(const struct ft_holds *h, int target, uint32_t code) {
    for (unsigned i = 0; i < h->n; ++i)
        if (h->h[i].target == target && h->h[i].code == code) return (int)i;
    return -1;
}

// `by` holds `code` on `target` now: true if it goes down there (nobody held it there). With no room
// left it goes down untracked, as it would without this.
static inline bool ft_holds_press(struct ft_holds *h, int target, uint32_t code, unsigned by) {
    const int i = ft_holds_find(h, target, code);
    if (i >= 0) {
        const bool first = !h->h[i].by;
        h->h[i].by |= by;
        return first;
    }
    if (h->n < FT_HOLDS_MAX) h->h[h->n].target = target, h->h[h->n].code = code, h->h[h->n].by = by, ++h->n;
    return true;
}

// `by` lets go of `code` on `target`: true if it comes up there (nobody else holds it there; one
// nobody held there goes too, as it would without this).
static inline bool ft_holds_release(struct ft_holds *h, int target, uint32_t code, unsigned by) {
    const int i = ft_holds_find(h, target, code);
    if (i < 0) return true;
    h->h[i].by &= ~by;
    if (h->h[i].by) return false;
    h->h[i] = h->h[--h->n];
    return true;
}

static inline bool ft_holds_by(const struct ft_holds *h, int target, uint32_t code, unsigned by) {
    const int i = ft_holds_find(h, target, code);
    return i >= 0 && (h->h[i].by & by);
}

// One of the eight modifiers.
static inline bool ft_touch_modifier(uint32_t code) {
    static const uint32_t mods[] = {KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTSHIFT, KEY_RIGHTSHIFT,
                                    KEY_LEFTALT,  KEY_RIGHTALT,  KEY_LEFTMETA,  KEY_RIGHTMETA};
    for (unsigned i = 0; i < sizeof mods / sizeof *mods; ++i)
        if (mods[i] == code) return true;
    return false;
}

// A source other than `by` holds a modifier on `target`.
static inline bool ft_holds_other_mods(const struct ft_holds *h, int target, unsigned by) {
    for (unsigned i = 0; i < h->n; ++i)
        if (h->h[i].target == target && (h->h[i].by & ~by) && ft_touch_modifier(h->h[i].code)) return true;
    return false;
}

// The keys `by` alone holds on `target`, into out (FT_HOLDS_MAX of room): how many.
static inline unsigned ft_holds_only(const struct ft_holds *h, int target, unsigned by, uint32_t *out) {
    unsigned n = 0;
    for (unsigned i = 0; i < h->n; ++i)
        if (h->h[i].target == target && h->h[i].by == by) out[n++] = h->h[i].code;
    return n;
}

// Source `by` let go of everything on `target` (a remote display's typing blur: the keys'): what
// another source holds stays.
static inline void ft_holds_drop_by(struct ft_holds *h, int target, unsigned by) {
    for (unsigned i = h->n; i-- > 0;)
        if (h->h[i].target == target && !(h->h[i].by &= ~by)) h->h[i] = h->h[--h->n];
}

// The keys `by` holds on `target`, into out (FT_HOLDS_MAX of room): how many.
static inline unsigned ft_holds_codes(const struct ft_holds *h, int target, unsigned by, uint32_t *out) {
    unsigned n = 0;
    for (unsigned i = 0; i < h->n; ++i)
        if (h->h[i].target == target && (h->h[i].by & by)) out[n++] = h->h[i].code;
    return n;
}

// Target `target` let go of every key: nobody holds any there.
static inline void ft_holds_drop(struct ft_holds *h, int target) {
    for (unsigned i = h->n; i-- > 0;)
        if (h->h[i].target == target) h->h[i] = h->h[--h->n];
}

static inline void ft_holds_clear(struct ft_holds *h) { h->n = 0; }

// ---------------------------------------------------------------- the relay's keys among them

// A relay key going to `target` (a remote screen, or the desktop): true if it's sent there. A modifier
// goes down with the first source to hold it there and up with the last (ft_holds), so a keyboard's
// Alt on a target a touch holds Alt on sends nothing. A key that is sent there is input after the touch
// modifiers down there: their release is no tap (ft_touch_input); one deduplicated away isn't.
static inline bool ft_touch_route_key(struct ft_touch *t, struct ft_holds *h, int target, uint32_t code, int value) {
    // (every key on a remote screen, so a blur that keeps the touch's can let go of the rest: FT_BLUR_KEYS)
    if ((target >= 0 || ft_touch_modifier(code)) &&
        !(value ? ft_holds_press(h, target, code, FT_BY_KEYS) : ft_holds_release(h, target, code, FT_BY_KEYS)))
        return false;
    ft_touch_input(t, target);
    return true;
}

// What a remote display's backend gets as typing leaves it (app: its "display:...", "window:...",
// "apple:...", "kwin:..." or "peer:..."), with n touch modifiers held there:
//   FT_BLUR_PLAIN  "blur": every key there comes up. With none held there, or on a Mac (ft-appless),
//                  where a bare Option tap opens nothing; the touch presses its own again.
//   FT_BLUR_KEEP   "blur keep 42 56": ft-stream's Moonlight streams let go of every key but those.
//   FT_BLUR_KEYS   no blur (KWin Window Stream and a Together panel know plain "blur" alone): only the
//                  keys the relay's keys alone hold there come up (ft_holds_only), one by one.
enum ft_blur { FT_BLUR_PLAIN, FT_BLUR_KEEP, FT_BLUR_KEYS };
static inline enum ft_blur ft_touch_blur(const char *app, unsigned n) {
    if (!n || !strncmp(app, "apple:", 6)) return FT_BLUR_PLAIN;
    return !strncmp(app, "kwin:", 5) || !strncmp(app, "peer:", 5) ? FT_BLUR_KEYS : FT_BLUR_KEEP;
}

// What the right laser's event is to the touch modifiers. A click or a scroll has them where the laser
// is first (FT_TOUCH_SYNC); the laser's own moves (onto a panel, off it, onto its popup) wait for the end
// of the poll (touch_step each tick), so a leave and an enter queued together don't let go and press again.
enum ft_touch_in { FT_TOUCH_IN_ENTER, FT_TOUCH_IN_LEAVE, FT_TOUCH_IN_MOVE, FT_TOUCH_IN_CLICK, FT_TOUCH_IN_SCROLL };
static inline bool ft_touch_sync_first(enum ft_touch_in in) { return in == FT_TOUCH_IN_CLICK || in == FT_TOUCH_IN_SCROLL; }
#endif
