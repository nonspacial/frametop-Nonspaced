// Which modifiers a laser action or a carry's key on a panel counts (vrpanel.h's CtrlOn, AltOn, ShiftOn,
// ModsOn): a keyboard's, held anywhere (g_ctrl and the rest, which go to a gamescope app with its keys), and
// the touch modifiers, as compositor.c's touch holds them (touchmods.h), only on their own target: the
// desktop's for a desktop screen, a remote display's for its own panel, never a gamescope app's nor Steam's
// tile. A touch modifier a 3D mouse's carry took as its mode counts too: it's the carry's mode.
#include "vrpanel.h"
#include "touchmods.h"

#include <linux/input-event-codes.h>

namespace ftvr {

static bool TouchHolds(int index, uint32_t code) {
    const auto it = g_screens.find(index);
    return it != g_screens.end() &&
           ft_screens_touch_holds(ft_touch_panel_target(index, it->second.remote, it->second.gsapp, it->second.steamDash), code);
}

bool CtrlOn(int index) { return g_ctrl || TouchHolds(index, KEY_LEFTCTRL); }
bool AltOn(int index) { return g_alt || TouchHolds(index, KEY_LEFTALT); }
bool ShiftOn(int index) { return g_shift || TouchHolds(index, KEY_LEFTSHIFT); }
bool ModsOn(int index) {
    return g_meta || g_alt || g_ctrl || g_shift || TouchHolds(index, KEY_LEFTCTRL) || TouchHolds(index, KEY_LEFTALT) ||
           TouchHolds(index, KEY_LEFTSHIFT);
}

}  // namespace ftvr
