// The touch modifiers' decision (screens/touchmods.h): where they may go, what a touch set holds there,
// the keys it takes to get there (a lone Alt's F24 included), that each comes up on the target it went
// down on, and that a key stays down on a target while any source (a keyboard, a mapped button, a
// touch) holds it there.
#include <assert.h>
#include <string.h>
#include "../touchmods.h"
#include "../waiting-keys.h"

static struct ft_touch_view on(int target) {
    struct ft_touch_view v = {.panel = -1};
    if (target == FT_TOUCH_DESKTOP) v.panel = 2;
    else if (target >= 0) v.panel = target, v.remote = true;
    return v;
}

// One step's keys, as (code, value, target) triples, compared with the expected ones.
static bool keys(struct ft_touch_step s, unsigned n, const int *want) {
    if (s.n != n) return false;
    for (unsigned i = 0; i < n; ++i)
        if ((int)s.key[i].code != want[3 * i] || s.key[i].value != want[3 * i + 1] || s.key[i].target != want[3 * i + 2])
            return false;
    return true;
}
// What reaches the targets of a step's keys, as compositor.c's touch_send sends them (ft_touch_route_of: the
// holds, the 3D mouse's carry, a stream gone): (code, value, target) triples, in order.
struct wire {
    unsigned n;
    int k[3 * 32];
};
static void deliver(struct wire *w, struct ft_touch *t, struct ft_holds *h, struct ft_touch_step s, bool carry, bool gone) {
    for (unsigned i = 0; i < s.n; ++i) {
        if (!ft_touch_route_of(t, h, &s.key[i], carry, false, gone).go) continue;
        w->k[3 * w->n] = (int)s.key[i].code, w->k[3 * w->n + 1] = s.key[i].value, w->k[3 * w->n + 2] = s.key[i].target;
        ++w->n;
    }
}
// A relay key on its way to `target`, as compositor.c's handle_key sends it (`guard`: the relay's F24 guard of a
// bound Meta tap): what reaches the target goes on the wire.
static void relay(struct wire *w, struct ft_touch *t, struct ft_holds *h, uint32_t code, int value, bool guard, int target) {
    if (ft_touch_guard_drops(t, code, value, guard, target) || !ft_touch_route_key(t, h, target, code, value)) return;
    w->k[3 * w->n] = (int)code, w->k[3 * w->n + 1] = value, w->k[3 * w->n + 2] = target;
    ++w->n;
}
// What reached them since the last look is `want` (n triples); the wire is empty after.
static bool sent(struct wire *w, unsigned n, const int *want) {
    const bool same = w->n == n && (!n || !memcmp(w->k, want, sizeof(int) * 3 * n));
    w->n = 0;
    return same;
}
// The beam's colour for a button, from the table (0: none).
static uint32_t beam_colour(unsigned button) {
    for (unsigned i = 0; i < FT_TOUCH_BEAMS; ++i)
        if (ft_touch_beam_colours[i].button == button) return ft_touch_beam_colours[i].rgb;
    return 0;
}
// White-ish (little saturation) or cyan-ish (a hue within 30 degrees of cyan's 180).
static bool white_or_cyan(uint32_t rgb) {
    const double r = (rgb >> 16 & 255) / 255.0, g = (rgb >> 8 & 255) / 255.0, b = (rgb & 255) / 255.0;
    const double hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (hi <= 0 || (hi - lo) / hi < 0.5) return true;
    double hue = hi == r ? 60 * (g - b) / (hi - lo) : hi == g ? 120 + 60 * (b - r) / (hi - lo) : 240 + 60 * (r - g) / (hi - lo);
    if (hue < 0) hue += 360;
    return hue > 150 && hue < 210;
}
#define YELLOW 0xFFE01Au
#define GREEN 0x2EE04Bu
#define ORANGE 0xFF8214u
#define FUCHSIA 0xFF28C8u
// SteamVR's roles for ft_hand_of: device g_right is the right hand's controller, the other of 3 and 4 the left's.
static unsigned g_right = 3, g_asked;
static int role(unsigned d) {
    ++g_asked;
    return d == g_right ? FT_HAND_RIGHT : d == 3 || d == 4 ? FT_HAND_LEFT : -1;
}
#define D FT_TOUCH_DESKTOP
#define SH KEY_LEFTSHIFT
#define CT KEY_LEFTCTRL
#define AL KEY_LEFTALT
#define F24 KEY_F24
#define META KEY_LEFTMETA

