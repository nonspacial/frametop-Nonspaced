// Swapping two panels on OpenVR (#21; panelswap.h has the rules, as decided on #6 point 5). A hand's move
// (the ones that snap: the laser drag, the hand pinch, the 3D mouse, Meta+A's carry) asks SwapHover from
// SnapMove: over another panel's inner half the edge snap holds off, and after half a second there a swap
// is armed and the target glows dim in the snap glow's colour (SNAP_GLOW_COLOR) over its whole face.
// Leaving it, a two-hand turn or Alt's turn cancels it, and carry-all arms none. Nothing turns or moves a
// panel while the hand has it (DEE-336): the swap happens on the drop, and only a deliberate one: a throw,
// a push, Tab's next panel in Meta+A's carry, a game pausing the carry, a hand lost (a pinch's, or a hand
// ray's: the pointer helper's "up lost") or a controller gone cancel it (SwapForget before FinishDrag). A
// hidden panel's join re-pointed by a swap is judged once it's shown again (JudgeDeferred).
//   Dropped armed (FinishDrag: in the room, not onto a wrist, the head or a screen), the two swap: each
// keeps its size and takes the other's place, snap point and joins; their joined neighbours are placed
// again from the centre panel outward, sliding where the sizes differ. The centre panel is the PC's primary
// monitor's panel, or Screen 1 (GLOSSARY.md); ft-screens doesn't know a PC's primary yet, so here it's
// Screen 1 for every panel, a PC's included (to follow with #19). The joins go to
// ft-layout in one run (KeepJoins), and the KDE layout follows (ArrangeDesktopSoon).

#include "vrpanel.h"
#include "vrcarry.h"
#include "overlaytex.h"
#include "panelswap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace ftvr {

namespace {
using SnapPanel = edgesnap::Panel<Mat>;

// A hand's move of one panel, while it lasts (SwapForget at its end, or the panel's gone): its drag's
// generation (Screen::dragGen), where it was when the hand took it, and what it's over.
std::map<int, panelswap::Held<Mat>> g_drags;
// Joins a swap re-pointed with an end hidden (panelswap::Swapped::deferred): judged once both are shown
// (JudgeDeferred, each tick while there are any).
std::map<int, edgesnap::Join> g_deferred;

bool HeadAt(double out[3]) {
    Mat head;
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head)) return false;
    for (int k = 0; k < 3; ++k) out[k] = head.m[k][3];
    return true;
}
// The panels a swap goes by: those a snap can go to that no other hand has.
std::vector<SnapPanel> Swappable(int index) {
    std::vector<SnapPanel> out;
    for (const SnapPanel &p : SnapOthers(index)) {
        const auto it = g_screens.find(p.id);
        if (it != g_screens.end() && it->second.drag == Drag::None) out.push_back(p);
    }
    return out;
}
}  // namespace

bool SwapHover(Screen &s, int index, edgesnap::Move how, const Mat &raw) {
    Mat p;   // (this drag's first move: SetAbsolute hasn't moved it yet)
    if (s.drag != Drag::Move || !ScreenPose(s, &p)) return false;   // (a let-go's settle: SnapSettle, after the drop)
    panelswap::Hover &h = panelswap::Track(g_drags, index, s.dragGen, p).hover;
    // not in carry-all: the panels follow the head, so where this one began is stale (review, #21)
    int over = -1;
    double head[3];
    if (edgesnap::Snaps(how) && !CarryAllOn() && s.pinned == kNone && s.glueTo < 0 && s.dockOn < 0 && !TileAnchored(index) && HeadAt(head))
        over = panelswap::Over(SnapPanelAt(index, s, raw), Swappable(index), head);
    const int64_t now = NowMs();
    const int was = panelswap::Armed(h, now);
    panelswap::Step(h, over, now);
    const int armed = panelswap::Armed(h, now);
    if (armed != was) {
        if (armed >= 0) std::printf("screen %d: over screen %d's middle: a swap armed\n", index + 1, armed + 1);
        else std::printf("screen %d: off screen %d's middle: no swap\n", index + 1, was + 1);
        std::fflush(stdout);
    }
    return over >= 0;
}

int SwapArmed(int index) {
    const auto it = g_drags.find(index);
    return it == g_drags.end() ? -1 : panelswap::Armed(it->second.hover, NowMs());
}

