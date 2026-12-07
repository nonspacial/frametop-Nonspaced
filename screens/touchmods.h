#ifndef FT_TOUCHMODS_H
#define FT_TOUCHMODS_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <linux/input-event-codes.h>
// Touch modifiers (issue #14's spec, #27): a thumb resting on the right controller's A holds Shift,
// on B Ctrl and on X Alt, as a keyboard's would, on the Frametop panel the right laser is on. Y's
// touch is move-all's. The input relay reads the touches (game_pause.ControllerWatch, vrserver's web
// socket), waits out the buttons' chatter, keeps a lone Alt from being a tap and sends the keys here
// as "key <code> <value> touch" (input/touchmods.py). This header is ft-screens' side of it, pure, so
// its test runs anywhere (screens/tests/touchmods-test.c):
//   - where they go (ft_touch_target): the right laser's target, which keys_update reports to the
//     relay as the "keyboard" message's seventh word (ft_touch_word), so the relay holds nothing off
//     Frametop's panels, while paused, in gamepad mode or with the screens hidden;
//   - what a touch set holds there (ft_touch_decide): the modifiers, in the order they go down. The
//     tinted beam (#28), move-all (#29) and the group resize (#30) add their answers to the decision;
//   - where each key went (struct ft_touch_keys): a press goes where the touch keys already down are,
//     else to the target the relay names (the last word it heard from us: so it's always where the
//     relay thinks), and a release goes where its press went, whatever the laser is on by then.
//     The relay moves them when the target changes (up there, then down on the new one), and
//     "keys release" lets go of them wherever they are, so every key that goes down comes up on the
//     target it went down on (docs/charts/G3-input-Keys.tla, config Touch).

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
};

static inline int ft_touch_target(const struct ft_touch_view *v) {
    if (v->panel < 0 || !v->shown || v->paused || v->gamepad) return FT_TOUCH_NONE;
    return v->remote ? v->panel : FT_TOUCH_DESKTOP;
}

// The target as the "keyboard" message's word: "none", "desktop" or "remote<index>".
static inline void ft_touch_word(int target, char *out, int size) {
    if (target == FT_TOUCH_DESKTOP) snprintf(out, (size_t)size, "desktop");
    else if (target >= 0) snprintf(out, (size_t)size, "remote%d", target);
    else snprintf(out, (size_t)size, "none");
}

// ...and back, from the word the relay names a touch key's target with ("key <code> 1 touch <word>").
static inline int ft_touch_parse(const char *word) {
    int index, end = 0;
    if (!strcmp(word, "desktop")) return FT_TOUCH_DESKTOP;
    if (sscanf(word, "remote%d%n", &index, &end) == 1 && index >= 0 && !word[end]) return index;
    return FT_TOUCH_NONE;
}

// Each button's modifier, in the order a chord's go down (input/touchmods.py's KEYS). Y holds none.
static const struct { unsigned button; uint32_t code; } ft_touch_mods[] = {
    {FT_TOUCH_A, KEY_LEFTSHIFT}, {FT_TOUCH_B, KEY_LEFTCTRL}, {FT_TOUCH_X, KEY_LEFTALT}};
#define FT_TOUCH_MODS (sizeof ft_touch_mods / sizeof *ft_touch_mods)

struct ft_touch_decision {
    int target;                      // where they go (FT_TOUCH_NONE: nowhere, and nothing is held)
    uint32_t hold[FT_TOUCH_MODS];    // the modifiers to hold, in order
    unsigned n;
};

static inline struct ft_touch_decision ft_touch_decide(unsigned touched, const struct ft_touch_view *v) {
    struct ft_touch_decision d = {.target = ft_touch_target(v)};
    if (d.target == FT_TOUCH_NONE) return d;
    for (unsigned i = 0; i < FT_TOUCH_MODS; ++i)
        if (touched & ft_touch_mods[i].button) d.hold[d.n++] = ft_touch_mods[i].code;
    return d;
}

// A key the relay may send as a touch key: a touch modifier, or F24, which it presses before a lone
// Alt's release so the app doesn't take it for a tap (its menu bar).
static inline bool ft_touch_is_key(uint32_t code) {
    for (unsigned i = 0; i < FT_TOUCH_MODS; ++i)
        if (ft_touch_mods[i].code == code) return true;
    return code == KEY_F24;
}

// Where the touch keys went. They go down on one target together (a chord on two would be two
// lone keys), and `sent` is false for one that went nowhere though it's noted: a keyboard held it
// already there, or the 3D mouse's carry took it. Its release then sends nothing either.
#define FT_TOUCH_KEYS_MAX (FT_TOUCH_MODS + 1)
struct ft_touch_keys {
    int on;  // the target they're down on (FT_TOUCH_NONE with none down)
    unsigned n;
    uint32_t code[FT_TOUCH_KEYS_MAX];
    bool sent[FT_TOUCH_KEYS_MAX];
};

static inline void ft_touch_keys_init(struct ft_touch_keys *k) { *k = (struct ft_touch_keys){.on = FT_TOUCH_NONE}; }

// A touch key's press: the target it goes to (noted as sent), or FT_TOUCH_NONE when it goes nowhere
// (no target and none down, a key already down, or no room).
static inline int ft_touch_keys_press(struct ft_touch_keys *k, uint32_t code, int target) {
    if (!k->n) k->on = target;
    if (k->on == FT_TOUCH_NONE || k->n == FT_TOUCH_KEYS_MAX) return FT_TOUCH_NONE;
    for (unsigned i = 0; i < k->n; ++i)
        if (k->code[i] == code) return FT_TOUCH_NONE;
    k->code[k->n] = code, k->sent[k->n] = true, ++k->n;
    return k->on;
}

// The press just noted went nowhere after all (see struct ft_touch_keys).
static inline void ft_touch_keys_kept(struct ft_touch_keys *k, uint32_t code) {
    for (unsigned i = 0; i < k->n; ++i)
        if (k->code[i] == code) k->sent[i] = false;
}

// A touch key's release: false if it isn't down here. *on is where its press went (FT_TOUCH_NONE: it
// went nowhere, so nor does this).
static inline bool ft_touch_keys_release(struct ft_touch_keys *k, uint32_t code, int *on) {
    for (unsigned i = 0; i < k->n; ++i)
        if (k->code[i] == code) {
            *on = k->sent[i] ? k->on : FT_TOUCH_NONE;
            for (unsigned j = i + 1; j < k->n; ++j) k->code[j - 1] = k->code[j], k->sent[j - 1] = k->sent[j];
            if (!--k->n) k->on = FT_TOUCH_NONE;
            return true;
        }
    return false;
}

// The key down last, no longer down here (0: none), and where its press went: for ft-screens to let
// go of them itself ("keys release").
static inline uint32_t ft_touch_keys_take(struct ft_touch_keys *k, int *on) {
    if (!k->n) return 0;
    const uint32_t code = k->code[k->n - 1];
    ft_touch_keys_release(k, code, on);
    return code;
}
#endif
