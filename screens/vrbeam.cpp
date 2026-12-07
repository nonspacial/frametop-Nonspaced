// The touch modifiers' tinted beam (#28; option A of the touch modifiers' research, #4): while a thumb
// rests on a touch modifier and the right laser is on one of Frametop's panels, a thin beam in its colour
// (a chord's colours in turn along it) runs over SteamVR's laser from the right controller's tip to where
// that laser hits the panel. SteamVR's laser itself is never changed: with nothing touched there's no
// beam, and it's as it always was. With right Y touched (move-all, #29) it's fuchsia over either hand's
// laser on a panel move-all can be held from, so the left laser has a beam of its own then.
//   The colours are compositor.c's (touchmods.h's ft_touch_beam_of, ft_vr_touch_beam each tick); the shape
// is laserbeam.h's. One overlay a hand ("frametop.guide.beam" and "frametop.guide.beam.left": the pointer
// helper's cursor and rays pass through guides; no input method, so SteamVR's laser passes through it
// too), made the first time a beam shows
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
    int panel = -1;                // ...for its hand's laser on this panel
    std::vector<uint32_t> drawn;   // ...the ones its texture has
    bool shown = false;
    float vMax = -1, aspect = -1;  // as last set
};
TouchBeam g_beams[FT_HANDS];
const char *const kBeamKey[FT_HANDS] = {"frametop.guide.beam", "frametop.guide.beam.left"};

void HideTouchBeam(TouchBeam &b) {
    if (b.shown) PinHide(b.overlay), b.shown = false;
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

// Hand `h`'s beam, over its laser (`dev`) on `panel` (-1: none) now.
void UpdateBeam(int h, int panel, vr::TrackedDeviceIndex_t dev) {
    TouchBeam &beam = g_beams[h];
    // (the laser moved on since the colours were decided, onto a panel that may have none: none until the next)
    if (beam.want.empty() || panel < 0 || panel != beam.panel) return HideTouchBeam(beam);
    const auto it = g_screens.find(panel);
    // From the controller's pose predicted for when the frame shows, as SteamVR draws the beam on it: its
    // laser's hit from there too, so it ends on the panel through a sweep (the tick's pose left it short).
    Mat device, head;
    double hit[3];
    if (it == g_screens.end() || !it->second.visible || !PredictedPose(dev, &device) ||
        !DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head))
        return HideTouchBeam(beam);
    const Mat tipOffset = TipOffset(dev);
    if (!LaserHit(it->second, Mul(device, tipOffset), hit)) return HideTouchBeam(beam);
    const double eye[3] = {head.m[0][3], head.m[1][3], head.m[2][3]};
    const laserbeam::Placed<Mat> p = laserbeam::OnLaser<Mat>(device, tipOffset, hit, eye);
    if (!p.ok) return HideTouchBeam(beam);
    if (beam.overlay == vr::k_ulOverlayHandleInvalid) {
        if (vr::VROverlay()->CreateOverlay(kBeamKey[h], "Frametop: touch modifier beam", &beam.overlay) !=
            vr::VROverlayError_None)
            return (void)(beam.overlay = vr::k_ulOverlayHandleInvalid);
        vr::VROverlay()->SetOverlayWidthInMeters(beam.overlay, float(laserbeam::kWidth));
        vr::VROverlay()->SetOverlaySortOrder(beam.overlay, 30);   // (over the panels, their controls and glows)
        beam.drawn.clear(), beam.vMax = beam.aspect = -1;
    }
    if (beam.drawn != beam.want) {
        const std::vector<uint8_t> px = laserbeam::Texture(beam.want.data(), unsigned(beam.want.size()));
        if (overlaytex::Set(beam.overlay, px.data(), laserbeam::kTexW, laserbeam::kTexH) != vr::VROverlayError_None) {
            beam.drawn.clear();   // (no texture, or the last colours': none shown, and again next tick)
            return HideTouchBeam(beam);
        }
        beam.drawn = beam.want;
    }
    if (std::fabs(p.vMax - beam.vMax) > 1e-6f) {
        const vr::VRTextureBounds_t b = {0, 0, 1, p.vMax};
        vr::VROverlay()->SetOverlayTextureBounds(beam.overlay, &b);
        beam.vMax = p.vMax;
    }
    if (std::fabs(p.aspect - beam.aspect) > 1e-6f * p.aspect) {
        vr::VROverlay()->SetOverlayTexelAspect(beam.overlay, p.aspect);
        beam.aspect = p.aspect;
    }
    // on the controller, not in the room: SteamVR draws it with the controller's predicted pose, as its laser
    // (in the room, from this tick's poses, it trailed SteamVR's laser by centimetres through a sweep)
    vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(beam.overlay, dev, &p.pose);
    if (!beam.shown) PinShow(beam.overlay), beam.shown = true;
}

}  // namespace

// Each hand's beam where its laser is now: the right's on its touch panel (ft_vr_right_laser_panel) or on
// a move-all panel, the left's on a move-all panel (ft_vr_moveall_aim), if that's the panel its colours
// were decided for this tick. A hand with no colours (nothing touched) looks nothing up.
void UpdateTouchBeams() {
    for (int h = 0; h < FT_HANDS; ++h) {
        const int want = g_beams[h].want.empty() ? -1 : g_beams[h].panel;
        if (want >= 0 && ((h == FT_HAND_RIGHT && want == ft_vr_right_laser_panel()) || want == ft_vr_moveall_aim(h)))
            UpdateBeam(h, want, HandAimDevice(h));
        else UpdateBeam(h, -1, kNone);
    }
}

// Steam's PIN lock hides every overlay (ft_vr_poll): the beam is put away for good then, so the unlock
// doesn't show its last place and colours again before the next tick decides.
void TouchBeamLocked() {
    for (TouchBeam &b : g_beams) {
        if (b.overlay != vr::k_ulOverlayHandleInvalid) PinHide(b.overlay);
        b.shown = false;
        b.want.clear(), b.panel = -1;
    }
}

void DestroyTouchBeam() {
    for (TouchBeam &b : g_beams) {
        if (b.overlay != vr::k_ulOverlayHandleInvalid) overlaytex::Forget(b.overlay), vr::VROverlay()->DestroyOverlay(b.overlay);
        b = TouchBeam{};
    }
}

}  // namespace ftvr

extern "C" void ft_vr_touch_beam(int hand, const uint32_t *rgb, unsigned n, int panel) {
    if (hand < 0 || hand >= FT_HANDS) return;
    ftvr::TouchBeam &b = ftvr::g_beams[hand];
    if (n && rgb) b.want.assign(rgb, rgb + n);
    else b.want.clear();
    b.panel = panel;
}