int main(void) {
    // The target: the right laser's panel, if it's ours and shows, with no PIN lock, nothing paused, no
    // gamepad mode and no VR game.
    struct ft_touch_view v = {.panel = 3};
    assert(ft_touch_target(&v) == FT_TOUCH_DESKTOP);
    v.remote = true, v.panel = 101;
    assert(ft_touch_target(&v) == 101);
    v.remote = false, v.panel = -1;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // off our panels (Steam's, a bar, nothing)
    v.panel = 0;
    v.paused = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);
    v.paused = false, v.locked = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // Steam's PIN lock
    v.locked = false, v.gamepad = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // the thumbs rest on the face buttons to play
    v.gamepad = false, v.game = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // a VR game runs, unpaused (pause_auto off): ours too, not only the relay's
    v.game = false;

    // The relay's guard F24 says so ("key 194 1 guard"): only that one may be dropped, not a real F24.
    assert(ft_key_to_word("guard") == FT_KEY_GUARD && ft_key_to_word("") == FT_KEY_TYPING);

    // A laser action on a panel (Alt+click carrying a window, a carry's modes) counts the touch's
    // modifiers only on the touch's own target: never on a gamescope app's panel, the desktop's for any
    // desktop screen, a remote display's for that one alone.
    assert(ft_touch_on_panel(FT_TOUCH_DESKTOP, 3, false, false, false) && !ft_touch_on_panel(FT_TOUCH_DESKTOP, 3, false, true, false));
    assert(!ft_touch_on_panel(FT_TOUCH_DESKTOP, 101, true, false, false) && ft_touch_on_panel(101, 101, true, false, false));
    assert(!ft_touch_on_panel(101, 102, true, false, false) && !ft_touch_on_panel(101, 3, false, false, false));
    assert(!ft_touch_on_panel(FT_TOUCH_NONE, 3, false, false, false));
    // Steam's tile is no target either, as the gate's ft_vr_right_laser_panel says
    assert(!ft_touch_on_panel(FT_TOUCH_DESKTOP, 3, false, false, true));
    assert(ft_touch_panel_target(3, false, false, true) == FT_TOUCH_NONE && ft_touch_panel_target(3, false, false, false) == D);

    // The relay's touch set ("touch a x"): the face buttons named, nothing else.
    assert(ft_touch_buttons("") == 0 && ft_touch_buttons("a x") == (FT_TOUCH_A | FT_TOUCH_X));
    assert(ft_touch_buttons("y b") == (FT_TOUCH_Y | FT_TOUCH_B) && ft_touch_buttons("a ab q x") == (FT_TOUCH_A | FT_TOUCH_X));

    // What a touch set holds: A Shift, B Ctrl, X Alt, in that order; Y nothing; nothing off our panels.
    v = on(D);
    struct ft_touch_decision d = ft_touch_decide(FT_TOUCH_X | FT_TOUCH_A, &v);
    assert(d.target == D && d.n == 2 && d.hold[0] == SH && d.hold[1] == AL);
    d = ft_touch_decide(FT_TOUCH_A | FT_TOUCH_B | FT_TOUCH_X | FT_TOUCH_Y, &v);
    assert(d.n == 3 && d.hold[0] == SH && d.hold[1] == CT && d.hold[2] == AL);
    assert(ft_touch_decide(FT_TOUCH_Y, &v).n == 0);
    v = on(FT_TOUCH_NONE);
    d = ft_touch_decide(FT_TOUCH_A | FT_TOUCH_B, &v);
    assert(d.target == FT_TOUCH_NONE && d.n == 0);
    assert(ft_touch_own_mod(SH) && ft_touch_own_mod(CT) && ft_touch_own_mod(AL));
    assert(!ft_touch_own_mod(F24) && !ft_touch_own_mod(KEY_LEFTMETA) && !ft_touch_own_mod(KEY_RIGHTALT));  // (AltGr)

    // The tinted beam's colours (#28): Shift yellow, Ctrl green, Alt orange, each alone; a chord's in one
    // order along the beam from the controller (Shift, Ctrl, Alt), however it was touched; none with the
    // gate shut, nothing touched, or a spent button; Y's move-all fuchsia, last along it (#29).
    v = on(D);
    d = ft_touch_decide(FT_TOUCH_A, &v);
    assert(d.beams == 1 && d.beam[0] == YELLOW);
    d = ft_touch_decide(FT_TOUCH_B, &v);
    assert(d.beams == 1 && d.beam[0] == GREEN);
    d = ft_touch_decide(FT_TOUCH_X, &v);
    assert(d.beams == 1 && d.beam[0] == ORANGE);
    d = ft_touch_decide(FT_TOUCH_X | FT_TOUCH_A, &v);
    assert(d.beams == 2 && d.beam[0] == YELLOW && d.beam[1] == ORANGE);
    d = ft_touch_decide(FT_TOUCH_B | FT_TOUCH_X, &v);
    assert(d.beams == 2 && d.beam[0] == GREEN && d.beam[1] == ORANGE);
    d = ft_touch_decide(FT_TOUCH_X | FT_TOUCH_B | FT_TOUCH_A, &v);
    assert(d.beams == 3 && d.beam[0] == YELLOW && d.beam[1] == GREEN && d.beam[2] == ORANGE);
    assert(ft_touch_decide(0, &v).beams == 0);
    d = ft_touch_decide(FT_TOUCH_Y, &v);
    assert(d.beams == 1 && d.beam[0] == FUCHSIA);
    d = ft_touch_decide(FT_TOUCH_A | FT_TOUCH_Y, &v);
    assert(d.beams == 2 && d.beam[0] == YELLOW && d.beam[1] == FUCHSIA);
    assert(beam_colour(FT_TOUCH_Y) == FUCHSIA);   // (carry-all's border: vrbeam.cpp checks it against softglow.h)
    {   // on a remote display's stream too; with the gate shut, none
        struct ft_touch_view g = on(101);
        assert(ft_touch_decide(FT_TOUCH_B, &g).beams == 1);
        const struct ft_touch_view shut[] = {
            {.panel = -1},                   // off our panels that show (Steam's, a bar, nothing, a hidden one)
            {.panel = 2, .locked = true},    // Steam's PIN lock
            {.panel = 2, .paused = true},    // paused for a VR game
            {.panel = 2, .gamepad = true},   // gamepad mode
            {.panel = 2, .game = true},      // a VR game runs
        };
        for (unsigned i = 0; i < sizeof shut / sizeof *shut; ++i)
            assert(ft_touch_decide(FT_TOUCH_A | FT_TOUCH_B | FT_TOUCH_X, &shut[i]).beams == 0);
        // what the touch set wants now: a button touched through a "keys release" tints nothing until let go
        struct ft_touch u;
        ft_touch_init(&u);
        ft_touch_heard(&u, FT_TOUCH_A | FT_TOUCH_X);
        assert(ft_touch_now(&u, &v).beams == 2);
        ft_touch_letgo(&u);
        assert(ft_touch_now(&u, &v).beams == 0);
        ft_touch_heard(&u, FT_TOUCH_A | FT_TOUCH_X | FT_TOUCH_B);
        d = ft_touch_now(&u, &v);
        assert(d.beams == 1 && d.beam[0] == GREEN);
    }
    // never white (the resize edges) nor cyan (the snap and swap glow, the carried panel's aqua), and each
    // its own
    for (unsigned i = 0; i < FT_TOUCH_BEAMS; ++i) {
        const uint32_t c = ft_touch_beam_colours[i].rgb;
        assert(!white_or_cyan(c));
        for (unsigned j = 0; j < i; ++j) assert(ft_touch_beam_colours[j].rgb != c);
    }
    assert(white_or_cyan(0xFFFFFFu) && white_or_cyan(0x28E4F0u) && white_or_cyan(0x96ECF6u) && white_or_cyan(0xE0E0E0u));

    // The keys it takes (ft_touch_update): held on the laser's panel, up on the panel they went down on.
    struct ft_touch t;
    ft_touch_init(&t);
    v = on(D);
    assert(ft_touch_update(&t, &v, false).n == 0);
    ft_touch_heard(&t, FT_TOUCH_A);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 1, D}));
    assert(ft_touch_update(&t, &v, false).n == 0);  // nothing changed: nothing
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 0, D}));  // a Shift tap: no F24
    // a chord, and its let-go
    ft_touch_heard(&t, FT_TOUCH_A | FT_TOUCH_B);
    assert(keys(ft_touch_update(&t, &v, false), 2, (int[]){SH, 1, D, CT, 1, D}));
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 2, (int[]){CT, 0, D, SH, 0, D}));
    // a lone Alt: F24 before its release, where it is
    ft_touch_heard(&t, FT_TOUCH_X);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 1, D}));
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 3, (int[]){F24, 1, D, F24, 0, D, AL, 0, D}));
    // ...not with a key, click or scroll after it that reached its target (Alt+click)
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    ft_touch_input(&t, D);
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 0, D}));
    // ...but input that went elsewhere (typing on a PC) leaves it a tap where it is
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    ft_touch_input(&t, 101);
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 3, (int[]){F24, 1, D, F24, 0, D, AL, 0, D}));
    // ...nor with another modifier held there, by a keyboard (bug: Shift+F24 types in a terminal)
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, true), 1, (int[]){AL, 0, D}));
    // ...nor released with Shift still touched; but alone again after Shift goes, it is a tap
    ft_touch_heard(&t, FT_TOUCH_A | FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    ft_touch_heard(&t, FT_TOUCH_A);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 0, D}));
    ft_touch_heard(&t, 0);
    ft_touch_update(&t, &v, false);
    ft_touch_heard(&t, FT_TOUCH_A | FT_TOUCH_X);
    ft_touch_update(&t, &v, false);  // Shift, then Alt: Alt went down last, so it's alone since
    ft_touch_heard(&t, FT_TOUCH_X);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 0, D}));
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 3, (int[]){F24, 1, D, F24, 0, D, AL, 0, D}));
    // Y holds nothing
    ft_touch_heard(&t, FT_TOUCH_Y);
    assert(ft_touch_update(&t, &v, false).n == 0);
    ft_touch_heard(&t, 0);

    // The gate and the target: off our panels nothing; onto one, down there; to another, up on the
    // first and down on the second; paused, up.
    ft_touch_heard(&t, FT_TOUCH_A);
    v = on(FT_TOUCH_NONE);
    assert(ft_touch_update(&t, &v, false).n == 0);
    v = on(D);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 1, D}));
    v = on(101);
    assert(keys(ft_touch_update(&t, &v, false), 2, (int[]){SH, 0, D, SH, 1, 101}));
    v = on(102);
    assert(keys(ft_touch_update(&t, &v, false), 2, (int[]){SH, 0, 101, SH, 1, 102}));
    v.paused = true;
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 0, 102}));
    v.paused = false;
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 1, 102}));
    ft_touch_heard(&t, 0);
    ft_touch_update(&t, &v, false);
    // a lone Alt moved: F24 where it was, then up there, then down on the new one
    v = on(D);
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    v = on(101);
    assert(keys(ft_touch_update(&t, &v, false), 4, (int[]){F24, 1, D, F24, 0, D, AL, 0, D, AL, 1, 101}));

    // a remote screen's blur let go of every key there: they go down again, nothing more
    ft_touch_forget(&t, 102);   // (not where they are: nothing)
    assert(ft_touch_update(&t, &v, false).n == 0);
    ft_touch_forget(&t, 101);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 1, 101}));

    // "keys release" let go of them (ft-screens did): what's still touched holds nothing until let go
    ft_touch_letgo(&t);
    assert(ft_touch_update(&t, &v, false).n == 0);
    ft_touch_heard(&t, FT_TOUCH_X | FT_TOUCH_A);  // (A touched since: it holds; X doesn't)
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){SH, 1, 101}));
    ft_touch_heard(&t, FT_TOUCH_A);
    ft_touch_heard(&t, FT_TOUCH_A | FT_TOUCH_X);  // X let go and touched again: it holds again
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 1, 101}));
    ft_touch_heard(&t, 0);
    ft_touch_update(&t, &v, false);

    // A release carries whether its press reached the target's holds (bug: a press a 3D mouse's carry
    // kept from the desktop never went down there, so its release mustn't come up there either).
    v = on(D);
    ft_touch_heard(&t, FT_TOUCH_B);
    struct ft_touch_step s = ft_touch_update(&t, &v, false);
    assert(s.n == 1 && s.key[0].routed);  // (routed until the caller says otherwise)
    ft_touch_routed(&t, CT, false);
    ft_touch_heard(&t, 0);
    s = ft_touch_update(&t, &v, false);
    assert(s.n == 1 && s.key[0].code == CT && s.key[0].value == 0 && !s.key[0].routed);
    ft_touch_heard(&t, FT_TOUCH_B);
    ft_touch_update(&t, &v, false);
    ft_touch_heard(&t, 0);
    s = ft_touch_update(&t, &v, false);
    assert(s.n == 1 && s.key[0].routed);  // a new press is routed again
    // X touched and lifted during a 3D mouse's carry: the carry took Alt as its
    // mode, so no Alt went down in the app, and no F24 guard goes there either, only Alt's (unrouted) release
    ft_touch_heard(&t, FT_TOUCH_X);
    s = ft_touch_update(&t, &v, false);
    assert(keys(s, 1, (int[]){AL, 1, D}));
    ft_touch_routed(&t, AL, false);
    assert(ft_touch_holding(&t, D, AL) && !ft_touch_holding(&t, 101, AL));   // (the carry still reads it: CtrlOn, AltOn)
    ft_touch_heard(&t, 0);
    s = ft_touch_update(&t, &v, false);
    assert(keys(s, 1, (int[]){AL, 0, D}) && !s.key[0].routed);
    assert(!ft_touch_holding(&t, D, AL) && ft_touch_idle(&t));

    // What vr.cpp reads of the touch's holds (ft_screens_touch_holds), and when there's nothing to step.
    ft_touch_heard(&t, FT_TOUCH_A | FT_TOUCH_B);
    assert(!ft_touch_idle(&t));   // (touched: not idle before its keys go down either)
    ft_touch_update(&t, &v, false);
    assert(ft_touch_holding(&t, D, SH) && ft_touch_holding(&t, D, CT) && !ft_touch_holding(&t, D, AL));
    assert(!ft_touch_holding(&t, FT_TOUCH_NONE, SH));
    ft_touch_heard(&t, 0);
    assert(!ft_touch_idle(&t));   // (let go, its keys still down: one more step)
    ft_touch_update(&t, &v, false);
    assert(ft_touch_idle(&t));
    ft_touch_heard(&t, FT_TOUCH_A);
    ft_touch_letgo(&t);
    assert(ft_touch_idle(&t));    // (touched through a "keys release": spent, nothing in force)
    ft_touch_heard(&t, 0);

    // A remote display's stream drops, restarts, or a new display takes its
    // index. (a) what the keys held there is forgotten: a new display's keyboard Shift goes down; (b) the
    // touch forgets its Shift there, and its next step presses it again on the new connection.
    {
        struct ft_holds g = {0};
        struct ft_touch u;
        ft_touch_init(&u);
        const struct ft_touch_view r = on(101);
        assert(ft_touch_route_key(&u, &g, 101, SH, 1));   // a keyboard's Shift down on 101, its release lost with the stream
        ft_touch_target_reset(&u, &g, 101);
        assert(ft_touch_route_key(&u, &g, 101, SH, 1));   // (without the reset: swallowed, "already down")
        assert(ft_touch_route_key(&u, &g, 101, SH, 0));
        ft_touch_heard(&u, FT_TOUCH_A);
        assert(keys(ft_touch_update(&u, &r, false), 1, (int[]){SH, 1, 101}));
        ft_holds_press(&g, 101, SH, FT_BY_TOUCH);
        ft_touch_target_reset(&u, &g, 102);   // (another display's: nothing here)
        assert(ft_touch_update(&u, &r, false).n == 0 && ft_holds_by(&g, 101, SH, FT_BY_TOUCH));
        ft_touch_target_reset(&u, &g, 101);   // the new ft-stream there is live
        assert(g.n == 0 && u.n == 0 && u.on == FT_TOUCH_NONE);
        assert(keys(ft_touch_update(&u, &r, false), 1, (int[]){SH, 1, 101}));   // (without it: nothing, "already down")
    }

    // The laser from a popup back onto its window, both events in one poll: the
    // window's enter (polled first), then the popup's leave, which lets go only of the popup
    {
        struct ft_touch_aim a;
        ft_touch_aim_init(&a);
        assert(a.panel == -1);
        ft_touch_aim_on(&a, 3, 0x30);        // the window
        ft_touch_aim_leave(&a, 0x30);
        ft_touch_aim_on(&a, 3, 0x31);        // its popup
        ft_touch_aim_on(&a, 3, 0x30);        // back on the window...
        ft_touch_aim_leave(&a, 0x31);        // ...then the popup's leave
        assert(a.panel == 3 && a.overlay == 0x30);   // (by the panel's index alone: -1, and Shift came up)
        ft_touch_aim_leave(&a, 0x30);
        assert(a.panel == -1);
        ft_touch_aim_on(&a, 3, 0x30);        // onto another panel, its leave after the other's enter
        ft_touch_aim_on(&a, 4, 0x40);
        ft_touch_aim_leave(&a, 0x30);
        assert(a.panel == 4);
    }

    // A floating window takes away the popup the laser is on (one that reached past its
    // edge). No leave comes: the laser is on nothing now, not on the window, and the panel isn't the laser's
    {
        struct ft_touch_aim a;
        ft_touch_aim_init(&a);
        const uint64_t popups[] = {0x31, 0x32};
        assert(ft_touch_aim_still(&a, 0x30, popups, 2) == -1);
        ft_touch_aim_on(&a, 3, 0x31);                              // on its popup
        assert(ft_touch_aim_still(&a, 0x30, popups, 2) == 3);
        assert(ft_touch_aim_still(&a, 0x30, popups + 1, 1) == -1);  // the popup went (by the index alone: 3)
        ft_touch_aim_on(&a, 3, 0x30);                              // the window itself
        assert(ft_touch_aim_still(&a, 0x30, NULL, 0) == 3);
    }

    // A touch's press on a PC someone of a Together room is at takes the wearer's hand
    // there first (what they hold there comes up, so their later release can't let go of the touch's key);
    // its release takes nothing, nor does a press where nobody else is. On the desktop every press does, as
    // a key's; during the 3D mouse's carry there it goes nowhere (the carry's mode)
    {
        struct ft_touch u;
        struct ft_holds g = {0};
        ft_touch_init(&u);
        struct ft_touch_key k = {SH, 1, 101, true};
        struct ft_touch_route rt = ft_touch_route_of(&u, &g, &k, false, true, false);
        assert(rt.go && rt.own);
        k.value = 0;
        rt = ft_touch_route_of(&u, &g, &k, false, true, false);
        assert(rt.go && !rt.own);
        k = (struct ft_touch_key){SH, 1, 102, true};
        rt = ft_touch_route_of(&u, &g, &k, false, false, false);
        assert(rt.go && !rt.own);
        ft_holds_press(&g, 102, CT, FT_BY_KEYS);                  // a keyboard's Ctrl down there: the touch's adds nothing
        k = (struct ft_touch_key){CT, 1, 102, true};
        rt = ft_touch_route_of(&u, &g, &k, false, true, false);
        assert(!rt.go && !rt.own);
        k = (struct ft_touch_key){CT, 1, D, true};
        rt = ft_touch_route_of(&u, &g, &k, false, false, false);
        assert(rt.go && rt.own);
        k = (struct ft_touch_key){AL, 1, D, true};
        rt = ft_touch_route_of(&u, &g, &k, true, false, false);
        assert(!rt.go && !rt.own);
        k = (struct ft_touch_key){F24, 1, 101, true};             // a lone Alt's guard: goes as it is
        rt = ft_touch_route_of(&u, &g, &k, false, true, false);
        assert(rt.go && rt.own);
    }

    // A "keys release" (a relay that started) with a lone touch Alt down on a remote
    // display: it comes up there its own way, F24 first, before the rest; then the touch holds nothing until
    // let go. Not alone (a keyboard's modifier there, or a chord), no F24
    {
        struct ft_touch u;
        ft_touch_init(&u);
        struct ft_touch_view r = on(101);
        ft_touch_heard(&u, FT_TOUCH_X);
        assert(keys(ft_touch_update(&u, &r, false), 1, (int[]){AL, 1, 101}));
        assert(keys(ft_touch_letgo_keys(&u, false), 3, (int[]){F24, 1, 101, F24, 0, 101, AL, 0, 101}));
        assert(ft_touch_update(&u, &r, false).n == 0);            // still touched: nothing until let go
        ft_touch_heard(&u, 0), ft_touch_heard(&u, FT_TOUCH_X);
        assert(keys(ft_touch_update(&u, &r, false), 1, (int[]){AL, 1, 101}));
        assert(keys(ft_touch_letgo_keys(&u, true), 1, (int[]){AL, 0, 101}));
        ft_touch_heard(&u, 0), ft_touch_heard(&u, FT_TOUCH_A | FT_TOUCH_X);
        assert(keys(ft_touch_update(&u, &r, false), 2, (int[]){SH, 1, 101, AL, 1, 101}));
        assert(keys(ft_touch_letgo_keys(&u, false), 2, (int[]){AL, 0, 101, SH, 0, 101}));
        assert(ft_touch_letgo_keys(&u, false).n == 0);            // nothing down: nothing
    }

    // X alone holds Alt on the desktop, and its focused screen closes. The
    // touch's Alt comes up its own way first, F24 first (it was a bare Alt-up, with the rest of the keys); still
    // touched, it goes down again on a screen that's left. With a keyboard's Alt there too: no F24 (not alone),
    // and nothing of the touch's (the keyboard's Alt-up is the rest's)
    {
        struct ft_touch u;
        struct ft_holds g = {0};
        struct wire w = {0};
        ft_touch_init(&u);
        const struct ft_touch_view d = on(D);
        ft_touch_heard(&u, FT_TOUCH_X);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), false, false);
        assert(sent(&w, 1, (int[]){AL, 1, D}));
        deliver(&w, &u, &g, ft_touch_target_letgo(&u, D, ft_holds_other_mods(&g, D, FT_BY_TOUCH)), false, false);
        ft_holds_drop(&g, D);   // (release_keys: the rest come up)
        assert(sent(&w, 3, (int[]){F24, 1, D, F24, 0, D, AL, 0, D}));
        assert(ft_touch_target_letgo(&u, D, false).n == 0);         // (nothing down there now)
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), false, false);
        assert(sent(&w, 1, (int[]){AL, 1, D}));                    // not spent: down again
        assert(ft_touch_target_letgo(&u, 101, false).n == 0);       // (another target's: nothing of the desktop's)
        assert(ft_touch_route_key(&u, &g, D, AL, 1) == false);      // a keyboard's Alt there too
        deliver(&w, &u, &g, ft_touch_target_letgo(&u, D, ft_holds_other_mods(&g, D, FT_BY_TOUCH)), false, false);
        assert(sent(&w, 0, NULL));
    }

    // B touched during the 3D mouse's carry: the carry takes Ctrl as its mode and
    // nothing goes down on the desktop. The carry over, B still touched: Ctrl goes down there (it never did,
    // and the beam showed Ctrl); then up as B is lifted. A key that went down stays as it is
    {
        struct ft_touch u;
        struct ft_holds g = {0};
        struct wire w = {0};
        ft_touch_init(&u);
        const struct ft_touch_view d = on(D);
        ft_touch_heard(&u, FT_TOUCH_B);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), true, false);
        assert(sent(&w, 0, NULL) && ft_touch_holding(&u, D, CT));   // (the carry reads it: CtrlOn)
        ft_touch_carry_over(&u);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), false, false);
        assert(sent(&w, 1, (int[]){CT, 1, D}));
        ft_touch_carry_over(&u);                                    // (none runs: what went down stays)
        assert(ft_touch_update(&u, &d, false).n == 0 && ft_touch_holding(&u, D, CT));
        ft_touch_heard(&u, 0);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), false, false);
        assert(sent(&w, 1, (int[]){CT, 0, D}) && ft_touch_idle(&u));
    }

    // handle_key's touch routing.
    {
        struct ft_touch u;
        struct ft_holds g = {0};
        struct wire w = {0};
        ft_touch_init(&u);
        const struct ft_touch_view d = on(D), r = on(101);
        // The relay's guard F24 where a touch modifier is down goes nowhere, and so does its release, though
        // typing went to 101 meanwhile; a real F24 goes; the guard where none is down goes, with its release
        ft_touch_heard(&u, FT_TOUCH_A);
        ft_touch_update(&u, &d, false);
        assert(ft_touch_guard_drops(&u, F24, 1, true, D) && ft_touch_guard_drops(&u, F24, 0, true, 101));
        assert(!ft_touch_guard_drops(&u, F24, 1, false, D) && !ft_touch_guard_drops(&u, F24, 0, false, D));
        assert(!ft_touch_guard_drops(&u, F24, 1, true, 101) && !ft_touch_guard_drops(&u, F24, 0, true, 101));
        assert(!ft_touch_guard_drops(&u, SH, 1, true, D));          // (only F24 is a guard)
        ft_touch_guard_drops(&u, F24, 1, true, D);
        ft_touch_letgo_keys(&u, false);                              // "keys release": nothing to pair after
        assert(!ft_touch_guard_drops(&u, F24, 0, true, D));
        ft_touch_heard(&u, 0);
        ft_touch_update(&u, &d, false);
        // The desktop's key is the relay's keys' there (its release goes there, wherever typing went) unless a
        // touch alone holds it there
        assert(ft_holds_press(&g, D, SH, FT_BY_TOUCH));
        assert(!ft_touch_desk_has(&g, SH, true) && !ft_touch_desk_has(&g, CT, false));
        ft_holds_press(&g, D, SH, FT_BY_KEYS);
        assert(ft_touch_desk_has(&g, SH, true) && ft_touch_desk_has(&g, CT, true));
        ft_holds_clear(&g);
        // Typing leaves 101: a Moonlight stream keeps the touch's Shift ("blur keep 42") and lets go of the
        // keyboard's Ctrl; the touch lets go of its Shift there later, its own way. A Mac lets go of both, and the
        // touch presses its Shift again
        uint32_t keep[FT_HOLDS_MAX];
        unsigned n = 9;
        ft_touch_heard(&u, FT_TOUCH_A);
        deliver(&w, &u, &g, ft_touch_update(&u, &r, false), false, false);
        assert(sent(&w, 1, (int[]){SH, 1, 101}) && ft_touch_route_key(&u, &g, 101, CT, 1));
        assert(ft_touch_blur_at(&u, &g, 101, "display:X", keep, &n) == FT_BLUR_KEEP && n == 1 && keep[0] == SH);
        assert(!ft_holds_by(&g, 101, CT, FT_BY_KEYS) && ft_touch_holding(&u, 101, SH));
        assert(ft_touch_update(&u, &r, false).n == 0);
        assert(ft_touch_route_key(&u, &g, 101, CT, 1));
        assert(ft_touch_blur_at(&u, &g, 101, "apple:mac", keep, &n) == FT_BLUR_PLAIN && n == 0 && g.n == 0);
        deliver(&w, &u, &g, ft_touch_update(&u, &r, false), false, false);
        assert(sent(&w, 1, (int[]){SH, 1, 101}));
        // A blur where the touch holds nothing is plain
        ft_touch_heard(&u, 0);
        deliver(&w, &u, &g, ft_touch_update(&u, &r, false), false, false);
        assert(sent(&w, 1, (int[]){SH, 0, 101}));
        assert(ft_touch_blur_at(&u, &g, 101, "display:X", keep, &n) == FT_BLUR_PLAIN && n == 0);
        // 101's stream went with the touch's Shift down there: its release goes nowhere, and the holds there go
        ft_touch_heard(&u, FT_TOUCH_A);
        deliver(&w, &u, &g, ft_touch_update(&u, &r, false), false, false);
        assert(sent(&w, 1, (int[]){SH, 1, 101}) && ft_holds_by(&g, 101, SH, FT_BY_TOUCH));
        ft_touch_heard(&u, 0);
        deliver(&w, &u, &g, ft_touch_update(&u, &r, false), false, true);
        assert(sent(&w, 0, NULL) && g.n == 0);
    }

    // Which hand a controller is: asked of SteamVR once a second at most, and at once after it says a role
    // changed. The controllers swap hands: the one that's the right hand now is the right's from the next event.
    {
        struct ft_hand_roles r;
        memset(&r, 0, sizeof r);
        assert(ft_hand_of(&r, 3, 1000, role) == FT_HAND_RIGHT && ft_hand_of(&r, 4, 1000, role) == FT_HAND_LEFT);
        g_asked = 0;
        assert(ft_hand_of(&r, 3, 1900, role) == FT_HAND_RIGHT && g_asked == 0);   // (not asked again within a second)
        g_right = 4;                                                              // swapped
        ft_hand_roles_changed(&r);
        assert(ft_hand_of(&r, 4, 1950, role) == FT_HAND_RIGHT && ft_hand_of(&r, 3, 1950, role) == FT_HAND_LEFT);
        assert(ft_hand_of(&r, 64, 1950, role) == -1 && ft_hand_of(&r, 7, 1950, role) == -1);
    }

    // A bound Meta tap on the desktop while the 3D mouse's carry has the touch's Ctrl as its mode: no Ctrl went
    // down there, so the relay's F24 guard goes, and KWin gets Meta, F24 down and up, Meta up. The guard used to
    // be dropped as if Ctrl were down there, and KWin got a bare Meta tap (its launcher opened).
    {
        struct ft_touch u;
        struct ft_holds g = {0};
        struct wire w = {0};
        ft_touch_init(&u);
        const struct ft_touch_view d = on(D);
        ft_touch_heard(&u, FT_TOUCH_B);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), true, false);   // (the carry takes it)
        assert(sent(&w, 0, NULL) && ft_touch_holding(&u, D, CT));
        relay(&w, &u, &g, META, 1, false, D), relay(&w, &u, &g, F24, 1, true, D);
        relay(&w, &u, &g, F24, 0, true, D), relay(&w, &u, &g, META, 0, false, D);
        assert(sent(&w, 4, (int[]){META, 1, D, F24, 1, D, F24, 0, D, META, 0, D}));
        // The carry over, the touch's Ctrl goes down there: now the guard has no place (it's no tap, and a
        // terminal would type Ctrl+F24)
        ft_touch_carry_over(&u);
        deliver(&w, &u, &g, ft_touch_update(&u, &d, false), false, false);
        assert(sent(&w, 1, (int[]){CT, 1, D}));
        relay(&w, &u, &g, META, 1, false, D), relay(&w, &u, &g, F24, 1, true, D);
        relay(&w, &u, &g, F24, 0, true, D), relay(&w, &u, &g, META, 0, false, D);
        assert(sent(&w, 2, (int[]){META, 1, D, META, 0, D}));
    }

    // The relay's own F24 (a bound Meta tap's guard) has no place where a touch modifier is down: it
    // already keeps the tap from being one, and a terminal would type Shift+F24 (bug: DEE-326 again).
    ft_touch_heard(&t, FT_TOUCH_A);
    ft_touch_update(&t, &v, false);
    assert(!ft_touch_f24_ok(&t, D) && ft_touch_f24_ok(&t, 101));
    ft_touch_heard(&t, FT_TOUCH_Y);  // (Y holds no key)
    ft_touch_update(&t, &v, false);
    assert(ft_touch_f24_ok(&t, D));
    ft_touch_heard(&t, 0);

    // Holds: a key stays down on a target while any source holds it there (bug: a keyboard's Shift
    // let go dropped the touch's, and the touch's let go dropped the keyboard's).
    struct ft_holds h = {0};
    assert(ft_holds_press(&h, D, SH, FT_BY_TOUCH));    // first: it goes down
    assert(!ft_holds_press(&h, D, SH, FT_BY_KEYS));    // the keyboard's too: already down
    assert(!ft_holds_release(&h, D, SH, FT_BY_TOUCH)); // the thumb lifts: the keyboard still holds it
    assert(ft_holds_release(&h, D, SH, FT_BY_KEYS));   // ...now it comes up
    assert(ft_holds_press(&h, D, SH, FT_BY_KEYS) && !ft_holds_press(&h, D, SH, FT_BY_TOUCH));
    assert(!ft_holds_release(&h, D, SH, FT_BY_KEYS));  // a keyboard's Shift tap: the thumb still holds it
    assert(ft_holds_by(&h, D, SH, FT_BY_TOUCH) && !ft_holds_by(&h, D, SH, FT_BY_KEYS));
    assert(ft_holds_release(&h, D, SH, FT_BY_TOUCH));
    // per target: the same key on a remote screen is its own
    assert(ft_holds_press(&h, D, SH, FT_BY_TOUCH) && ft_holds_press(&h, 101, SH, FT_BY_KEYS));
    assert(ft_holds_release(&h, 101, SH, FT_BY_KEYS) && ft_holds_release(&h, D, SH, FT_BY_TOUCH));
    // a release nobody holds there goes through (a key from before, or another path's)
    assert(ft_holds_release(&h, D, CT, FT_BY_KEYS) && h.n == 0);
    // another source's modifier on a target (a lone Alt's F24 guard)
    assert(ft_holds_press(&h, D, AL, FT_BY_TOUCH) && !ft_holds_other_mods(&h, D, FT_BY_TOUCH));
    assert(ft_holds_press(&h, D, KEY_LEFTMETA, FT_BY_KEYS) && ft_holds_other_mods(&h, D, FT_BY_TOUCH));
    assert(!ft_holds_other_mods(&h, 101, FT_BY_TOUCH));
    ft_holds_press(&h, 101, CT, FT_BY_TOUCH);
    ft_holds_drop(&h, D);   // the desktop let go of everything: nobody holds anything there
    assert(!ft_holds_by(&h, D, AL, FT_BY_TOUCH) && ft_holds_by(&h, 101, CT, FT_BY_TOUCH) && h.n == 1);
    assert(ft_holds_press(&h, D, AL, FT_BY_TOUCH));
    ft_holds_clear(&h);
    assert(h.n == 0 && ft_holds_release(&h, D, AL, FT_BY_TOUCH));
    // A remote display's typing blur lets go of the keys' keys there, not the touch's: one both
    // hold stays down (held by the touch alone now), one the keys held alone is gone.
    assert(ft_holds_press(&h, 101, SH, FT_BY_TOUCH) && !ft_holds_press(&h, 101, SH, FT_BY_KEYS));
    assert(ft_holds_press(&h, 101, CT, FT_BY_KEYS));
    ft_holds_drop_by(&h, 101, FT_BY_KEYS);
    assert(ft_holds_by(&h, 101, SH, FT_BY_TOUCH) && !ft_holds_by(&h, 101, SH, FT_BY_KEYS) && !ft_holds_by(&h, 101, CT, FT_BY_KEYS));
    uint32_t kept[FT_HOLDS_MAX];
    assert(ft_holds_codes(&h, 101, FT_BY_TOUCH, kept) == 1 && kept[0] == SH);
    ft_holds_clear(&h);
    // A keyboard's Alt on the remote screen a touch holds Alt on: both its events are deduplicated
    // away (the touch holds it there), so it isn't input after the touch's Alt, which stays a tap.
    ft_touch_init(&t);
    v = on(101);
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    assert(ft_holds_press(&h, 101, AL, FT_BY_TOUCH));
    assert(!ft_touch_route_key(&t, &h, 101, AL, 1) && !ft_touch_route_key(&t, &h, 101, AL, 0));
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 3, (int[]){F24, 1, 101, F24, 0, 101, AL, 0, 101}));
    ft_holds_release(&h, 101, AL, FT_BY_TOUCH);
    // ...a key that does go there is input after it: no tap
    ft_touch_heard(&t, FT_TOUCH_X);
    ft_touch_update(&t, &v, false);
    ft_holds_press(&h, 101, AL, FT_BY_TOUCH);
    assert(ft_touch_route_key(&t, &h, 101, KEY_A, 1) && ft_touch_route_key(&t, &h, 101, KEY_A, 0));
    ft_touch_heard(&t, 0);
    assert(keys(ft_touch_update(&t, &v, false), 1, (int[]){AL, 0, 101}));
    ft_holds_release(&h, 101, AL, FT_BY_TOUCH);
    // ...and one sent elsewhere isn't (typing on another target)
    assert(ft_touch_route_key(&t, &h, D, SH, 1) && ft_touch_route_key(&t, &h, D, SH, 0) && h.n == 0);

    // Leaving typing on a remote display that a touch holds keys on: "blur keep", which lets go of the
    // rest and does what else a blur does there (a Moonlight stream's clipboard and pad, a KWin window's
    // held mouse buttons); a Mac (ft-appless) gets plain "blur" (a bare Option
    // tap opens nothing there). Holding nothing: "blur".
    assert(ft_touch_blur("display:X", 2) == FT_BLUR_KEEP && ft_touch_blur("window:0x1", 1) == FT_BLUR_KEEP);
    assert(ft_touch_blur("kwin:{1}", 1) == FT_BLUR_KEEP && ft_touch_blur("peer:x", 2) == FT_BLUR_KEEP);
    assert(ft_touch_blur("apple:mac", 2) == FT_BLUR_PLAIN);
    assert(ft_touch_blur("display:X", 0) == FT_BLUR_PLAIN && ft_touch_blur("kwin:{1}", 0) == FT_BLUR_PLAIN);
    // ...and who holds what there, every key on a remote screen (a letter too)
    {
        struct ft_holds g = {0};
        struct ft_touch u;
        ft_touch_init(&u);
        assert(ft_touch_route_key(&u, &g, 101, KEY_A, 1));        // a letter, tracked on a remote screen
        assert(ft_touch_route_key(&u, &g, 101, SH, 1));
        ft_holds_press(&g, 101, SH, FT_BY_TOUCH);
        ft_holds_press(&g, 101, AL, FT_BY_TOUCH);
        uint32_t keep[FT_HOLDS_MAX];
        assert(ft_holds_codes(&g, 101, FT_BY_TOUCH, keep) == 2 && ft_holds_by(&g, 101, KEY_A, FT_BY_KEYS));   // (Shift: both)
        assert(!ft_holds_other_mods(&g, 102, FT_BY_TOUCH) && ft_holds_other_mods(&g, 101, FT_BY_TOUCH));
        ft_holds_release(&g, 101, SH, FT_BY_KEYS);
        assert(!ft_holds_other_mods(&g, 101, FT_BY_TOUCH));   // (a letter held there is no modifier)
        // ...a desktop letter isn't tracked (KWin's seat keeps its own)
        assert(ft_touch_route_key(&u, &g, D, KEY_B, 1) && !ft_holds_by(&g, D, KEY_B, FT_BY_KEYS));
    }

    // Move-all (#29): Y armed tints the beam fuchsia; either hand's trigger on one of our panels starts
    // Move All Windows and is used up, press and release; on no panel, or the gate shut, nothing.
    {
        struct ft_touch_view r = on(D);
        d = ft_touch_decide(FT_TOUCH_Y, &r);
        assert(d.armed && d.n == 0 && d.beams == 1 && d.beam[0] == FUCHSIA);
        assert(!ft_touch_decide(FT_TOUCH_A, &r).armed && !ft_touch_decide(0, &r).armed);
        r = on(101);
        assert(ft_touch_decide(FT_TOUCH_Y, &r).armed);   // (a remote display's stream is a panel too)
        r = on(FT_TOUCH_NONE);
        d = ft_touch_decide(FT_TOUCH_Y, &r);
        assert(!d.armed && d.beams == 0);   // the right laser off our panels: no beam to tint

        enum { RIGHT = 3, LEFT = 4, MOUSE = 7 };
        struct ft_touch_clicks c = {0};
        // the gate: the right laser's touch view; its own panel doesn't count for move-all, the aiming one's does
        const struct ft_touch_view gate = on(D), off = on(FT_TOUCH_NONE);
#define PRESS(set, g, dev, panel, ...) ft_touch_press(&c, set, g, &(struct ft_touch_trigger){dev, panel, true, true, __VA_ARGS__})
        // The overlay dispatcher (PollOverlay) as it sees each laser event on our overlays: a trigger press
        // anywhere first ends that device's claim (ELSEWHERE alone: a bar, a resize corner, the menu, the
        // catcher), then on content move-all decides (DOWN); a trigger release anywhere is used up if it's
        // ours (UP true), whether or not the catcher took it as the carry's.
#define DOWN(set, g, dev, panel, moving) (ft_touch_trigger_down(&c, dev), PRESS(set, g, dev, panel, moving, (panel) >= 0))   // (a move-all panel is our content)
#define ELSEWHERE(dev) ft_touch_trigger_down(&c, dev)
#define UP(dev) ft_touch_release(&c, dev, true)
        // the trigger of either hand on a panel, Y touched: move-all, and press and release are used up
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, false) == FT_PRESS_MOVEALL);
        assert(UP(RIGHT) && !UP(RIGHT));   // (once)
        assert(DOWN(FT_TOUCH_Y, &gate, LEFT, 101, false) == FT_PRESS_MOVEALL);
        assert(UP(LEFT));
        // either hand: what counts is where the aiming laser is, not the right laser. The right laser off
        // every panel, the left on one: move-all; the right on one, the left off: the left's press is the app's
        assert(DOWN(FT_TOUCH_Y, &off, LEFT, 5, false) == FT_PRESS_MOVEALL && UP(LEFT));
        assert(DOWN(FT_TOUCH_Y, &gate, LEFT, -1, false) == FT_PRESS_APP && !UP(LEFT));
        assert(DOWN(FT_TOUCH_Y, &off, RIGHT, 5, false) == FT_PRESS_MOVEALL && UP(RIGHT));
        // pointing at none of our panels' content (nothing, a bar, a control): nothing, the press is whatever's there's
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, -1, false) == FT_PRESS_APP && !UP(RIGHT));
        // Our content that can't carry everything (one riding on a wrist, glued to
        // another): nothing moves, but the trigger never reaches the app (decision #8), press nor release
        assert(PRESS(FT_TOUCH_Y, &gate, RIGHT, -1, false, true) == FT_PRESS_EATEN && UP(RIGHT) && !UP(RIGHT));
        assert(DOWN(FT_TOUCH_Y, &gate, LEFT, -1, false) == FT_PRESS_APP && !UP(LEFT));   // (not content: the app's, as before)
        // ...and with the gate shut, or Y not touched, the app's
        const struct ft_touch_view in_game = {.panel = 2, .game = true};
        assert(PRESS(FT_TOUCH_Y, &in_game, RIGHT, -1, false, true) == FT_PRESS_APP && !UP(RIGHT));
        assert(PRESS(FT_TOUCH_A, &gate, RIGHT, -1, false, true) == FT_PRESS_APP && !UP(RIGHT));
        // move-all's gate shut (paused, gamepad mode, a VR game): the app's
        const struct ft_touch_view shut[] = {
            {.panel = 2, .paused = true},
            {.panel = 2, .gamepad = true},
            {.panel = 2, .game = true},
        };
        for (unsigned i = 0; i < sizeof shut / sizeof *shut; ++i)
            assert(DOWN(FT_TOUCH_Y, &shut[i], LEFT, 2, false) == FT_PRESS_APP && !UP(LEFT));
        // S1 (Sol, #29): Toggle mode with the desktop hidden and the dashboard open: its tiles show though
        // the desktop's mode doesn't. Move-all goes by the aimed panel's own showing (the caller's panel:
        // -1 if hidden), not the desktop's mode
        {
            const struct ft_touch_view hidden = {.panel = -1};
            assert(DOWN(FT_TOUCH_Y, &hidden, LEFT, 4, false) == FT_PRESS_MOVEALL && UP(LEFT));
            assert(DOWN(FT_TOUCH_Y, &hidden, LEFT, -1, false) == FT_PRESS_APP && !UP(LEFT));
        }
        // Y not touched (or spent: ft_touch_set), another button, the 3D mouse or a hand's ray: the app's
        assert(DOWN(FT_TOUCH_A | FT_TOUCH_X, &gate, RIGHT, 2, false) == FT_PRESS_APP && !UP(RIGHT));
        assert(ft_touch_press(&c, FT_TOUCH_Y, &gate, &(struct ft_touch_trigger){RIGHT, 2, true, false, false, true}) == FT_PRESS_APP);
        assert(ft_touch_press(&c, FT_TOUCH_Y, &gate, &(struct ft_touch_trigger){MOUSE, 2, false, true, false, true}) == FT_PRESS_APP);
        assert(!UP(RIGHT) && !UP(MOUSE));
        {
            struct ft_touch u;
            ft_touch_init(&u);
            ft_touch_heard(&u, FT_TOUCH_Y);
            assert(ft_touch_set(&u) == FT_TOUCH_Y);
            ft_touch_letgo(&u);   // (a "keys release": Y arms nothing until it's let go)
            assert(DOWN(ft_touch_set(&u), &gate, RIGHT, 2, false) == FT_PRESS_APP && !UP(RIGHT));
            assert(!ft_touch_now(&u, &gate).armed);
        }
        // a panel that moves already (another laser holds it): nothing moves, but the click is used up,
        // press and release; another button's release is its own
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, true) == FT_PRESS_EATEN);
        assert(!ft_touch_release(&c, RIGHT, false));
        assert(UP(RIGHT) && !UP(RIGHT));
        // after a move-all the same hand's next press and release are its own: the carry's release went to
        // the bar's catcher (used up there too), or where we don't see; the next press, on a resize
        // corner or the menu's Rotate, ends the claim, so that drag's release on content reaches
        // EndDragsBy (review of #29)
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, false) == FT_PRESS_MOVEALL);
        assert(UP(RIGHT));   // (the catcher's: the carry ends)
        ELSEWHERE(RIGHT);
        assert(!UP(RIGHT));
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, false) == FT_PRESS_MOVEALL);   // (its release unseen)
        ELSEWHERE(RIGHT);
        assert(!UP(RIGHT));
        // S2 (Sol, #29): an eaten press released over a bar: that release is ours, used up there; and one
        // released where we don't see: the same hand's next resize press, wherever, ends the claim, so
        // the resize's release on content isn't swallowed
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, true) == FT_PRESS_EATEN);
        assert(UP(RIGHT));   // (over a bar)
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, true) == FT_PRESS_EATEN);
        ELSEWHERE(RIGHT);    // (a resize corner's press)
        assert(!UP(RIGHT));  // (its release on content: the app's, and EndDragsBy's)
        // S3 (Sol, #29): a reset while the trigger is held ends the carry, so the catcher no longer has its
        // release: that release, on content, is still ours, not the app's (its press never went there)
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, false) == FT_PRESS_MOVEALL);
        assert(UP(RIGHT));
        // one hand's claim is its own
        assert(DOWN(FT_TOUCH_Y, &gate, RIGHT, 2, true) == FT_PRESS_EATEN);
        assert(DOWN(FT_TOUCH_Y, &gate, LEFT, 2, true) == FT_PRESS_EATEN);
        ELSEWHERE(RIGHT);
        assert(!UP(RIGHT) && UP(LEFT));
        // Y with a modifier: move-all wins the trigger (no modified click reaches the app)...
        assert(DOWN(FT_TOUCH_Y | FT_TOUCH_A | FT_TOUCH_B, &gate, RIGHT, 2, false) == FT_PRESS_MOVEALL && UP(RIGHT));
