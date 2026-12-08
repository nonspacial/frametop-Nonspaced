// Tab and Shift+Tab while carry_toggle carries a panel (vrcarry.cpp's ft_vr_carry_key): Tab takes the carry to
// the next panel on the right, Shift+Tab to the left. Shift is a keyboard's, or a touch's on the carried
// panel's target (vrmods.cpp's ShiftOn, the rule its Ctrl and Alt modes follow), never a touch's on another
// target. It read only a keyboard's Shift, and a touch's Shift+Tab went right.
// Built with vrcarry.cpp and vrmods.cpp; what they use of the rest of vr.cpp (and of the KDE layout's joins
// and swap) is stubbed here: three panels in the room, ahead of a head at the origin, and the touch holding
// what this test says (compositor.c's ft_screens_touch_holds, through touchmods.h).
#include "../vrpanel.h"
#include "../vrcarry.h"
#include "../touchmods.h"

#include <linux/input-event-codes.h>

#include <cstdio>
#include <cstring>

static struct ft_touch g_touch;
bool ft_screens_touch_holds(int target, uint32_t code) { return ft_touch_holding(&g_touch, target, code); }

int g_mouseScreen = -1;
vr::TrackedDeviceIndex_t g_mouseDevice = 3;

namespace ftvr {
std::map<int, Screen> g_screens;
Press g_press;
bool g_vr = true, g_paused = false;
bool g_ctrl = false, g_alt = false, g_meta = false, g_shift = false;
handinput::HandInput g_handInput;

int64_t NowMs() { return 1000; }
bool DevicePose(vr::TrackedDeviceIndex_t, Mat *out) { return *out = Identity(), true; }
bool ScreenPose(const Screen &s, Mat *out) { return *out = s.pose, true; }
int OurPointer(uint32_t) { return 1; }
void StartDrag(Screen &s, Drag mode, vr::TrackedDeviceIndex_t dev) { s.drag = mode, s.dragDevice = dev; }
void FinishDrag(Screen &s, int) { s.drag = Drag::None, s.toggleCarry = false; }
bool CarryRay(vr::TrackedDeviceIndex_t, double eye[3], double dir[3]) {
    for (int k = 0; k < 3; ++k) eye[k] = 0, dir[k] = k == 2 ? -1 : 0;
    return true;
}
void SpinForget(int) {}
void SetAbsolute(Screen &s, const Mat &pose, uint64_t) { s.pose = pose; }
bool LevelledPose(const Mat &p, const Mat &, Mat *out) { return *out = p, true; }
bool RayOnSurface(const Screen &, const Mat &, const Mat &, double *, double *, double *) { return false; }
void ForgetIfPlacedFar(int, Screen &) {}
void ArrangeDesktopSoon() {}
void Push(Screen &, double) {}
Mat RayMat(const double *, const double *) { return Identity(); }
void BarCarry(Screen &, const char *) {}
void CarrySet(Screen &, const Mat &) {}
void SendPointer(const std::string &) {}
// (the KDE layout's: vr.cpp's, vrjoins.cpp's and vrpanelswap.cpp's, which a carry's Tab doesn't reach here)
void ArrangeAfterMove(const Screen &) {}
void SwapForget(int) {}
std::map<int, edgesnap::Join> JoinsNow() { return {}; }
void RestoreJoins(const std::map<int, edgesnap::Join> &) {}
void HoldJoinKeeping() {}
void KeepHeldJoins() {}
}  // namespace ftvr

using namespace ftvr;

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

// Desktop screens 0 (1 m left), 1 (straight ahead, carried) and 2 (1 m right); `remote1`: panel 1 is a remote
// display's stream instead.
static void room(bool remote1) {
    g_screens.clear();
    for (int i = 0; i < 3; ++i) {
        Screen &s = g_screens[i];
        s.visible = true, s.remote = remote1 && i == 1;
        s.pose = Identity();
        s.pose.m[0][3] = i - 1.0, s.pose.m[2][3] = -2;
    }
    Screen &c = g_screens[1];
    c.drag = Drag::Move, c.dragDevice = 3, c.toggleCarry = true;
}

static int carried() {
    for (auto &[i, s] : g_screens)
        if (s.toggleCarry) return i;
    return -1;
}

// Tab pressed and let go: the panel carried after.
static int tab() {
    ft_vr_carry_key(KEY_TAB, 1);
    ft_vr_carry_key(KEY_TAB, 0);
    return carried();
}

// The touch holds Shift on `target` (where the right laser is), as compositor.c's touch_step puts it.
static void touch_shift(int target) {
    ft_touch_init(&g_touch);
    if (target == FT_TOUCH_NONE) return;
    struct ft_touch_view v = {.panel = target == FT_TOUCH_DESKTOP ? 1 : target, .remote = target >= 0};
    ft_touch_heard(&g_touch, FT_TOUCH_A);
    const ft_touch_decision d = ft_touch_now(&g_touch, &v);
    ft_touch_apply(&g_touch, &d, false);
}

int main() {
    ft_touch_init(&g_touch);
    room(false);
    check("Tab: the panel on the right", tab() == 2);
    room(false);
    g_shift = true;
    check("a keyboard's Shift+Tab: the panel on the left", tab() == 0);
    g_shift = false;
    room(false);
    touch_shift(FT_TOUCH_DESKTOP);
    check("a touch's Shift on the desktop, the carried panel a desktop screen: the left", tab() == 0);
    room(true);
    touch_shift(1);
    check("a touch's Shift on the remote display carried: the left", tab() == 0);
    room(true);
    touch_shift(FT_TOUCH_DESKTOP);
    check("a touch's Shift on the desktop, the carried panel a remote display's: the right", tab() == 2);
    room(false);
    touch_shift(7);
    check("a touch's Shift on another remote display: the right", tab() == 2);
    return failed ? 1 : 0;
}
