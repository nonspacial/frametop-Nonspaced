#ifndef FT_TOUCHMODS_H
#define FT_TOUCHMODS_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <linux/input-event-codes.h>
// Touch modifiers (issue #14's spec, #27): a thumb resting on the right controller's A holds Shift,
// on B Ctrl and on X Alt, as a keyboard's would, on the Frametop panel the right laser is on. Y's
// touch arms move-all (#29): either hand's trigger on a panel moves every panel as one. The input
// relay reads the touches (game_pause.ControllerWatch, vrserver's web socket) and waits out the
// buttons' chatter (input/touchmods.py); it says the touch set here as
// "touch a x" on each change and every second, an empty one while paused or in a VR game, and takes
// a face button out of it while it's pressed. Everything after that is ft-screens', and this header
// is its pure part, so its test runs anywhere (screens/tests/touchmods-test.c):
//   - where they go (ft_touch_target): the right laser's target: a desktop screen, a remote display's
//     stream, or nowhere (off our panels that show, paused, a VR game, Steam's PIN lock, gamepad mode);
//   - what a touch set holds there (ft_touch_decide): the modifiers, in the order they go down, the
//     tinted beam's colours (#28: screens/vrbeam.cpp draws it), and whether move-all is armed. The group
//     resize (#30) adds its answer to the decision;
//   - what a laser's trigger is with Y touched (ft_touch_press, ft_touch_release; #29): either hand's
//     press on one of our panels starts Move All Windows there (vrlayoutgrab.cpp) and never reaches the
//     app, and nor does its release;
//   - the keys that takes (struct ft_touch, ft_touch_apply): down on the target, up on the target
//     they went down on when it changes or the touch ends, then down on the new one; F24 before a
//     lone Alt's release so the app doesn't open its menu bar (as the relay does for a bound Meta
//     tap), but not with another modifier held there (a terminal would type it);
//   - who holds a key on a target (struct ft_holds): a keyboard, a mapped button's keys and a touch
//     may hold the same modifier, and it stays down there while any of them does;
//   - what reaches each target (struct ft_touch_io, ft_touch_send, ft_touch_relay_key, ft_touch_release_all):
//     compositor.c's calls, in its order, with its sends passed in, so the test sees what KWin and a
//     host get; a press a remote display turns away is not held there, and goes again as there's room;
//   - the laser's events in the order they happened, across a panel's overlays (ft_laser_order).
// Every key that goes down comes up on the target it went down on (docs/charts/G3-input-Keys.tla,
// config Touch).

enum { FT_TOUCH_A = 1, FT_TOUCH_B = 2, FT_TOUCH_X = 4, FT_TOUCH_Y = 8 };  // the right hand's face buttons, touched

// A target: the Frame's desktop (its KWin screens are one seat: which of them doesn't matter), a
// remote display's stream (its screen's index, 0 up), or none.
#define FT_TOUCH_NONE (-1)
#define FT_TOUCH_DESKTOP (-2)

// What ft-screens knows of the right laser now.
struct ft_touch_view {
    int panel;     // the panel its laser is on, if it shows (-1: none; a bar, a control or Steam's panels are none)
    bool remote;   // that panel is a remote display's stream
    bool locked;   // Steam's PIN lock is on
    bool paused;   // Frametop is paused for a VR game
    bool gamepad;  // gamepad mode: the thumbs rest on the face buttons to play
    bool game;     // a VR game runs (g_gameRunning), paused or not: the relay's word may be late or gone
    bool carrying; // Move All Windows carries the room (Y's or the bar menu's): the touch holds no modifier
};

// The gate, whatever the laser is on: no PIN lock, nothing's paused, no gamepad mode, no VR game. Not
// whether the desktop's screens show (ft_vr_screens_shown, the visibility mode's): in Toggle mode with
// the desktop hidden, the dashboard's tiles show with the dashboard, and a panel that shows is the
// laser's panel (its own visibility: ft_vr_right_laser_panel), as move-all's is.
static inline bool ft_touch_open(const struct ft_touch_view *v) { return !v->locked && !v->paused && !v->gamepad && !v->game; }

static inline int ft_touch_target(const struct ft_touch_view *v) {
    if (v->panel < 0 || !ft_touch_open(v)) return FT_TOUCH_NONE;
    return v->remote ? v->panel : FT_TOUCH_DESKTOP;
}

// The target of panel `panel`'s laser actions (remote: a remote display's; gsapp: a gamescope app's; steam:
// Steam's tile): a laser action there (Alt+click carrying a window, a carry's Ctrl and Alt modes) counts the
// touch modifiers held on that target only (vrmods.cpp's, with ft_touch_holding). A gamescope app's panel and
// Steam's tile are none (FT_TOUCH_NONE: no KWin there, and the gate's ft_vr_right_laser_panel gives neither).
static inline int ft_touch_panel_target(int panel, bool remote, bool gsapp, bool steam) {
    return gsapp || steam ? FT_TOUCH_NONE : remote ? panel : FT_TOUCH_DESKTOP;
}

