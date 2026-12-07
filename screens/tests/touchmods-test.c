// The touch modifiers' decision (screens/touchmods.h): where they may go, what a touch set holds there,
// and that each key comes up on the target it went down on, whatever the laser is on by then.
#include <assert.h>
#include <string.h>
#include "../touchmods.h"
#include "../waiting-keys.h"
int main(void) {
    // The target: the right laser's panel, if it's ours, shows, and nothing's paused or a gamepad.
    struct ft_touch_view v = {.panel = 3, .shown = true};
    assert(ft_touch_target(&v) == FT_TOUCH_DESKTOP);
    v.remote = true, v.panel = 101;
    assert(ft_touch_target(&v) == 101);
    v.remote = false, v.panel = -1;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // off our panels (Steam's, a bar, nothing)
    v.panel = 0;
    v.paused = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);
    v.paused = false, v.shown = false;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // hidden, or Steam's PIN lock
    v.shown = true, v.gamepad = true;
    assert(ft_touch_target(&v) == FT_TOUCH_NONE);  // the thumbs rest on the face buttons to play
    v.gamepad = false;

    // ...as the "keyboard" message's seventh word.
    char w[24];
    ft_touch_word(FT_TOUCH_DESKTOP, w, sizeof w);
    assert(!strcmp(w, "desktop"));
    ft_touch_word(101, w, sizeof w);
    assert(!strcmp(w, "remote101"));
    ft_touch_word(FT_TOUCH_NONE, w, sizeof w);
    assert(!strcmp(w, "none"));
    assert(ft_key_to_word("touch") == FT_KEY_TOUCH && ft_key_to_word("touched") == FT_KEY_TYPING);
    // ...and back, from the relay's key
    assert(ft_touch_parse("desktop") == FT_TOUCH_DESKTOP && ft_touch_parse("remote101") == 101);
    assert(ft_touch_parse("none") == FT_TOUCH_NONE && ft_touch_parse("") == FT_TOUCH_NONE);
    assert(ft_touch_parse("remote") == FT_TOUCH_NONE && ft_touch_parse("remote-1") == FT_TOUCH_NONE);
    assert(ft_touch_parse("remote3x") == FT_TOUCH_NONE && ft_touch_parse("desktops") == FT_TOUCH_NONE);

    // What a touch set holds: A Shift, B Ctrl, X Alt, in that order; Y nothing; nothing off our panels.
    struct ft_touch_decision d = ft_touch_decide(FT_TOUCH_X | FT_TOUCH_A, &v);
    assert(d.target == FT_TOUCH_DESKTOP && d.n == 2 && d.hold[0] == KEY_LEFTSHIFT && d.hold[1] == KEY_LEFTALT);
    d = ft_touch_decide(FT_TOUCH_A | FT_TOUCH_B | FT_TOUCH_X | FT_TOUCH_Y, &v);
    assert(d.n == 3 && d.hold[0] == KEY_LEFTSHIFT && d.hold[1] == KEY_LEFTCTRL && d.hold[2] == KEY_LEFTALT);
    assert(ft_touch_decide(FT_TOUCH_Y, &v).n == 0);
    v.panel = -1;
    d = ft_touch_decide(FT_TOUCH_A | FT_TOUCH_B, &v);
    assert(d.target == FT_TOUCH_NONE && d.n == 0);

    // The keys the relay may send as touch keys: the three, and F24 (a lone Alt's guard).
    assert(ft_touch_is_key(KEY_LEFTSHIFT) && ft_touch_is_key(KEY_LEFTCTRL) && ft_touch_is_key(KEY_LEFTALT));
    assert(ft_touch_is_key(KEY_F24) && !ft_touch_is_key(KEY_LEFTMETA) && !ft_touch_is_key(KEY_A));
    assert(!ft_touch_is_key(KEY_RIGHTALT));  // (AltGr on many layouts)

    // Where they went: a press goes to the target, a chord's next one where the first is.
    struct ft_touch_keys k;
    ft_touch_keys_init(&k);
    int on;
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, FT_TOUCH_NONE) == FT_TOUCH_NONE && k.n == 0);  // off the panels
    assert(!ft_touch_keys_release(&k, KEY_LEFTSHIFT, &on));  // ...so its release is nothing
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, FT_TOUCH_DESKTOP) == FT_TOUCH_DESKTOP);
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, FT_TOUCH_DESKTOP) == FT_TOUCH_NONE && k.n == 1);  // down already
    // the laser moved to a PC before the relay heard: Ctrl joins Shift on the desktop, not the PC
    assert(ft_touch_keys_press(&k, KEY_LEFTCTRL, 101) == FT_TOUCH_DESKTOP);
    // the relay moves them: up where they went down, whatever the target is now
    assert(ft_touch_keys_release(&k, KEY_LEFTCTRL, &on) && on == FT_TOUCH_DESKTOP);
    assert(ft_touch_keys_release(&k, KEY_LEFTSHIFT, &on) && on == FT_TOUCH_DESKTOP && k.on == FT_TOUCH_NONE);
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, 101) == 101 && ft_touch_keys_press(&k, KEY_LEFTCTRL, 101) == 101);
    // a lone Alt's F24 goes where the Alt is
    assert(ft_touch_keys_press(&k, KEY_LEFTALT, FT_TOUCH_DESKTOP) == 101);
    assert(ft_touch_keys_press(&k, KEY_F24, FT_TOUCH_NONE) == 101 && ft_touch_keys_release(&k, KEY_F24, &on) && on == 101);
    // keys release: every one comes up where it went, the last down first
    assert(ft_touch_keys_take(&k, &on) == KEY_LEFTALT && on == 101);
    assert(ft_touch_keys_take(&k, &on) == KEY_LEFTCTRL && on == 101);
    assert(ft_touch_keys_take(&k, &on) == KEY_LEFTSHIFT && on == 101);
    assert(ft_touch_keys_take(&k, &on) == 0 && k.n == 0 && k.on == FT_TOUCH_NONE);

    // One that went nowhere (a keyboard held it there already, or a carry took it): its release
    // sends nothing either, and the others' still go where they went.
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, FT_TOUCH_DESKTOP) == FT_TOUCH_DESKTOP);
    ft_touch_keys_kept(&k, KEY_LEFTSHIFT);
    assert(ft_touch_keys_press(&k, KEY_LEFTALT, 101) == FT_TOUCH_DESKTOP);
    assert(ft_touch_keys_release(&k, KEY_LEFTSHIFT, &on) && on == FT_TOUCH_NONE);
    assert(ft_touch_keys_release(&k, KEY_LEFTALT, &on) && on == FT_TOUCH_DESKTOP);
    assert(k.n == 0 && k.on == FT_TOUCH_NONE);

    // Never more than the three and F24 at once.
    assert(ft_touch_keys_press(&k, KEY_LEFTSHIFT, 101) == 101 && ft_touch_keys_press(&k, KEY_LEFTCTRL, 101) == 101);
    assert(ft_touch_keys_press(&k, KEY_LEFTALT, 101) == 101 && ft_touch_keys_press(&k, KEY_F24, 101) == 101);
    assert(ft_touch_keys_press(&k, KEY_LEFTMETA, 101) == FT_TOUCH_NONE && k.n == FT_TOUCH_KEYS_MAX);
    return 0;
}