SwapDrop SwapTake(int index) {
    SwapDrop d;
    const auto it = g_drags.find(index);
    if (it == g_drags.end()) return d;
    d.with = panelswap::Armed(it->second.hover, NowMs()), d.from = it->second.from;
    g_drags.erase(it);
    return d;
}

void SwapForget(int index) { g_drags.erase(index); }

void SwapRestart(int index) {
    const auto it = g_drags.find(index);
    if (it != g_drags.end()) panelswap::Restart(it->second.hover);
}

void SwapForgetBy(vr::TrackedDeviceIndex_t dev) {
    for (const auto &[i, s] : g_screens)
        if (s.drag != Drag::None && s.dragDevice == dev) SwapForget(i);
}

// The centre panel: Screen 1, as the Frame desktop's KDE layout has it (ft_layout's screen_1), hidden or
// not; a PC's panels too until ft-screens knows the PC's primary monitor (#19).
int CentrePanelAt(const double eye[3], double out[3]) {
    for (int k = 0; k < 3; ++k) out[k] = eye[k];
    const auto c = g_screens.find(0);
    Mat cp;
    if (c != g_screens.end() && ScreenPose(c->second, &cp))
        for (int k = 0; k < 3; ++k) out[k] = cp.m[k][3];
    return c != g_screens.end() ? 0 : -1;
}

void JudgeLater(const std::map<int, edgesnap::Join> &deferred) {
    for (const auto &[i, j] : deferred) g_deferred[i] = j;
}

bool SwapDropped(Screen &s, int index, const SwapDrop &d) {
    const auto bt = g_screens.find(d.with);
    Mat head, bp;
    double eye[3];
    if (d.with < 0 || d.with == index || bt == g_screens.end() || s.pinned != kNone || !DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head) ||
        !HeadAt(eye))
        return false;
    std::vector<SnapPanel> panels = Swappable(index);
    const auto b = std::find_if(panels.begin(), panels.end(), [&](const SnapPanel &p) { return p.id == d.with; });
    if (b == panels.end()) return false;   // (gone, hidden or taken by the other hand since)
    bp = b->pose;
    // each curved as FitCurve curves it where it goes (a radius set by hand stays)
    SnapPanel a = SnapPanelAt(index, s, d.from);
    a.curve = FittedCurveAt(s, bp, head);
    b->curve = FittedCurveAt(bt->second, d.from, head);
    const double bCurve = b->curve;
    panels.push_back(a);
    double centreAt[3];
    const int centre = CentrePanelAt(eye, centreAt);
    const auto r = panelswap::Swap(panels, JoinsNow(), index, d.with, centre, centreAt, eye);
    if (!r.ok) return false;
    std::printf("screen %d: dropped on screen %d's middle: swapped\n", index + 1, d.with + 1);
    for (int i : r.changed) {
        const auto it = g_screens.find(i);
        if (it == g_screens.end()) continue;
        const auto j = r.joins.find(i);
        it->second.join = j == r.joins.end() ? edgesnap::Join{} : j->second;
        if (it->second.join.on())
            std::printf("screen %d: joined %s screen %d at its %s (a swap)\n", i + 1, edgesnap::Name(it->second.join.rel),
                        it->second.join.to + 1, edgesnap::Name(it->second.join.point));
        else std::printf("screen %d: not joined (a swap)\n", i + 1);
    }
    bool desktop = s.Desktop();
    for (const auto &[i, pose] : r.poses) {
        Screen &o = g_screens.at(i);
        if (i == index || i == d.with) {
            const double curve = i == index ? a.curve : bCurve;
            if (curve != o.curve) o.curve = curve, ApplyCurve(o);
        }
        SetAbsolute(o, pose);
        PlaceChrome(o);
        if (i != index && i != d.with) std::printf("screen %d: slid to stay joined (a swap)\n", i + 1);
        desktop = desktop || o.Desktop();
    }
    JudgeLater(r.deferred);
    std::fflush(stdout);
    KeepJoins(r.changed);   // (ft-layout hears once)
    if (desktop) ArrangeDesktopSoon();
    return true;
}

