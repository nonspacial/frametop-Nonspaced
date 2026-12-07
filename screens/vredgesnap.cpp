// Edge snapping on OpenVR (#20; edgesnap.h has the rules, as decided on #6). A hand's move (vr.cpp's
// UpdateDrag, the hand pinch carry, UpdateToggleCarry) asks SnapMove just before SetAbsolute: the panel
// goes where the hand has it, or snapped corner to corner to a neighbour's edge within 5 cm. The drag's
// grip (dragRel, the hand carry's own pose, the carry's ray) is never changed, so the next tick starts
// from where the hand is again: the panel holds at the snap until the hand is more than 5 cm off it.
//   Let go snapped, a panel is joined (Screen::join); the layout file keeps it (`ft-layout join`, for
// profiles and the KDE layout's snap points). Its neighbour's joins to it break when it moves off them.
//   While it snaps, a short bar in the glow colour (SNAP_GLOW_COLOR, cyan by default: white is the resize
// edge's) lights on both edges at the snap point, and one on the desktop screen under a desktop screen
// at the snap point the KDE layout rule will take there (edgesnap::KdeSpot). They fade on the drop.

#include "vrpanel.h"
#include "barhit.h"
#include "overlaytex.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace ftvr {

using SnapPanel = edgesnap::Panel<Mat>;

namespace {
uint32_t g_glowColor = edgesnap::kCyan;
bool g_keepHeld = false;          // HoldJoinKeeping: changes wait in g_keepWaiting
std::vector<int> g_keepWaiting;

// What a snap can go to: a panel in the room, shown, not a tile (the tiles place their own), not glued
// to another (Steam's menu goes with its page), not on a wrist, the head or the dashboard.
bool Snappable(int i, const Screen &s, Mat *p) {
    return s.visible && s.pinned == kNone && !s.dashWait && s.glueTo < 0 && !TileAnchored(i) && ScreenPose(s, p);
}
SnapPanel PanelOf(int i, const Screen &s, const Mat &p) {
    SnapPanel o;
    o.id = i, o.pose = p, o.width = s.metres, o.height = s.heightMetres(), o.curve = s.curve;
    return o;
}
std::vector<SnapPanel> Others(int index, bool desktopOnly) {
    std::vector<SnapPanel> out;
    for (auto &[i, o] : g_screens) {
        Mat p;
        if (i != index && (!desktopOnly || o.Desktop()) && Snappable(i, o, &p)) out.push_back(PanelOf(i, o, p));
    }
    return out;
}
bool HeadAt(double out[3]) {
    Mat head;
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head)) return false;
    for (int k = 0; k < 3; ++k) out[k] = head.m[k][3];
    return true;
}
// A panel the layout file has an entry for: a desktop screen or a whole remote display (not a PC window's).
bool InLayout(const Screen &s) { return s.Desktop() || (s.remote && !IsWindowPanel(s)); }
void Log(int index, const char *what, const edgesnap::Join &j) {
    if (j.on()) std::printf("screen %d: %s %s screen %d at its %s\n", index + 1, what, edgesnap::Name(j.rel), j.to + 1, edgesnap::Name(j.point));
    else std::printf("screen %d: %s\n", index + 1, what);
    std::fflush(stdout);
}
// `ft-layout join N TO REL POINT` (or `N none`), for each panel the layout file has, one run for them all.
void Keep(const std::vector<int> &changed) {
    if (g_keepHeld) return g_keepWaiting.insert(g_keepWaiting.end(), changed.begin(), changed.end()), void();
    std::vector<std::string> args = {"join"};
    std::vector<int> once;
    for (int i : changed)
        if (std::find(once.begin(), once.end(), i) == once.end()) once.push_back(i);
    for (int i : once) {
        const auto it = g_screens.find(i);
        if (it == g_screens.end() || !InLayout(it->second)) continue;
        const edgesnap::Join &j = it->second.join;
        const auto to = g_screens.find(j.to);
        args.push_back(std::to_string(i + 1));
        if (j.on() && to != g_screens.end() && InLayout(to->second)) {
            args.push_back(std::to_string(j.to + 1));
            args.push_back(edgesnap::Name(j.rel));
            args.push_back(edgesnap::Name(j.point));
        } else {
            args.push_back("none");
        }
    }
    if (args.size() > 1) RunLayout(args);
}
}  // namespace

// The Frame desktop's centre panel for the KDE layout rule (ft_layout.arrangement): Screen 1, shown or
// hidden, if it's in the room; else the first desktop screen in the room (kde_layout.py's arrange: the
// first with a panel). Wrist-pinned and tiled ones have none.
static bool KdeCentre(SnapPanel *out) {
    for (auto &[i, o] : g_screens) {
        Mat p;
        if (o.Desktop() && o.pinned == kNone && !o.dashWait && !TileAnchored(i) && ScreenPose(o, &p)) return *out = PanelOf(i, o, p), true;
    }
    return false;
}