// The right laser's view for the gate (compositor.c's touch_view, which fills `v` by its fields): its panel
// counts if it's a remote display's whose stream runs (v.remote) or one of the desktop's screens (`screen`); a
// bar, a control or another kind of panel is none.
static inline struct ft_touch_view ft_touch_view_of(struct ft_touch_view v, bool screen) {
    if (!v.remote && !(v.panel >= 0 && screen)) v.panel = -1;
    return v;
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

// One of the touch's own modifiers (A's, B's and X's).
static inline bool ft_touch_own_mod(uint32_t code) {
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
// controller (the touch is always the right's, the aim either: decision #8), on a panel move-all can be
// held from, judged by where that laser is, not the right laser: ft-screens' "move-all panel" is any of
// ours (a screen, a floating window, a remote display, a gamescope app, Steam's tile) that offers Move All
// Windows in its bar's menu (not one riding on the head, a wrist or the dashboard on its own), and isn't
// glued to another. Our panel's content that isn't one (riding or glued) is still ours: decision #8 says
// the trigger never reaches the app during the touch. A bar, a control, the catcher or nothing is no
// panel (they keep their own handling). Then:
//   FT_PRESS_MOVEALL  Move All Windows starts there, held by that controller (vrlayoutgrab.cpp). Its
//                     release ends the carry (the bar's release catcher, vrbarhold.cpp's BarClaims, sees it
//                     first wherever the laser is), and the thumbstick pushes and pulls the set (CarryWheel);
//   FT_PRESS_EATEN    that panel moves already (another laser holds it, a carry), or it's our content that
//                     can't carry everything: nothing moves;
//   FT_PRESS_APP      anything else: the press is the app's, as without the touch.
// MOVEALL and EATEN use the press up, and its release is ours too, wherever it lands (ft_touch_clicks).
// With move-all's gate shut (paused, gamepad mode, a VR game), or off our panels, it does nothing.
// Lifting Y mid-carry doesn't end it: the thumb leaves Y for the stick. Only the trigger's release does.
enum ft_touch_press_is { FT_PRESS_APP, FT_PRESS_MOVEALL, FT_PRESS_EATEN };

// A laser's button on a panel, as move-all sees it.
struct ft_touch_trigger {
    unsigned dev;     // the OpenVR device whose laser it is
    int panel;        // the move-all panel that laser is on (-1: none)
    bool controller;  // a hand's controller (not the 3D mouse, not a hand's ray)
    bool trigger;     // its trigger (the left button), not another
    bool moving;      // that panel moves already: there's nothing to hold
    bool content;     // the laser is on our panel's content (or a popup) that shows, move-all's or not
};

// Move-all's own gate: nothing paused, no gamepad mode, no VR game. Not `shown`, which is the desktop's
// mode: in Toggle mode with the desktop hidden, the dashboard's tiles show with the dashboard, and move-all
// works from them. Whether the aimed panel shows is the caller's (its panel is -1 if not); Steam's PIN lock
// empties the touch set.
static inline bool ft_touch_moveall_open(const struct ft_touch_view *v) { return !v->paused && !v->gamepad && !v->game; }

// Where a hand's laser may start move-all now: its move-all panel, move-all's gate open.
static inline bool ft_touch_moveall_on(const struct ft_touch_view *gate, int panel) {
    return panel >= 0 && ft_touch_moveall_open(gate);
}

// The triggers whose release is ours (one bit per OpenVR device index): a press move-all used up, so its
// release never reaches an app either, wherever it lands (on content, a bar, the catcher) and however the
// carry ended meanwhile (a reset or a pause lets go of it while the trigger's still held, and the catcher
// stops taking its release then). The overlay dispatcher (vrbarhold.cpp's PollOverlay) sees every laser
// event on our overlays: each trigger press first ends that device's old claim (ft_touch_trigger_down),
// whatever it lands on, so a release that went where we don't see can't make us swallow a later one; each
// trigger release ours is used up there (ft_touch_release), the catcher's carry release too.
struct ft_touch_clicks { uint64_t ours; };

static inline uint64_t ft_touch_device_bit(unsigned dev) { return dev < 64 ? 1ull << dev : 0; }

// A trigger press by `dev`, on any of our overlays, before anything else has it.
static inline void ft_touch_trigger_down(struct ft_touch_clicks *c, unsigned dev) { c->ours &= ~ft_touch_device_bit(dev); }

static inline enum ft_touch_press_is ft_touch_press(struct ft_touch_clicks *c, unsigned touched, const struct ft_touch_view *gate,
                                                    const struct ft_touch_trigger *p) {
    if (!p->trigger || !p->controller || !(touched & FT_TOUCH_Y) || !ft_touch_moveall_open(gate) || (p->panel < 0 && !p->content))
        return FT_PRESS_APP;
    c->ours |= ft_touch_device_bit(p->dev);
    return p->moving || p->panel < 0 ? FT_PRESS_EATEN : FT_PRESS_MOVEALL;
}

// A laser's release by `dev`, on any of our overlays: true if it's the release of a trigger press move-all
// used up, which is used up too. Its claim ends either way.
static inline bool ft_touch_release(struct ft_touch_clicks *c, unsigned dev, bool trigger) {
    const uint64_t bit = ft_touch_device_bit(dev);
    if (!trigger || !(c->ours & bit)) return false;
    c->ours &= ~bit;
    return true;
}

// A button's beam colour (0: none).
static inline uint32_t ft_touch_colour(unsigned button) {
    for (unsigned i = 0; i < FT_TOUCH_BEAMS; ++i)
        if (ft_touch_beam_colours[i].button == button) return ft_touch_beam_colours[i].rgb;
    return 0;
}

// The tinted beams, one per hand (FT_HAND_RIGHT, FT_HAND_LEFT). Y's fuchsia shows on a laser exactly
// where ft_touch_press would use its trigger up (move-all's gate open): on a move-all panel, where it moves
// everything, and on our content that can't carry the rest (riding on a wrist, glued to another), where
// nothing moves and the app still gets no click (the beam tells the truth about
// the trigger). The left's too. The modifiers' colours only on the right laser's touch panel (the
// decision's). Where both are, they're one panel, and the beam has the modifiers' colours, then Y's.
enum { FT_HAND_RIGHT, FT_HAND_LEFT, FT_HANDS };
struct ft_touch_beams {
    uint32_t rgb[FT_HANDS][FT_TOUCH_BEAMS];
    unsigned n[FT_HANDS];   // 0: no beam on that laser
    int panel[FT_HANDS];    // the panel each is drawn to (-1: none)
};

// `d`: the decision for the touch set and the right laser's touch view `v`; `aim`: each hand's move-all
// panel (-1: none); `content`: the panel of ours each hand's laser is on, showing, move-all's or not (-1:
// none), as ft_touch_trigger's content says for that laser's press.
static inline struct ft_touch_beams ft_touch_beam_of(unsigned touched, const struct ft_touch_view *v,
                                                      const struct ft_touch_decision *d, const int aim[FT_HANDS],
                                                      const int content[FT_HANDS]) {
    struct ft_touch_beams b;
    memset(&b, 0, sizeof b);
    const uint32_t fuchsia = ft_touch_colour(FT_TOUCH_Y);
    for (int h = 0; h < FT_HANDS; ++h) b.panel[h] = -1;
    for (unsigned i = 0; i < d->beams; ++i)
        if (d->beam[i] != fuchsia) b.rgb[FT_HAND_RIGHT][b.n[FT_HAND_RIGHT]++] = d->beam[i];
    if (b.n[FT_HAND_RIGHT]) b.panel[FT_HAND_RIGHT] = v->panel;
    for (int h = 0; h < FT_HANDS; ++h) {
        const int at = aim[h] >= 0 ? aim[h] : content[h];   // (where that trigger is used up)
        if ((touched & FT_TOUCH_Y) && ft_touch_moveall_on(v, at) && (b.panel[h] < 0 || b.panel[h] == at))
            b.rgb[h][b.n[h]++] = fuchsia, b.panel[h] = at;
    }
    return b;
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
    bool guard_dropped;      // the relay's guard F24 went nowhere: so does its release (ft_touch_guard_drops)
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
    t->guard_dropped = false;   // (nothing has the guard down: there's nothing to pair)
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

// The 3D mouse's carry is over (or none runs): the keys it took as its mode, which never went down on the
// desktop, are forgotten, so the next step presses those still wanted there (one
// touched during the carry was never pressed after it, and the beam showed Ctrl that KWin didn't have).
static inline void ft_touch_carry_over(struct ft_touch *t) {
    unsigned n = 0;
    for (unsigned i = 0; i < t->n; ++i)
        if (t->down[i].routed) t->down[n++] = t->down[i];
    if (!(t->n = n)) t->on = FT_TOUCH_NONE;
}

// The relay's own F24 (a bound Meta tap's guard, input-relay.py) may go to `target`: no touch modifier's
// press reached it. One that did already keeps the tap from being one, and a terminal would type the F24. One
// the 3D mouse's carry took as its mode never went down there (routed false): the tap needs its guard.
static inline bool ft_touch_f24_ok(const struct ft_touch *t, int target) {
    if (t->on != target) return true;
    for (unsigned i = 0; i < t->n; ++i)
        if (t->down[i].routed) return false;
    return true;
}

// The touch holds `code` (a touch modifier) on `target`, whether its press reached the target or a 3D
// mouse's carry took it as its mode (vr.cpp's CtrlOn, AltOn, ModsOn read this: ft_screens_touch_holds).
static inline bool ft_touch_holding(const struct ft_touch *t, int target, uint32_t code) {
    if (t->on != target || target == FT_TOUCH_NONE) return false;
    for (unsigned i = 0; i < t->n; ++i)
        if (t->down[i].code == code) return true;
    return false;
}

// Nothing touched in force and nothing down: a step has nothing to do but keep it so (no beam, nothing
// armed), so ft-screens does that once as the touch goes idle, not every tick (compositor.c's touch_step).
static inline bool ft_touch_idle(const struct ft_touch *t) { return !(t->touched & ~t->spent) && !t->n; }

struct ft_touch_key {
    uint32_t code;
    int value;    // 1 down, 0 up
    int target;   // where it goes
    bool routed;  // a release: its press reached the target (a press: true until ft_touch_routed says)
    unsigned alone;   // a press: which of what's down were alone before it (bit i: ft_touch_mods[i]'s), for
                      // ft_touch_refused to give back if its target turns it away (it came after nothing)
};
struct ft_touch_step {
    unsigned n;
    struct ft_touch_key key[2 * FT_TOUCH_MODS + 2];   // the releases, a lone Alt's F24, the presses
};

static inline void ft_touch_key_add(struct ft_touch_step *s, uint32_t code, int value, int target, bool routed) {
    struct ft_touch_key *k = &s->key[s->n++];
    k->code = code, k->value = value, k->target = target, k->routed = routed, k->alone = 0;
}

// Which of what's down are alone now, one bit each by its place in ft_touch_mods (ft_touch_key's alone).
static inline unsigned ft_touch_alone_mask(const struct ft_touch *t) {
    unsigned m = 0;
    for (unsigned i = 0; i < t->n; ++i)
        for (unsigned j = 0; j < FT_TOUCH_MODS; ++j)
            if (t->down[i].alone && ft_touch_mods[j].code == t->down[i].code) m |= 1u << j;
    return m;
}

// The touch set in force: a spent button holds nothing, tints nothing and arms nothing.
static inline unsigned ft_touch_set(const struct ft_touch *t) { return t->touched & ~t->spent; }

// What the touch set wants now: the keys ft_touch_apply brings down, the beam, and move-all.
static inline struct ft_touch_decision ft_touch_now(const struct ft_touch *t, const struct ft_touch_view *v) {
    return ft_touch_decide(ft_touch_set(t), v);
}

// Key i of what's down comes up, on the target it went down on, into step s. A lone Alt's F24 first: alone
// since it went down, alone now, and nothing else held there (`others`: another source, a keyboard or a
// mapped button, holds a modifier there: ft_holds_other_mods), it would be a tap there, and an app would
// open its menu bar. Not if its press never reached the target (a 3D mouse's carry took it): there's no Alt
// there to be a tap. The one rule for every way the touch's keys come up: the touch's own (ft_touch_apply)
// and ft-screens letting go of every key (ft_touch_letgo_keys).
static inline void ft_touch_up(struct ft_touch *t, struct ft_touch_step *s, unsigned i, bool others) {
    if (t->down[i].code == KEY_LEFTALT && t->down[i].alone && t->down[i].routed && t->n == 1 && !others) {
        ft_touch_key_add(s, KEY_F24, 1, t->on, true);
        ft_touch_key_add(s, KEY_F24, 0, t->on, true);
    }
    ft_touch_key_add(s, t->down[i].code, 0, t->on, t->down[i].routed);
    for (unsigned j = i + 1; j < t->n; ++j) t->down[j - 1] = t->down[j];
    if (!--t->n) t->on = FT_TOUCH_NONE;
}

// The keys that bring what's down in line with decision `d` (ft_touch_now, this tick's), in order.
// `others`: as ft_touch_up's.
static inline struct ft_touch_step ft_touch_apply(struct ft_touch *t, const struct ft_touch_decision *dp, bool others) {
    struct ft_touch_step s;
    memset(&s, 0, sizeof s);
    const struct ft_touch_decision d = *dp;
    const bool moved = t->n && t->on != d.target;
    for (unsigned i = t->n; i-- > 0;) {
        bool wanted = false;
        for (unsigned j = 0; j < d.n; ++j) wanted |= d.hold[j] == t->down[i].code;
        if (!wanted || moved) ft_touch_up(t, &s, i, others);
    }
    for (unsigned j = 0; j < d.n; ++j) {
        bool there = false;
        for (unsigned i = 0; i < t->n; ++i) there |= t->down[i].code == d.hold[j];
        if (there) continue;
        if (!t->n) t->on = d.target;
        const unsigned alone = ft_touch_alone_mask(t);
        ft_touch_not_alone(t);   // (a chord: what went down first isn't alone)
        t->down[t->n].code = d.hold[j], t->down[t->n].alone = true, t->down[t->n].routed = true, ++t->n;
        ft_touch_key_add(&s, d.hold[j], 1, t->on, true);
        s.key[s.n - 1].alone = alone;
    }
    return s;
}

// ft-screens lets go of every key ("keys release": a relay that started): what the touch has down comes up
// first, on the target it went down on and its own way (ft_touch_up: a lone Alt's F24 first: a bare
// Alt-up there opened an app's menu bar), then it's forgotten, and a button still touched holds
// nothing until it's let go (ft_touch_letgo).
static inline struct ft_touch_step ft_touch_letgo_keys(struct ft_touch *t, bool others) {
    struct ft_touch_step s;
    memset(&s, 0, sizeof s);
    while (t->n) ft_touch_up(t, &s, t->n - 1, others);
    ft_touch_letgo(t);
    return s;
}

// Target `target` is about to let go of every key (the desktop's focused screen closing: compositor.c's
// release_keys): what the touch has down there comes up first, its own way (ft_touch_up: a lone Alt's F24
// first: a bare Alt-up there opened an app's menu bar), and is forgotten. The buttons
// aren't spent: one still touched goes down again with the next step, on a panel that's left.
static inline struct ft_touch_step ft_touch_target_letgo(struct ft_touch *t, int target, bool others) {
    struct ft_touch_step s;
    memset(&s, 0, sizeof s);
    if (t->on == target)
        while (t->n) ft_touch_up(t, &s, t->n - 1, others);
    return s;
}

// ---------------------------------------------------------------- who holds a key, per target

// The sources that can hold a modifier on a target: the relay's keys (a keyboard, a mapped button's
// keys:, Full Keyboard), a touch, and someone of a Together room given that remote display's host
// (compositor.c's peer_key). A key goes down on a target with the first to hold it there and comes up with
// the last; a source's own press or release of it otherwise changes nothing there.
enum { FT_BY_KEYS = 1, FT_BY_TOUCH = 2, FT_BY_PEER = 4 };
#define FT_HOLDS_MAX 32   // the modifiers, and on a remote screen every key held there

// back: a Meta its host's ft-stream holds back until the next key (a Moonlight stream: stream/streamkeys.h's
// Keys, ft_touch_meta_waits): the host hasn't got it, so it's no other modifier there (ft_holds_other_mods)
struct ft_hold { int target; uint32_t code; unsigned by; bool back; };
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
    if (h->n < FT_HOLDS_MAX) h->h[h->n].target = target, h->h[h->n].code = code, h->h[h->n].by = by, h->h[h->n].back = false, ++h->n;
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
static inline bool ft_any_modifier(uint32_t code) {
    static const uint32_t mods[] = {KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTSHIFT, KEY_RIGHTSHIFT,
                                    KEY_LEFTALT,  KEY_RIGHTALT,  KEY_LEFTMETA,  KEY_RIGHTMETA};
    for (unsigned i = 0; i < sizeof mods / sizeof *mods; ++i)
        if (mods[i] == code) return true;
    return false;
}

// A source other than `by` holds a modifier on `target` that its host has (not a Meta its ft-stream holds back).
static inline bool ft_holds_other_mods(const struct ft_holds *h, int target, unsigned by) {
    for (unsigned i = 0; i < h->n; ++i)
        if (h->h[i].target == target && (h->h[i].by & ~by) && ft_any_modifier(h->h[i].code) && !h->h[i].back) return true;
    return false;
}

// One of the two Meta keys.
static inline bool ft_is_meta(uint32_t code) { return code == KEY_LEFTMETA || code == KEY_RIGHTMETA; }

// Remote display `app`'s ft-stream holds a Meta's press back until the next key, and sends it then, or alone
// as a tap with its release (a Moonlight stream: stream/streamkeys.h's Keys), a Frametop windows instance's
// window (window:) too: ft-stream streams it as a display of its own, through the same Keys. A KWin window's,
// a Mac's (ft-appless) and a Together panel's don't.
static inline bool ft_touch_meta_waits(const char *app) {
    return app && *app && strncmp(app, "kwin:", 5) && strncmp(app, "apple:", 6) && strncmp(app, "peer:", 5);
}

// Key `code` went down (value 1) or up on remote display `target` (any source's, taken there), whose ft-stream
// holds Meta back (`waits`: ft_touch_meta_waits): a Meta press the relay's keys hold there is held back (back);
// any other key's press but F24 (a touch's guard goes as it is, the relay's guard drops the held-back Meta: it
// never goes) sends the held-back Meta first. True if it reached the host now: a held-back Meta's press didn't.
static inline bool ft_holds_went(struct ft_holds *h, int target, uint32_t code, int value, bool waits) {
    if (target < 0 || !waits) return true;
    if (ft_is_meta(code)) {
        const int i = ft_holds_find(h, target, code);
        if (value && i >= 0) h->h[i].back = true;
        return !value;
    }
    if (value && code != KEY_F24)
        for (unsigned i = 0; i < h->n; ++i)
            if (h->h[i].target == target) h->h[i].back = false;
    return true;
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

// Remote display `target`'s stream ended (a drop, a restart, its panel gone, so a new display may take
// its index), or a new one there takes input (ft-stream's "input": nothing was sent there before it). Its
// host has nothing down from us: nobody holds anything there (a new display's next keyboard Shift goes
// down), and the touch forgets what it had down there, so its next step presses it again on the new
// connection if it's still wanted (remote.h's ft_screens_remote_reset).
static inline void ft_touch_target_reset(struct ft_touch *t, struct ft_holds *h, int target) {
    ft_holds_drop(h, target);
    ft_touch_forget(t, target);
}

// ---------------------------------------------------------------- the relay's keys among them

// A relay key going to `target` (a remote screen, or the desktop): true if it's sent there. A modifier
// goes down with the first source to hold it there and up with the last (ft_holds), so a keyboard's
// Alt on a target a touch holds Alt on sends nothing. Once the target took it, it's input after the touch
// modifiers down there: their release is no tap (ft_touch_input, ft_touch_relay_key's); one deduplicated
// away, or turned away there, isn't.
static inline bool ft_touch_route_key(struct ft_holds *h, int target, uint32_t code, int value) {
    // (every key on a remote screen, as ft_holds_codes reads them there)
    return !(target >= 0 || ft_any_modifier(code)) ||
           (value ? ft_holds_press(h, target, code, FT_BY_KEYS) : ft_holds_release(h, target, code, FT_BY_KEYS));
}

// Changes h and t: takes a touch's key (a step's) on its way to its target, the holds there (h) and what the
// touch has down (t) changed to suit, and says what it does (ft_touch_send's, below). To a remote display whose stream went (`gone`), nothing: nothing is down there, and what the
// touch's modifiers held there goes with it. Otherwise:
//   go   it's sent there: a touch modifier goes down with the first source to hold it there and up with the
//        last (ft_holds); on the desktop during the 3D mouse's carry (`carry`) its press goes nowhere (a
//        carry's Ctrl and Alt are its mode, which vr.cpp reads from the touch), and so does its release; F24
//        goes as it is;
//   own  before it goes, the wearer's hand takes the target: the desktop for any press, and a remote display's
//        host when someone of a Together room is at it (`peer`), as a keyboard's key there does (compositor.c's
//        own_hand). What they hold there comes up first, so their later release can't let go of the touch's
//        key the host has down with theirs.
struct ft_touch_route { bool go, own; };
static inline struct ft_touch_route ft_touch_route_take(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_key *k,
                                                        bool carry, bool peer, bool gone) {
    struct ft_touch_route r = {true, false};
    if (k->target >= 0 && gone) {
        if (ft_touch_own_mod(k->code)) ft_holds_drop(h, k->target);
        r.go = false;
        return r;
    }
    if (ft_touch_own_mod(k->code)) {
        if (k->value && k->target == FT_TOUCH_DESKTOP && carry) {
            ft_touch_routed(t, k->code, false);
            r.go = false;
        } else if (k->value) {
            r.go = ft_holds_press(h, k->target, k->code, FT_BY_TOUCH);
        } else {
            r.go = k->routed && ft_holds_release(h, k->target, k->code, FT_BY_TOUCH);
        }
    }
    r.own = r.go && k->value && (k->target == FT_TOUCH_DESKTOP || peer);
    return r;
}

// What a remote display's backend gets as typing leaves it (app: its "display:...", "window:...",
// "apple:...", "kwin:..." or "peer:..."), with n touch modifiers held there:
//   FT_BLUR_PLAIN  "blur": every key there comes up. With none held there, or on a Mac (ft-appless),
//                  where a bare Option tap opens nothing; the touch presses its own again.
//   FT_BLUR_KEEP   "blur keep 42 56": every key there comes up but those, and what else a blur does
//                  there happens (a Moonlight stream's clipboard and gamepad pad, ft-stream.cpp; KWin
//                  Window Stream's held mouse buttons, stream/streamkeys.h's Forwarded; a Together
//                  panel's keys, together/local/panelhand.h).
enum ft_blur { FT_BLUR_PLAIN, FT_BLUR_KEEP };
static inline enum ft_blur ft_touch_blur(const char *app, unsigned n) {
    return !n || !strncmp(app, "apple:", 6) ? FT_BLUR_PLAIN : FT_BLUR_KEEP;
}

// Typing leaves remote display `target` (app: its backend's, as above; compositor.c's remote_blur): which
// blur it gets, the touch modifiers it keeps (into keep, FT_HOLDS_MAX of room, *n of them), and the holds and
// the touch after it. KEEP: the relay's keys there come up, and someone of a Together room's (the backend lets
// go of every key but those kept), the touch's stay (they come up only the touch's
// way: the laser leaving, the gate closing, the thumb lifting, with their F24 guard). PLAIN: every key there
// comes up, and the touch forgets its own there, to press them again with its next step.
static inline enum ft_blur ft_touch_blur_at(struct ft_touch *t, struct ft_holds *h, int target, const char *app, uint32_t *keep,
                                            unsigned *n) {
    *n = ft_holds_codes(h, target, FT_BY_TOUCH, keep);
    const enum ft_blur b = ft_touch_blur(app, *n);
    if (b == FT_BLUR_KEEP) {
        ft_holds_drop_by(h, target, FT_BY_KEYS | FT_BY_PEER);
    } else {
        ft_touch_forget(t, target);
        ft_holds_drop(h, target);
        *n = 0;
    }
    return b;
}

// ---------------------------------------------------------------- the relay's keys' touch routing (handle_key)

// The relay's guard F24 (before a bound Meta tap's release, "key 194 1 guard": `guard`) on its way to
// `target`, where typing goes: true if it goes nowhere. Its press goes nowhere where a touch modifier is down
// there (ft_touch_f24_ok: that already keeps the tap from being one, and a terminal would type it), and then
// its release goes nowhere either, wherever typing went meanwhile. A real F24, or a keys: mapping's, goes.
static inline bool ft_touch_guard_drops(struct ft_touch *t, uint32_t code, int value, bool guard, int target) {
    if (!guard || code != KEY_F24) return false;
    if (value) return t->guard_dropped = !ft_touch_f24_ok(t, target);
    const bool dropped = t->guard_dropped;
    t->guard_dropped = false;
    return dropped;
}

// A relay key the desktop has down (`held`: its keyboard state's key_held) is the relay's keys' there, not
// only a touch's: its release goes to the desktop, wherever typing went since (handle_key's desk). One a touch
// alone holds there isn't: the relay's release of it goes where typing goes.
static inline bool ft_touch_desk_has(const struct ft_holds *h, uint32_t code, bool held) {
    return held && (!ft_holds_by(h, FT_TOUCH_DESKTOP, code, FT_BY_TOUCH) || ft_holds_by(h, FT_TOUCH_DESKTOP, code, FT_BY_KEYS));
}

// ---------------------------------------------------------------- what reaches each target (compositor.c's)

// What the keys reach, passed in: compositor.c's sends, or a test's record of what KWin and each host got.
struct ft_touch_io {
    void *ctx;
    void (*desk)(void *ctx, uint32_t code, int value, bool touch);   // KWin (send_key); touch: a touch's key
    // remote display `target`'s host (ft_remote_touch_key for a touch's key, ft_remote_key for the relay's):
    // true if it took it; a press is turned away with its queue full or its stream not taking input yet
    bool (*remote)(void *ctx, int target, uint32_t code, bool down, bool touch);
    void (*own)(void *ctx);                    // the wearer's hand takes the target (own_hand)
    bool (*live)(void *ctx, int target);       // that remote display's stream runs (ft_remote_is)
    bool (*peer)(void *ctx, int target);       // someone of a Together room is at that host (peer_at_host)
    bool (*carry)(void *ctx);                  // the 3D mouse's carry runs (ft_vr_carry_active)
    const char *(*app)(void *ctx, int target); // that remote display's backend (ft_remote_app; NULL: none)
    void (*blur)(void *ctx, int target, const uint32_t *keep, unsigned n);   // typing leaves it (ft_remote_blur)
    // someone of a Together room's key to that remote display's host (ft_remote_peer_key): true if it took it
    bool (*peerkey)(void *ctx, int target, uint32_t code, bool down);
};

// A remote display turned away the touch's press of `k` (its queue full, or its stream not taking input
// yet): the touch doesn't hold it there, so its release goes nowhere, a lone Alt that never went down gets
// no F24 guard, what was down there before it is as alone as it was (nothing came between), and the next
// step presses it again (remote.c's ft_remote_touch_key takes it once there's room). It used to be held all
// the same: the beam showed Alt, the click after went without it, and lifting X sent a lone F24.
static inline void ft_touch_refused(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_key *k) {
    if (!ft_touch_own_mod(k->code)) return;
    ft_holds_release(h, k->target, k->code, FT_BY_TOUCH);
    if (t->on != k->target) return;
    for (unsigned i = 0; i < t->n; ++i) {
        if (t->down[i].code != k->code) continue;
        for (unsigned j = i + 1; j < t->n; ++j) t->down[j - 1] = t->down[j];
        if (!--t->n) t->on = FT_TOUCH_NONE;
        break;
    }
    for (unsigned i = 0; i < t->n; ++i)
        for (unsigned j = 0; j < FT_TOUCH_MODS; ++j)
            if ((k->alone >> j & 1) && ft_touch_mods[j].code == t->down[i].code) t->down[i].alone = true;
}

// A touch's press its target took: what was down there before it isn't alone (a later press of the same step
// may have been turned away and given that back: ft_touch_refused).
static inline void ft_touch_took(struct ft_touch *t, const struct ft_touch_key *k) {
    if (!ft_touch_own_mod(k->code) || t->on != k->target) return;
    for (unsigned i = 0; i < t->n; ++i)
        if (t->down[i].code != k->code) t->down[i].alone = false;
}

// A touch's key (a step's) to its target (compositor.c's touch_step and the rest), as ft_touch_route_take says: the wearer's
// hand first if it says so, then KWin or the remote display's host. True if it went (and was taken).
static inline bool ft_touch_send(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, const struct ft_touch_key *k) {
    const bool remote = k->target >= 0, gone = remote && !io->live(io->ctx, k->target);
    const struct ft_touch_route r =
        ft_touch_route_take(t, h, k, io->carry(io->ctx), remote && !gone && io->peer(io->ctx, k->target), gone);
    if (!r.go) return false;
    if (r.own) io->own(io->ctx);
    if (!remote) return io->desk(io->ctx, k->code, k->value, true), true;
    if (!io->remote(io->ctx, k->target, k->code, k->value != 0, true) && k->value) return ft_touch_refused(t, h, k), false;
    if (k->value) ft_touch_took(t, k), ft_holds_went(h, k->target, k->code, 1, ft_touch_meta_waits(io->app(io->ctx, k->target)));
    return true;
}

static inline void ft_touch_send_step(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, struct ft_touch_step st) {
    for (unsigned i = 0; i < st.n; ++i) ft_touch_send(t, h, io, &st.key[i]);
}

// touch_step's keys: what's down brought in line with decision `d` (ft_touch_now's, this tick's), each sent.
// A modifier its target turned away is pressed again here, each step, until it's taken.
static inline void ft_touch_keys(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io,
                                 const struct ft_touch_decision *d) {
    ft_touch_send_step(t, h, io, ft_touch_apply(t, d, ft_holds_other_mods(h, t->on, FT_BY_TOUCH)));
}

// A click on `target` would go without a modifier the touch wants there (decision `d`): its host turned the
// press away and hasn't taken it again yet (ft_touch_refused). The click goes nowhere then, rather than
// unmodified under a beam that shows the modifier (compositor.c's handle_vr_event, after the step that
// tried it again).
static inline bool ft_touch_short(const struct ft_touch *t, const struct ft_touch_decision *d, int target) {
    if (target < 0 || d->target != target) return false;
    for (unsigned j = 0; j < d->n; ++j)
        if (!ft_touch_holding(t, target, d->hold[j])) return true;
    return false;
}

// Typing leaves remote display `index` (compositor.c's remote_blur): ft_touch_blur_at, then its backend's blur.
static inline void ft_touch_remote_blur(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, int index) {
    uint32_t keep[FT_HOLDS_MAX];
    unsigned n;
    const char *app = io->app(io->ctx, index);
    ft_touch_blur_at(t, h, index, app ? app : "", keep, &n);
    io->blur(io->ctx, index, keep, n);
}

// ft-screens lets go of every key (compositor.c's release_all_keys, "keys release"), in this order: the touch
// modifiers come up first, on the target they went down on, their own way (ft_touch_letgo_keys: a lone Alt's
// F24 first; a bare Alt-up there opened an app's menu), and still touched hold nothing until let go; then
// remote display `typing`, where typing is (-1: none), is blurred, now holding nothing of the touch's; then
// someone of a Together room's keys come up where they're still held (another remote display: clearing their
// hold left their key down on its host with nobody holding it); then nobody holds anything anywhere. (The
// desktop's keys come up after: release_keys.)
static inline bool ft_touch_peer_send(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, int target, uint32_t code,
                                      bool pressed);
static inline void ft_touch_release_all(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, int typing) {
    ft_touch_send_step(t, h, io, ft_touch_letgo_keys(t, ft_holds_other_mods(h, t->on, FT_BY_TOUCH)));
    if (typing >= 0) ft_touch_remote_blur(t, h, io, typing);
    for (unsigned i = h->n; i-- > 0;)   // (a hold let go is swapped for the last, which was seen already)
        if (h->h[i].by & FT_BY_PEER) ft_touch_peer_send(t, h, io, h->h[i].target, h->h[i].code, false);
    ft_holds_clear(h);
}

// The desktop lets go of every key (compositor.c's release_keys: its focused screen closing, or "keys
// release"): the touch's there come up first, their own way (ft_touch_target_letgo), then nobody holds any
// there. Still touched, they go down again with the next step.
static inline void ft_touch_desktop_letgo(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io) {
    ft_touch_send_step(t, h, io, ft_touch_target_letgo(t, FT_TOUCH_DESKTOP, ft_holds_other_mods(h, FT_TOUCH_DESKTOP, FT_BY_TOUCH)));
    ft_holds_drop(h, FT_TOUCH_DESKTOP);
}

// A relay key to remote display `target` (handle_key's, waiting_keys_go's): sent if ft_touch_route_key says;
// taken there, it's input after the touch modifiers there (a lone Alt's release is no tap then); turned away,
// nobody holds it there. True if taken.
static inline bool ft_touch_relay_send(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, int target, uint32_t code,
                                       int value) {
    if (!ft_touch_route_key(h, target, code, value)) return false;
    if (io->remote(io->ctx, target, code, value != 0, false)) {
        // (a Meta its ft-stream holds back reached nothing there yet: a lone Alt's release there is still a tap)
        if (ft_holds_went(h, target, code, value, ft_touch_meta_waits(io->app(io->ctx, target)))) ft_touch_input(t, target);
        return true;
    }
    if (value) ft_holds_release(h, target, code, FT_BY_KEYS);
    return false;
}

// Someone of a Together room's key to remote display `target` (compositor.c's peer_key): a key goes down there
// with the first source to hold it and up with the last (ft_holds), so their Left Shift pressed and let go
// under the touch's leaves the touch's down on the host (its release used to clear the host's Shift, while the
// touch still counted it held there and let the next click through unmodified), and the touch's let go under
// theirs leaves theirs. Taken there, it's input after the touch modifiers there; turned away, nobody holds it
// there. True if it went (or a source holds it there already, or the release is another's to send).
static inline bool ft_touch_peer_send(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, int target, uint32_t code,
                                      bool pressed) {
    if (pressed ? !ft_holds_press(h, target, code, FT_BY_PEER) : !ft_holds_release(h, target, code, FT_BY_PEER)) return true;
    if (io->peerkey(io->ctx, target, code, pressed)) {
        if (ft_holds_went(h, target, code, pressed, ft_touch_meta_waits(io->app(io->ctx, target)))) ft_touch_input(t, target);
        return true;
    }
    if (pressed) ft_holds_release(h, target, code, FT_BY_PEER);
    return false;
}

// Where handle_key's relay key went, past its own checks (Steam's PIN lock, a held modifier, a carry's or a
// gamescope app's key, a mouse button):
//   FT_RELAY_GUARD     the relay's guard F24 where a touch modifier is down: nowhere (ft_touch_guard_drops)
//   FT_RELAY_FRUNNER   Frunner's search has the typing: the caller sends it there
//   FT_RELAY_REMOTE    remote display at->remote (taken or not: ft_touch_relay_send)
//   FT_RELAY_NO_FOCUS, FT_RELAY_STEAM  no desktop surface has focus, or typing goes to Steam: nowhere
//   FT_RELAY_HELD      a touch holds it on the desktop already: nothing to send
//   FT_RELAY_DESKTOP   KWin
enum ft_relay_to { FT_RELAY_GUARD, FT_RELAY_FRUNNER, FT_RELAY_REMOTE, FT_RELAY_NO_FOCUS, FT_RELAY_STEAM, FT_RELAY_HELD, FT_RELAY_DESKTOP };
struct ft_relay_at {
    int remote;     // the remote display typing goes to, its stream running (-1: none, or the key is the desktop's)
    bool guard;     // the relay's guard F24 ("key 194 1 guard")
    bool held;      // the desktop's keyboard has it down (key_held)
    bool frunner;   // Frunner's search is open
    bool focus;     // a desktop surface has keyboard focus
    bool desktop;   // typing goes to the desktop (keys_desktop), not Steam
};
// Frunner, else the remote display, else the desktop, but the release of a key the desktop has down for
// the relay's keys, which goes there wherever typing went since (ft_touch_desk_has). A modifier stays down on
// a target while any source holds it there: a touch's and a keyboard's Shift are one key (ft_holds).
static inline enum ft_relay_to ft_touch_relay_key(struct ft_touch *t, struct ft_holds *h, const struct ft_touch_io *io, uint32_t code,
                                                  int value, const struct ft_relay_at *at) {
    if (ft_touch_guard_drops(t, code, value, at->guard, at->remote >= 0 ? at->remote : FT_TOUCH_DESKTOP)) return FT_RELAY_GUARD;
    const bool desk = ft_touch_desk_has(h, code, at->held);
    if (at->frunner && (value || !desk)) return FT_RELAY_FRUNNER;
    if (at->remote >= 0 && (value || !desk)) {
        if (value && io->peer(io->ctx, at->remote)) io->own(io->ctx);
        ft_touch_relay_send(t, h, io, at->remote, code, value);
        return FT_RELAY_REMOTE;
    }
    if (value || !desk) {
        if (!at->focus) return FT_RELAY_NO_FOCUS;
        if (!at->desktop) return FT_RELAY_STEAM;
    }
    if (!ft_touch_route_key(h, FT_TOUCH_DESKTOP, code, value)) return FT_RELAY_HELD;
    if (value) io->own(io->ctx);
    io->desk(io->ctx, code, value, false);
    ft_touch_input(t, FT_TOUCH_DESKTOP);
    return FT_RELAY_DESKTOP;
}

// Which panel a hand's laser is on, by the overlay it went onto last (the panel's content or one of its
// popups; OpenVR's handle, 0 none). A leave lets go only of the overlay it's from: from a popup back onto
// its window, the window's enter (polled first) comes before the popup's leave, and the leave said the
// laser left the panel, which let go of the touch's modifier there and pressed it again (vr.cpp's
// g_rightAim, g_handAim).
struct ft_touch_aim {
    int panel;          // -1: none
    uint64_t overlay;
};
static inline void ft_touch_aim_init(struct ft_touch_aim *a) { a->panel = -1, a->overlay = 0; }
// An enter or a move on `overlay`, one of panel `panel`'s.
static inline void ft_touch_aim_on(struct ft_touch_aim *a, int panel, uint64_t overlay) { a->panel = panel, a->overlay = overlay; }
// A leave from `overlay`.
static inline void ft_touch_aim_leave(struct ft_touch_aim *a, uint64_t overlay) {
    if (a->panel >= 0 && a->overlay == overlay) ft_touch_aim_init(a);
}
// A hand's laser mouse went off with no leave from the panel (its grip turns SteamVR's laser off, story 30;
// OpenVR says nothing of a hand's laser mouse being on): SteamVR sends a move from that laser while it's on an
// overlay and moves a pixel (about 0.02 degrees at 2 m), so a controller that turned FT_TOUCH_AIM_TURN_DEG or
// moved FT_TOUCH_AIM_MOVE_M since its last event there (`turned`, `moved`), with nothing from it for
// `quiet_ms` of FT_TOUCH_AIM_QUIET_MS or more, has no laser there: its aim goes (vr.cpp's AimLaserOff), and
// with the right's the touch's modifier and the beam. A press it holds (a drag) keeps it (`held`). A controller
// held still keeps its aim until it moves.
#define FT_TOUCH_AIM_QUIET_MS 250
#define FT_TOUCH_AIM_TURN_DEG 2.0
#define FT_TOUCH_AIM_MOVE_M 0.03
static inline bool ft_touch_aim_gone(uint32_t quiet_ms, double turned, double moved, bool held) {
    return !held && quiet_ms >= FT_TOUCH_AIM_QUIET_MS && (turned >= FT_TOUCH_AIM_TURN_DEG || moved >= FT_TOUCH_AIM_MOVE_M);
}
// Whether controller `dev` holds something (ft_touch_aim_gone's `held`): it's one of the n `holders`, the devices
// of the laser's press, each panel's drag or carry, each bar's waiting press, and Move All Windows' held panel
// (`none`, OpenVR's k_unTrackedDeviceIndexInvalid, for one that's off). Y's move-all uses its press up with no
// laser press, and its panel follows the laser, so SteamVR may send no move: counting the press alone cleared
// the aim mid-carry.
static inline bool ft_touch_aim_held(uint32_t dev, const uint32_t *holders, int n, uint32_t none) {
    if (dev == none) return false;
    for (int i = 0; i < n; ++i)
        if (holders[i] == dev) return true;
    return false;
}

// Whether a leave by device `dev` is the leave of the aim device `mine` set (the hand's own controller): that
// device's, or one from no device at all (`none`: OpenVR's k_unTrackedDeviceIndexInvalid). Never the headset's,
// another controller's or the 3D mouse's: the headset's leave from a panel used to clear both hands' aim.
static inline bool ft_touch_aim_leaves(uint32_t dev, uint32_t mine, uint32_t none) { return dev == none || dev == mine; }
// The panel the laser is on, if the overlay it went onto is still one of that panel's: its content
// (`content`) or one of its n popups now (-1: none). A floating window that takes away a popup reaching past
// its edge sends no leave: the laser on it is on nothing then, not on the window.
static inline int ft_touch_aim_still(const struct ft_touch_aim *a, uint64_t content, const uint64_t *popups, unsigned n) {
    if (a->panel < 0 || !a->overlay) return -1;
    if (a->overlay == content) return a->panel;
    for (unsigned i = 0; i < n; ++i)
        if (popups[i] == a->overlay) return a->panel;
    return -1;
}

// ---------------------------------------------------------------- a poll's laser events, in order

// Each overlay has its own event queue (a panel's content, each of its popups), and ft-screens drains them one
// after another. Events of one laser on two of them then came out of order: a press on a popup and its
// release over the window, both before the next poll, came release first (the window's queue drains first),
// so move-all's claim (ft_touch_press, ft_touch_release) let the release through to the app and then started
// a carry from the press with the trigger already up; and the laser going from a popup back onto its window
// had the popup's older move after the window's enter, so the aim went back to the popup and its leave
// cleared it (Shift came up on that panel). So a poll's events, drained from every panel's overlays, go in the
// order they happened before anything decides on them (vr.cpp's ft_vr_poll): by when each happened (its
// event time: when it was drained, on one monotonic clock, less OpenVR's eventAgeSeconds then), never
// reordered within one overlay's queue (its own order is SteamVR's), and in drain order where times tie. Not by
// age alone: the queues drain at different moments, so a window's press at 7 ms drained at 10 ms (3 ms old)
// and its popup's release at 9 ms drained at 15 ms (6 ms old) went release first.
struct ft_laser_event {
    double at;        // when it happened, in seconds on the drain's clock (ft_laser_at)
    float age;        // its age when drained (eventAgeSeconds)
    unsigned queue;   // the overlay it came from (one number per overlay this poll)
};
// An event drained at `drained` seconds (a monotonic clock), `age` seconds old then.
static inline struct ft_laser_event ft_laser_at(double drained, float age, unsigned queue) {
    const struct ft_laser_event e = {drained - age, age, queue};
    return e;
}
// order: n places, filled with the indices of e (the drain, each overlay's events together, in its order) in
// the order they happened. An insertion sort that never moves an event past an earlier one, nor past its own
// overlay's (a poll's handful).
static inline void ft_laser_order(const struct ft_laser_event *e, unsigned *order, unsigned n) {
    for (unsigned i = 0; i < n; ++i) {
        unsigned j = i;
        while (j > 0 && e[order[j - 1]].queue != e[i].queue && e[order[j - 1]].at > e[i].at) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = i;
    }
}
// Every event's age in a poll is 0 while two or more overlays had events: SteamVR may have stopped saying
// ages (an update), and the order falls back to the drain's, overlay by overlay (vr.cpp logs it once).
static inline bool ft_laser_ages_flat(const struct ft_laser_event *e, unsigned n) {
    bool two = false;
    for (unsigned i = 0; i < n; ++i) {
        if (e[i].age != 0) return false;
        two |= e[i].queue != e[0].queue;
    }
    return two;
}

// Which hand's controller each OpenVR device is (vr.cpp's HandOf: FT_HAND_RIGHT, FT_HAND_LEFT, -1 neither).
// SteamVR is asked at most once a second a device (a role can move: a controller switched off, the 3D mouse
// taking a hand's role), and again at once after it says a role changed (ft_hand_roles_changed, on its
// TrackedDeviceRoleChanged): after a swap, a second of laser events was filed under the old hand, and the
// touch modifiers followed the other laser.
#define FT_HAND_DEVICES 64   // (OpenVR's k_unMaxTrackedDeviceCount)
struct ft_hand_roles {
    int hand[FT_HAND_DEVICES];
    int64_t at_ms[FT_HAND_DEVICES];
    bool known[FT_HAND_DEVICES];
};
// Device d's hand at now_ms; `ask` asks SteamVR.
static inline int ft_hand_of(struct ft_hand_roles *r, unsigned d, int64_t now_ms, int (*ask)(unsigned)) {
    if (d >= FT_HAND_DEVICES) return -1;
    if (!r->known[d] || now_ms - r->at_ms[d] > 1000) r->hand[d] = ask(d), r->at_ms[d] = now_ms, r->known[d] = true;
    return r->hand[d];
}
static inline void ft_hand_roles_changed(struct ft_hand_roles *r) { memset(r->known, 0, sizeof r->known); }

// What the right laser's event is to the touch modifiers. A click or a scroll has them where the laser
// is first (FT_TOUCH_SYNC); the laser's own moves (onto a panel, off it, onto its popup) wait for the end
// of the poll (touch_step each tick), so a leave and an enter queued together don't let go and press again.
enum ft_touch_in { FT_TOUCH_IN_ENTER, FT_TOUCH_IN_LEAVE, FT_TOUCH_IN_MOVE, FT_TOUCH_IN_CLICK, FT_TOUCH_IN_SCROLL };
static inline bool ft_touch_sync_first(enum ft_touch_in in) { return in == FT_TOUCH_IN_CLICK || in == FT_TOUCH_IN_SCROLL; }
#endif