namespace {
// A panel shown again: the joins a swap left to judge with it, judged now by the drop's rule (Holds), the
// ones that don't hold broken and told to ft-layout once (Sol, #21 round 2). Each tick while any wait.
void JudgeDeferred() {
    if (g_deferred.empty()) return;
    const std::vector<int> broken = panelswap::Judge(Swappable(-1), JoinsNow(), g_deferred);
    bool desktop = false;
    for (int i : broken) {
        Screen &s = g_screens.at(i);
        s.join = {};
        desktop = desktop || s.Desktop();
        std::printf("screen %d: shown again off where a swap re-pointed its join: not joined\n", i + 1);
    }
    if (broken.empty()) return;
    std::fflush(stdout), KeepJoins(broken);
    // the swap's own arrangement may have run while this panel was hidden: KDE follows the broken join now,
    // not at the next move (Sol, #21 round 3)
    if (desktop) ArrangeDesktopSoon();
}
}  // namespace

// ---------------------------------------------------------------- the glow

namespace {
constexpr double kLift = 0.005;   // out of the target's surface, toward you: drawn over it, under a panel in front
struct FaceGlow {
    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    int on = -1;                  // the panel it lies on (-1: none)
    float alpha = 0;
    int texW = 0, texH = 0;
    uint32_t texColor = 0;
    double width = -1;
    bool shown = false;
    int64_t lastMs = 0;
} g_face;
}  // namespace

void UpdateSwapGlow() {
    JudgeDeferred();
    const int64_t now = NowMs();
    int target = -1;
    for (const auto &[i, d] : g_drags)
        if ((target = panelswap::Armed(d.hover, now)) >= 0) break;
    const auto it = g_screens.find(target);
    if (it == g_screens.end() || !it->second.visible) target = -1;
    if (target >= 0) g_face.on = target;
    // in over about 120 ms, out over 150
    const double dt = g_face.lastMs ? std::clamp((now - g_face.lastMs) / 1000.0, 0.0, 0.1) : 0;
    g_face.lastMs = now;
    g_face.alpha = target >= 0 ? std::min(panelswap::kFaceAlpha, g_face.alpha + float(dt / 0.12) * panelswap::kFaceAlpha)
                               : std::max(0.0f, g_face.alpha - float(dt / 0.15) * panelswap::kFaceAlpha);
    const auto on = g_screens.find(g_face.on);
    Mat p;
    if (g_face.alpha <= 0.005f || on == g_screens.end() || !on->second.visible || !ScreenPose(on->second, &p)) {
        if (g_face.shown) PinHide(g_face.overlay), g_face.shown = false;
        if (g_face.alpha <= 0.005f) g_face.on = -1;
        return;
    }
    if (g_face.overlay == vr::k_ulOverlayHandleInvalid) {
        if (vr::VROverlay()->CreateOverlay("frametop.swapglow", "Frametop: a swap's target", &g_face.overlay) != vr::VROverlayError_None)
            return (void)(g_face.overlay = vr::k_ulOverlayHandleInvalid);
        vr::VROverlay()->SetOverlayInputMethod(g_face.overlay, vr::VROverlayInputMethod_None);
        // over the panels, the dragged one held in front included, as the dock glow (UpdateTargetGlow): an
        // equal-size panel over it would hide it all otherwise (Sol, #21)
        vr::VROverlay()->SetOverlaySortOrder(g_face.overlay, 1);
    }
    const Screen &s = on->second;
    const double W = s.metres, H = s.heightMetres();
    constexpr int kW = 64;
    const int th = std::clamp(int(std::lround(kW * H / std::max(1e-6, W))), 4, 512);
    const uint32_t color = SnapGlowColor();
    if (th != g_face.texH || kW != g_face.texW || color != g_face.texColor) {
        const std::vector<uint8_t> px = panelswap::FaceTexture(kW, th, color);
        overlaytex::Set(g_face.overlay, px.data(), kW, th);
        g_face.texW = kW, g_face.texH = th, g_face.texColor = color;
    }
    if (std::fabs(W - g_face.width) > 1e-4) vr::VROverlay()->SetOverlayWidthInMeters(g_face.overlay, float(W)), g_face.width = W;
    vr::VROverlay()->SetOverlayCurvature(g_face.overlay, s.curve > 0 ? float(std::clamp(W / (2 * M_PI * s.curve), 0.0, 1.0)) : 0.f);
    const Mat at = Mul(p, Translation(0, 0, kLift));
    vr::VROverlay()->SetOverlayTransformAbsolute(g_face.overlay, vr::TrackingUniverseStanding, &at);
    vr::VROverlay()->SetOverlayAlpha(g_face.overlay, g_face.alpha);
    if (!g_face.shown) PinShow(g_face.overlay), g_face.shown = true;
}

}  // namespace ftvr