#undef DOWN
#undef ELSEWHERE
#undef UP
#undef PRESS

        // The beams: fuchsia on either laser exactly where move-all uses its trigger up (ft_touch_press: it
        // moves everything, or nothing on our content that can't carry the rest), the modifiers' colours on
        // the right laser's touch panel only.
        {
            struct ft_touch_view g = on(D);   // the right laser on desktop screen 2
            struct ft_touch_decision e = ft_touch_decide(FT_TOUCH_Y, &g);
            struct ft_touch_beams b = ft_touch_beam_of(FT_TOUCH_Y, &g, &e, (int[]){2, 7}, (int[]){2, 7});
            assert(b.n[FT_HAND_RIGHT] == 1 && b.rgb[FT_HAND_RIGHT][0] == FUCHSIA && b.panel[FT_HAND_RIGHT] == 2);
            assert(b.n[FT_HAND_LEFT] == 1 && b.rgb[FT_HAND_LEFT][0] == FUCHSIA && b.panel[FT_HAND_LEFT] == 7);
            // a chord on the right: the modifiers' colours, then Y's; the left only Y's
            e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &g);
            b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &g, &e, (int[]){2, 7}, (int[]){2, 7});
            assert(b.n[FT_HAND_RIGHT] == 2 && b.rgb[FT_HAND_RIGHT][0] == YELLOW && b.rgb[FT_HAND_RIGHT][1] == FUCHSIA);
            assert(b.n[FT_HAND_LEFT] == 1 && b.rgb[FT_HAND_LEFT][0] == FUCHSIA);
            // the right laser on a gamescope app or Steam's tile (no touch panel, a move-all panel): fuchsia
            struct ft_touch_view gs = on(FT_TOUCH_NONE);
            e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &gs);
            b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &gs, &e, (int[]){9, -1}, (int[]){9, -1});
            assert(b.n[FT_HAND_RIGHT] == 1 && b.rgb[FT_HAND_RIGHT][0] == FUCHSIA && b.panel[FT_HAND_RIGHT] == 9);
            assert(b.n[FT_HAND_LEFT] == 0 && b.panel[FT_HAND_LEFT] == -1);
            // the right laser's touch panel no move-all panel (pinned to a wrist, glued to another), the left
            // laser on another such: the trigger there is used up all the same (nothing moves, the app gets no
            // click), so fuchsia shows there too, after the modifiers' colours
            e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &g);
            b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &g, &e, (int[]){-1, -1}, (int[]){2, 8});
            assert(b.n[FT_HAND_RIGHT] == 2 && b.rgb[FT_HAND_RIGHT][0] == YELLOW && b.rgb[FT_HAND_RIGHT][1] == FUCHSIA &&
                   b.panel[FT_HAND_RIGHT] == 2);
            assert(b.n[FT_HAND_LEFT] == 1 && b.rgb[FT_HAND_LEFT][0] == FUCHSIA && b.panel[FT_HAND_LEFT] == 8);
            // Y alone there: fuchsia alone
            e = ft_touch_decide(FT_TOUCH_Y, &g);
            b = ft_touch_beam_of(FT_TOUCH_Y, &g, &e, (int[]){-1, -1}, (int[]){2, -1});
            assert(b.n[FT_HAND_RIGHT] == 1 && b.rgb[FT_HAND_RIGHT][0] == FUCHSIA && b.n[FT_HAND_LEFT] == 0);
            // neither laser on any panel of ours (a bar, a control, nothing): the trigger is not ours, no beam
            b = ft_touch_beam_of(FT_TOUCH_Y, &g, &e, (int[]){-1, -1}, (int[]){-1, -1});
            assert(b.n[FT_HAND_RIGHT] == 0 && b.n[FT_HAND_LEFT] == 0);
            // Y not touched: none on the left; the gate shut: none anywhere
            e = ft_touch_decide(FT_TOUCH_A, &g);
            b = ft_touch_beam_of(FT_TOUCH_A, &g, &e, (int[]){2, 7}, (int[]){2, 7});
            assert(b.n[FT_HAND_RIGHT] == 1 && b.rgb[FT_HAND_RIGHT][0] == YELLOW && b.n[FT_HAND_LEFT] == 0);
            for (unsigned i = 0; i < sizeof shut / sizeof *shut; ++i) {
                e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &shut[i]);
                b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &shut[i], &e, (int[]){2, 7}, (int[]){2, 7});
                assert(b.n[FT_HAND_RIGHT] == 0 && b.n[FT_HAND_LEFT] == 0);
            }
            // S1: Toggle mode with the desktop hidden, the dashboard's
            // tiles shown: the right laser's tile that shows takes the modifiers too (the gate goes by the
            // aimed panel's showing, as move-all's does), and fuchsia on either laser on a tile
            {
                const struct ft_touch_view tile = {.panel = 4};
                e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &tile);
                b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &tile, &e, (int[]){4, 5}, (int[]){4, 5});
                assert(e.target == D && e.n == 1 && e.hold[0] == SH);
                assert(b.n[FT_HAND_RIGHT] == 2 && b.rgb[FT_HAND_RIGHT][0] == YELLOW && b.rgb[FT_HAND_RIGHT][1] == FUCHSIA &&
                       b.panel[FT_HAND_RIGHT] == 4);
                assert(b.n[FT_HAND_LEFT] == 1 && b.panel[FT_HAND_LEFT] == 5);
            }
            // carrying: Y's alone on the right (the modifiers hold nothing), the left's as ever
            g.carrying = true;
            e = ft_touch_decide(FT_TOUCH_Y | FT_TOUCH_A, &g);
            b = ft_touch_beam_of(FT_TOUCH_Y | FT_TOUCH_A, &g, &e, (int[]){2, 7}, (int[]){2, 7});
            assert(b.n[FT_HAND_RIGHT] == 1 && b.rgb[FT_HAND_RIGHT][0] == FUCHSIA && b.n[FT_HAND_LEFT] == 1);
        }

        // While move-all carries, the touch holds no modifier (the thumb on its way to the stick brushes
        // them): they come up where they went down, and go down again after if still touched. The beam
        // is Y's alone then, or none with Y lifted (lifting Y doesn't end the carry: the release does).
        struct ft_touch u;
        ft_touch_init(&u);
        r = on(D);
        ft_touch_heard(&u, FT_TOUCH_Y | FT_TOUCH_A | FT_TOUCH_X);
        d = ft_touch_now(&u, &r);
        assert(d.armed && d.n == 2 && d.beams == 3 && d.beam[0] == YELLOW && d.beam[1] == ORANGE && d.beam[2] == FUCHSIA);
        assert(keys(ft_touch_update(&u, &r, false), 2, (int[]){SH, 1, D, AL, 1, D}));
        r.carrying = true;
        d = ft_touch_now(&u, &r);
        assert(d.armed && d.n == 0 && d.beams == 1 && d.beam[0] == FUCHSIA);
        assert(keys(ft_touch_update(&u, &r, false), 2, (int[]){AL, 0, D, SH, 0, D}));
        ft_touch_heard(&u, FT_TOUCH_A);   // (Y lifted for the stick, the thumb across A)
        d = ft_touch_now(&u, &r);
        assert(!d.armed && d.n == 0 && d.beams == 0);
        assert(ft_touch_update(&u, &r, false).n == 0);
        r.carrying = false;   // let go: Shift, still touched, goes down again
        assert(keys(ft_touch_update(&u, &r, false), 1, (int[]){SH, 1, D}));
    }

    // The laser's own moves (onto a panel, off it, onto its popup) wait for the poll's end, so a leave
    // and an enter queued together don't let go and press again; a click or a scroll has the touch first.
    assert(ft_touch_sync_first(FT_TOUCH_IN_CLICK) && ft_touch_sync_first(FT_TOUCH_IN_SCROLL));
    assert(!ft_touch_sync_first(FT_TOUCH_IN_ENTER) && !ft_touch_sync_first(FT_TOUCH_IN_LEAVE) &&
           !ft_touch_sync_first(FT_TOUCH_IN_MOVE));

    // full: a press with no room still goes, untracked (its release then goes too)
    for (int i = 0; i < FT_HOLDS_MAX; ++i) ft_holds_press(&h, i, SH, FT_BY_KEYS);
    assert(h.n == FT_HOLDS_MAX && ft_holds_press(&h, D, SH, FT_BY_TOUCH) && h.n == FT_HOLDS_MAX);
    return 0;
}
