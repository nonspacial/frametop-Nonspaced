// The touch modifiers' tinted beam (#28; option A of the touch modifiers' research, #4): while a thumb
// rests on a touch modifier and the right laser is on one of Frametop's panels, a thin beam in its colour
// (a chord's colours in turn along it) runs over SteamVR's laser from the right controller's tip to where
// that laser hits the panel. SteamVR's laser itself is never changed: with nothing touched there's no
// beam, and it's as it always was.
//   The colours are compositor.c's (touchmods.h's decision, ft_vr_touch_beam each tick); the shape is
// laserbeam.h's. One overlay ("frametop.guide.beam": the pointer helper's cursor and rays pass through
// guides; no input method, so SteamVR's laser passes through it too), made the first time a beam shows
// and hidden, not destroyed, after: shown, a frame costs the laser's hit test on the panel and its
// popups (ComputeOverlayIntersection, SteamVR's own, so it ends where SteamVR's laser does, curved
// panels too) from the controller's predicted pose, its pose on the controller (SteamVR carries it with
// that predicted pose) and its texture bounds. Its texture (overlaytex, never SetOverlayRaw) changes
// only with the colours. Hidden, a frame costs nothing.
#include "vrpanel.h"
#include "vr.h"

#include "laserbeam.h"
#include "overlaytex.h"
#include "softglow.h"
#include "touchmods.h"

#include <cmath>
#include <vector>

// move-all's colour is carry-all's border's (decision #7)
static_assert(((uint32_t(softglow::kFuchsia.r) << 16) | (uint32_t(softglow::kFuchsia.g) << 8) | softglow::kFuchsia.b) ==
                  0xFF28C8u,
              "touchmods.h's move-all beam colour is carry-all's fuchsia border (softglow.h)");

namespace ftvr {
namespace {

struct TouchBeam {
    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    std::vector<uint32_t> want;    // the colours, from compositor.c (none: no beam)
    int panel = -1;                // ...for the right laser on this panel
    std::vector<uint32_t> drawn;   // ...the ones its texture has
    bool shown = false;
    float vMax = -1, aspect = -1;  // as last set
};
TouchBeam g_beam;

void HideTouchBeam() {
    if (g_beam.shown) PinHide(g_beam.overlay), g_beam.shown = false;
}

// Where the laser from `l` (its tip, pointing down -z) meets panel `s`: its content or a popup, the
// nearest. False if on neither.
bool LaserHit(const Screen &s, const Mat &l, double hit[3]) {
    vr::VROverlayIntersectionParams_t params{};
    params.eOrigin = vr::TrackingUniverseStanding;
    for (int k = 0; k < 3; ++k) params.vSource.v[k] = l.m[k][3], params.vDirection.v[k] = -l.m[k][2];
    bool found = false;
    float best = 0;
    auto test = [&](vr::VROverlayHandle_t o) {
        vr::VROverlayIntersectionResults_t r;
        if (o == vr::k_ulOverlayHandleInvalid || !vr::VROverlay()->ComputeOverlayIntersection(o, &params, &r)) return;
        if (found && r.fDistance >= best) return;
        found = true, best = r.fDistance;
        for (int k = 0; k < 3; ++k) hit[k] = r.vPoint.v[k];
    };
    test(s.overlay);
    for (const auto &[k, sub] : s.subs) test(sub.overlay);
    return found;
}

}  // namespace

void UpdateTouchBeam(int panel, vr::TrackedDeviceIndex_t dev) {
    // (the laser moved on since the colours were decided, onto a panel that may have none: none until the next)
    if (g_beam.want.empty() || panel < 0 || panel != g_beam.panel) return HideTouchBeam();
    const auto it = g_screens.find(panel);
    // From the controller's pose predicted for when the frame shows, as SteamVR draws the beam on it: its
    // laser's hit from there too, so it ends on the panel through a sweep (the tick's pose left it short).
    Mat device, head;
    double hit[3];
    if (it == g_screens.end() || !it->second.visible || !PredictedPose(dev, &device) ||
        !DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head))
        return HideTouchBeam();
    const Mat tipOffset = TipOffset(dev);
    if (!LaserHit(it->second, Mul(device, tipOffset), hit)) return HideTouchBeam();
    const double eye[3] = {head.m[0][3], head.m[1][3], head.m[2][3]};
    const laserbeam::Placed<Mat> p = laserbeam::OnLaser<Mat>(device, tipOffset, hit, eye);
    if (!p.ok) return HideTouchBeam();
    if (g_beam.overlay == vr::k_ulOverlayHandleInvalid) {
        if (vr::VROverlay()->CreateOverlay("frametop.guide.beam", "Frametop: touch modifier beam", &g_beam.overlay) !=
            vr::VROverlayError_None)
            return (void)(g_beam.overlay = vr::k_ulOverlayHandleInvalid);
        vr::VROverlay()->SetOverlayWidthInMeters(g_beam.overlay, float(laserbeam::kWidth));
        vr::VROverlay()->SetOverlaySortOrder(g_beam.overlay, 30);   // (over the panels, their controls and glows)
        g_beam.drawn.clear(), g_beam.vMax = g_beam.aspect = -1;
    }
    if (g_beam.drawn != g_beam.want) {
        const std::vector<uint8_t> px = laserbeam::Texture(g_beam.want.data(), unsigned(g_beam.want.size()));
        if (overlaytex::Set(g_beam.overlay, px.data(), laserbeam::kTexW, laserbeam::kTexH) != vr::VROverlayError_None) {
            g_beam.drawn.clear();   // (no texture, or the last colours': none shown, and again next tick)
            return HideTouchBeam();
        }
        g_beam.drawn = g_beam.want;
    }
    if (std::fabs(p.vMax - g_beam.vMax) > 1e-6f) {
        const vr::VRTextureBounds_t b = {0, 0, 1, p.vMax};
        vr::VROverlay()->SetOverlayTextureBounds(g_beam.overlay, &b);
        g_beam.vMax = p.vMax;
    }
    if (std::fabs(p.aspect - g_beam.aspect) > 1e-6f * p.aspect) {
        vr::VROverlay()->SetOverlayTexelAspect(g_beam.overlay, p.aspect);
        g_beam.aspect = p.aspect;
    }
    // on the controller, not in the room: SteamVR draws it with the controller's predicted pose, as its laser
    // (in the room, from this tick's poses, it trailed SteamVR's laser by centimetres through a sweep)
    vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(g_beam.overlay, dev, &p.pose);
    if (!g_beam.shown) PinShow(g_beam.overlay), g_beam.shown = true;
}

// Steam's PIN lock hides every overlay (ft_vr_poll): the beam is put away for good then, so the unlock
// doesn't show its last place and colours again before the next tick decides.
void TouchBeamLocked() {
    if (g_beam.overlay != vr::k_ulOverlayHandleInvalid) PinHide(g_beam.overlay);
    g_beam.shown = false;
    g_beam.want.clear(), g_beam.panel = -1;
}

void DestroyTouchBeam() {
    if (g_beam.overlay != vr::k_ulOverlayHandleInvalid)
        overlaytex::Forget(g_beam.overlay), vr::VROverlay()->DestroyOverlay(g_beam.overlay);
    g_beam = TouchBeam{};
}

}  // namespace ftvr

extern "C" void ft_vr_touch_beam(const uint32_t *rgb, unsigned n, int panel) {
    if (n && rgb) ftvr::g_beam.want.assign(rgb, rgb + n);
    else ftvr::g_beam.want.clear();
    ftvr::g_beam.panel = panel;
}