void SnapMove(Screen &s, int index, edgesnap::Move how, Mat *p) {
    const edgesnap::Join was = s.snapNow;
    const Mat raw = *p;
    s.snapNow = s.kdeSpot = {};
    double head[3];
    if (edgesnap::Snaps(how) && s.pinned == kNone && s.glueTo < 0 && !TileAnchored(index) && HeadAt(head)) {
        SnapPanel me = PanelOf(index, s, *p);
        edgesnap::Snap<Mat> snap;
        if (edgesnap::Find(me, Others(index, false), head, &snap)) {
            *p = snap.pose, me.pose = snap.pose;
            s.snapNow = snap.join;
        }
        // the desktop screen under a desktop screen: where the KDE layout puts it (Screen 1 the centre panel)
        SnapPanel centre;
        if (s.Desktop() && KdeCentre(&centre)) edgesnap::KdeSpot(me, Others(index, true), centre, head, s.snapNow, &s.kdeSpot);
        if (s.snapNow.on()) s.snapRaw = raw;
    }
    if (!(s.snapNow == was)) Log(index, s.snapNow.on() ? "snap:" : "snap: let go", s.snapNow);
}

void SnapDropped(Screen &s, int index, const edgesnap::Join &snapped) {
    std::vector<int> changed;
    const edgesnap::Join before = s.join;
    s.join = {};
    s.snapNow = s.kdeSpot = {};
    Mat p, q;
    double head[3];
    const auto to = g_screens.find(snapped.to);
    if (snapped.on() && to != g_screens.end() && Snappable(snapped.to, to->second, &q) && ScreenPose(s, &p) && HeadAt(head)) {
        s.join = snapped;
        // on it again: the drop fitted its curve to the head's distance (FitCurve), which moves its corners
        const Mat at = edgesnap::Place(PanelOf(index, s, p), PanelOf(snapped.to, to->second, q), snapped, head);
        SetAbsolute(s, at);
        PlaceChrome(s);
        Log(index, "let go, joined", s.join);
    }
    if (!(s.join == before)) changed.push_back(index);
    // the panels joined to it: still, if they're where the join has them
    if (ScreenPose(s, &p)) {
        const SnapPanel me = PanelOf(index, s, p);
        for (auto &[i, o] : g_screens) {
            if (i == index || o.join.to != index || !o.join.on()) continue;
            if (Snappable(i, o, &q) && edgesnap::Holds(PanelOf(i, o, q), me, o.join)) continue;
            o.join = {};
            Log(i, "no longer joined: its neighbour moved", o.join);
            changed.push_back(i);
        }
    }
    Keep(changed);
}

void SnapSettle(Screen &s, int index, const Mat &to) {
    Mat p = to;
    SnapMove(s, index, edgesnap::Move::HandPinch, &p);   // (the drop was a hand's: hand input's rewind)
    const edgesnap::Join snapped = s.snapNow;
    s.snapNow = s.kdeSpot = {};
    SetAbsolute(s, p);
    SnapDropped(s, index, snapped);
}

bool GripPose(const Screen &s, Mat *out) {
    if (s.snapNow.on()) return *out = s.snapRaw, true;
    return ScreenPose(s, out);
}

int SnappingNow() {
    for (const auto &[i, s] : g_screens)
        if (s.drag == Drag::Move && (s.snapNow.on() || s.kdeSpot.on())) return i;
    return -1;
}

std::map<int, edgesnap::Join> JoinsNow() {
    std::map<int, edgesnap::Join> out;
    for (const auto &[i, s] : g_screens)
        if (s.join.on()) out[i] = s.join;
    return out;
}

void RestoreJoins(const std::map<int, edgesnap::Join> &was) {
    std::vector<int> changed;
    for (auto &[i, s] : g_screens) {
        const auto it = was.find(i);
        const edgesnap::Join j = it == was.end() ? edgesnap::Join{} : it->second;
        if (s.join == j) continue;
        s.join = j;
        Log(i, j.on() ? "joined again" : "not joined again", j);
        changed.push_back(i);
    }
    Keep(changed);
}

void HoldJoinKeeping() { g_keepHeld = true, g_keepWaiting.clear(); }
void KeepHeldJoins() {
    g_keepHeld = false;
    std::vector<int> waiting;
    waiting.swap(g_keepWaiting);
    Keep(waiting);
}

bool SetJoin(int index, const edgesnap::Join &j) {
    const auto it = g_screens.find(index);
    if (it == g_screens.end() || (j.to >= 0 && (!j.on() || j.to == index))) return false;
    it->second.join = j.to >= 0 ? j : edgesnap::Join{};
    return true;
}

// "ok N:TO:REL:POINT ... glow N:TO:REL:POINT kde TO:REL:POINT": each join (1-based panels), then the snap
// a hand has now and the KDE layout's spot under it ("-": none).
std::string JoinsReply() {
    std::string out = "ok";
    auto join = [](const edgesnap::Join &j) {
        return std::to_string(j.to + 1) + ":" + edgesnap::Name(j.rel) + ":" + edgesnap::Name(j.point);
    };
    std::string glow = " glow -", kde = " kde -";
    for (const auto &[i, s] : g_screens)
        if (s.join.on()) out += " " + std::to_string(i + 1) + ":" + join(s.join);
    const int now = SnappingNow();   // (the one the glow shows)
    if (now >= 0) {
        const Screen &s = g_screens.at(now);
        if (s.snapNow.on()) glow = " glow " + std::to_string(now + 1) + ":" + join(s.snapNow);
        if (s.kdeSpot.on()) kde = " kde " + join(s.kdeSpot);
    }
    return out + glow + kde;
}

bool SetSnapGlowColor(const char *hex) { return barhit::Color(hex, &g_glowColor); }

// ---------------------------------------------------------------- the glow

namespace {
constexpr int kBars = 3;             // the moved panel's, its neighbour's, the KDE layout's on the panel under it
constexpr double kThick = 0.012;     // metres across
constexpr double kInset = 0.008;     // its middle in from the edge
constexpr double kLift = 0.004;      // out of the surface
constexpr float kFadeStep = 1.0f / 25;   // per tick: about a quarter of a second

struct GlowBar {
    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    int on = -1;                     // the panel it lies on (-1: none now)
    edgesnap::Bar bar;
    float alpha = 0;                 // shown
    int texW = 0;
    uint32_t texColor = 0;
    double width = 0;
    bool shown = false;
};
GlowBar g_bars[kBars];

void Place(GlowBar &g, int k) {
    const auto it = g_screens.find(g.on);
    Mat p;
    if (g.alpha <= 0 || it == g_screens.end() || !it->second.visible || !ScreenPose(it->second, &p)) {
        if (g.shown) PinHide(g.overlay), g.shown = false;
        return;
    }
    if (g.overlay == vr::k_ulOverlayHandleInvalid) {
        const std::string key = "frametop.snapglow." + std::to_string(k);
        if (vr::VROverlay()->CreateOverlay(key.c_str(), "Frametop: an edge snap's glow", &g.overlay) != vr::VROverlayError_None)
            return (void)(g.overlay = vr::k_ulOverlayHandleInvalid);
        vr::VROverlay()->SetOverlayInputMethod(g.overlay, vr::VROverlayInputMethod_None);
        vr::VROverlay()->SetOverlaySortOrder(g.overlay, 22);   // over the panels and their controls, as Quick Access' card
    }
    const int tw = std::clamp(int(std::lround(16 * g.bar.length / kThick)), 32, 256);
    if (tw != g.texW || g_glowColor != g.texColor) {
        const std::vector<uint8_t> px = edgesnap::BarTexture(tw, 16, g_glowColor);
        overlaytex::Set(g.overlay, px.data(), tw, 16);
        g.texW = tw, g.texColor = g_glowColor;
    }
    if (std::fabs(g.bar.length - g.width) > 1e-4) vr::VROverlay()->SetOverlayWidthInMeters(g.overlay, float(g.bar.length)), g.width = g.bar.length;
    Mat at = Mul(p, OnSurface(it->second, g.bar.u, g.bar.v, kLift));
    if (g.bar.vertical) at = Mul(at, posemath::RollZ<Mat>(M_PI / 2));
    vr::VROverlay()->SetOverlayTransformAbsolute(g.overlay, vr::TrackingUniverseStanding, &at);
    vr::VROverlay()->SetOverlayAlpha(g.overlay, g.alpha);
    if (!g.shown) PinShow(g.overlay), g.shown = true;
}
}  // namespace

void UpdateSnapGlow() {
    // the panel a hand has snapped now (one at a time: the first)
    const int index = SnappingNow();
    const Screen *moved = index >= 0 ? &g_screens.at(index) : nullptr;
    bool lit[kBars] = {};
    if (moved) {
        auto set = [&](int k, int on, const edgesnap::Bar &b) {
            g_bars[k].on = on, g_bars[k].bar = b, g_bars[k].alpha = 1, lit[k] = true;
        };
        const auto to = g_screens.find(moved->snapNow.to);
        if (moved->snapNow.on() && to != g_screens.end()) {
            edgesnap::Bar b[2];
            edgesnap::Bars(moved->snapNow, moved->metres, moved->heightMetres(), to->second.metres, to->second.heightMetres(), kInset, b);
            set(0, index, b[0]);
            set(1, moved->snapNow.to, b[1]);
        }
        const edgesnap::Join &k = moved->kdeSpot;
        const auto under = g_screens.find(k.to);
        if (k.on() && under != g_screens.end() && !(k.to == moved->snapNow.to && k.rel == moved->snapNow.rel && k.point == moved->snapNow.point))
            set(2, k.to, edgesnap::EdgeBar(k.rel, k.point, under->second.metres, under->second.heightMetres(), kInset));
    }
    for (int k = 0; k < kBars; ++k) {
        GlowBar &g = g_bars[k];
        if (!lit[k]) g.alpha = std::max(0.0f, g.alpha - kFadeStep);   // let go, or the snap left: it fades where it was
        if (g.on >= 0) Place(g, k);
        if (g.alpha <= 0) g.on = -1;
    }
}

}  // namespace ftvr
