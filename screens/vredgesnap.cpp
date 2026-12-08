// Edge snapping on OpenVR (#20; edgesnap.h has the rules, as decided on #6). A hand's move (vr.cpp's
// UpdateDrag, the hand pinch carry, UpdateToggleCarry) asks SnapMove just before SetAbsolute: the panel
// goes where the hand has it, or snapped corner to corner to a neighbour's edge within 5 cm. The drag's
// grip (dragRel, the hand carry's own pose, the carry's ray) is never changed, so the next tick starts
// from where the hand is again: the panel holds at the snap until the hand is more than 5 cm off it.
//   Let go snapped, a panel is joined (Screen::join); the layout file keeps it (`ft-layout join`, for
// profiles and the KDE layout's snap points). Its neighbour's joins to it break when it moves off them.
//   While it snaps, a short bar in the glow colour (SNAP_GLOW_COLOR, cyan by default: white is the resize
// edge's) lights on both edges at the snap point, and one on the desktop screen under a desktop screen
// at the snap point the KDE layout rule will take there (ft-layout kde-spot: SnapMove). They fade on the drop.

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
std::vector<SnapPanel> Others(int index) {
    std::vector<SnapPanel> out;
    for (auto &[i, o] : g_screens) {
        Mat p;
        if (i != index && Snappable(i, o, &p)) out.push_back(PanelOf(i, o, p));
    }
    return out;
}
// Panel `index` as it will be once dropped at p, snapped by `snapped` or not: curved at `fitted` (FitCurve's
// radius there; the drop's own, once fitted) and put back on its snap (edgesnap::Dropped). The drop keeps
// this, and its preview judges the joins to it on this, so they agree (Sol, #20 round 3).
SnapPanel DropPanel(const Screen &s, int index, const Mat &p, const edgesnap::Join &snapped, double fitted, const double head[3]) {
    const auto to = g_screens.find(snapped.to);
    Mat q;
    SnapPanel n;
    const bool on = snapped.on() && to != g_screens.end() && Snappable(snapped.to, to->second, &q);
    if (on) n = PanelOf(snapped.to, to->second, q);
    return edgesnap::Dropped(PanelOf(index, s, p), on ? &n : nullptr, snapped, head, fitted);
}

// A panel the layout file has an entry for: a desktop screen or a whole remote display (not a PC window's).
bool InLayout(const Screen &s) { return s.Desktop() || (s.remote && !IsWindowPanel(s)); }
void Log(int index, const char *what, const edgesnap::Join &j) {
    if (j.on()) std::printf("screen %d: %s %s screen %d at its %s\n", index + 1, what, edgesnap::Name(j.rel), j.to + 1, edgesnap::Name(j.point));
    else std::printf("screen %d: %s\n", index + 1, what);
    std::fflush(stdout);
}
// After panels `moved` moved: each join to one of them (and, with `own`, each of theirs) still holds if
// the panels are where it has them; one that doesn't is broken (logged `why`, added to *changed). The
// drop's (SnapDropped, the joins to it) and a tilt's (JoinsAfterMove, both ways).
void Loosen(const std::vector<int> &moved, bool own, const char *why, std::vector<int> *changed) {
    auto in = [&](int i) { return std::find(moved.begin(), moved.end(), i) != moved.end(); };
    double head[3];
    if (!HeadPoint(head)) return;   // (no head pose: nothing to judge folding by, so nothing's broken)
    for (auto &[i, o] : g_screens) {
        if (!o.join.on() || !(in(o.join.to) || (own && in(i))) || (!own && in(i))) continue;
        const auto to = g_screens.find(o.join.to);
        Mat p, q;
        if (to != g_screens.end() && ScreenPose(to->second, &p) && Snappable(i, o, &q) &&
            edgesnap::Holds(PanelOf(i, o, q), PanelOf(o.join.to, to->second, p), o.join, head))
            continue;
        o.join = {};
        Log(i, why, o.join);
        changed->push_back(i);
    }
}

// `ft-layout join N TO REL POINT` (or `N none`), for each panel the layout file has, one run for them all.
void Keep(const std::vector<int> &changed) {
    if (g_keepHeld) return g_keepWaiting.insert(g_keepWaiting.end(), changed.begin(), changed.end()), void();
    std::vector<std::string> args = {"join"};
    std::vector<int> once;
    for (int i : changed)
        if (std::find(once.begin(), once.end(), i) == once.end()) once.push_back(i);
    // (a panel put away while hidden is a remote display's, parked: in the layout file too, Sol #23 S10)
    const auto inLayout = [](int id) {
        const auto it = g_screens.find(id);
        return it != g_screens.end() ? InLayout(it->second) : ParkedJoin(id, nullptr);
    };
    for (int i : once) {
        edgesnap::Join j;
        const auto it = g_screens.find(i);
        if (it != g_screens.end()) j = it->second.join;
        if (!inLayout(i) || (it == g_screens.end() && !ParkedJoin(i, &j))) continue;
        args.push_back(std::to_string(i + 1));
        if (j.on() && inLayout(j.to)) {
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

// The KDE layout's snap point under a dragged desktop screen, for its glow: the rule itself says it
// (ft-layout kde-spot runs kde_layout with the screen where it would drop, its row included: Sol, #20),
// answering `kdespot` (SetKdeSpot). A PC's display panel asks its PC's KDE layout the same way
// (ft-layout remote pc-spot, ft_pclayout: the PC's primary monitor's panel its centre, #19). One question at a time, asked again once the screen has moved a
// centimetre or its edge snap changed.
namespace {
struct KdeAsk {
    int panel = -1;            // asked for (-1: none since the last drop)
    int64_t sentMs = -1;       // waiting for the answer since (-1: not waiting)
    Mat pose{};
    edgesnap::Join join;
    int gen = 0;               // the question's generation, said back: an answer to another isn't taken
} g_kdeAsk;
int g_kdeGen = 0;
constexpr int64_t kKdeAskMs = 1500;   // no answer by then: asked again

void AskKdeSpot(const Screen &s, int index, const Mat &snappedAt, const edgesnap::Join &j) {
    KdeAsk &a = g_kdeAsk;
    const int64_t now = NowMs();
    if (a.sentMs >= 0 && now - a.sentMs < kKdeAskMs) return;
    const Mat &p = snappedAt;
    const double moved = std::hypot(p.m[0][3] - a.pose.m[0][3], p.m[1][3] - a.pose.m[1][3], p.m[2][3] - a.pose.m[2][3]);
    if (a.sentMs < 0 && a.panel == index && a.join == j && moved < 0.01) return;   // (answered for this)
    Mat head;
    double eye[3];
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head) || !HeadPoint(eye)) return;
    const SnapPanel drop = DropPanel(s, index, p, j, FittedCurveAt(s, p, head), eye);   // (where and how it drops)
    char num[24];
    std::vector<std::string> args = {"kde-spot", std::to_string(index + 1)};
    if (!s.Desktop()) args = {"remote", "pc-spot", std::to_string(index + 1)};   // (a PC's display panel)
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) std::snprintf(num, sizeof num, "%.5f", drop.pose.m[r][c]), args.push_back(num);
    if (j.on()) args.insert(args.end(), {std::to_string(j.to + 1), edgesnap::Name(j.rel), edgesnap::Name(j.point)});
    // the joins to it that won't hold where it would drop, judged on it as the drop leaves it (its curve
    // fitted there, back on its snap: DropPanel), as the drop does (SnapDropped): broken there, so the
    // rule's answer is KDE's after the drop (Sol, #20 rounds 2 and 3)
    std::vector<std::string> broken;
    for (auto &[i, o] : g_screens) {
        Mat q;
        if (i == index || o.join.to != index || !o.join.on()) continue;
        if (!Snappable(i, o, &q) || !edgesnap::Holds(PanelOf(i, o, q), drop, o.join, eye)) broken.push_back(std::to_string(i + 1));
    }
    if (!broken.empty()) args.push_back("broken"), args.insert(args.end(), broken.begin(), broken.end());
    std::snprintf(num, sizeof num, "%.4f", drop.curve);
    args.insert(args.end(), {"curve", num});
    args.insert(args.end(), {"gen", std::to_string(++g_kdeGen)});
    RunLayout(args);
    a.panel = index, a.sentMs = now, a.pose = p, a.join = j, a.gen = g_kdeGen;
}
}  // namespace

void SnapMove(Screen &s, int index, edgesnap::Move how, Mat *p) {
    const edgesnap::Join was = s.snapNow;
    const Mat raw = *p;
    s.snapNow = {};
    double head[3];
    // over another panel's middle (a swap: vrpanelswap.cpp), no edge snap: it stays where the hand has it
    const bool overMiddle = SwapHover(s, index, how, raw), swapArmed = SwapArmed(index) >= 0;
    if (edgesnap::Snaps(how) && s.pinned == kNone && s.glueTo < 0 && !TileAnchored(index) && HeadPoint(head)) {
        edgesnap::Snap<Mat> snap;
        if (!overMiddle && edgesnap::Find(PanelOf(index, s, *p), Others(index), head, &snap)) {
            *p = snap.pose;
            s.snapNow = snap.join, s.snapRaw = raw;
        }
        // the desktop screen under a desktop screen (or a PC's display panel under one of its PC's): where
        // the KDE layout puts it, asked (its answer stays till the next); a swap armed: none (and an
        // answer on its way is late)
        if ((s.Desktop() || (s.remote && !IsWindowPanel(s))) && !swapArmed) AskKdeSpot(s, index, *p, s.snapNow);
        else s.kdeSpot = {};
        if (swapArmed) KdeSpotForget();
    } else {
        s.kdeSpot = {};
    }
    if (!(s.snapNow == was)) Log(index, s.snapNow.on() ? "snap:" : "snap: let go", s.snapNow);
}

bool SetKdeSpot(int index, const edgesnap::Join &j, int gen) {
    const auto it = g_screens.find(index);
    if (it == g_screens.end() || (j.to >= 0 && (!edgesnap::Stacked(j.rel) || !j.on()))) return false;
    // only the answer to the question waiting now, for this panel's one-hand move: one from before a drop
    // or a two-hand turn (KdeSpotForget) is late, and lights nothing
    KdeAsk &a = g_kdeAsk;
    if (a.sentMs < 0 || a.panel != index || gen != a.gen) return true;
    a.sentMs = -1;
    Screen &s = it->second;
    if (s.drag == Drag::Move && !s.turning) s.kdeSpot = j.to >= 0 ? j : edgesnap::Join{};
    return true;
}

void KdeSpotForget() { g_kdeAsk = {}; }

void SnapDropped(Screen &s, int index, const edgesnap::Join &snapped) {
    std::vector<int> changed;
    const edgesnap::Join before = s.join;
    s.join = {};
    s.snapNow = s.kdeSpot = {};
    KdeSpotForget();   // (the next drag asks afresh, without waiting on this one's answer)
    Mat p, q;
    double head[3];
    const auto to = g_screens.find(snapped.to);
    if (snapped.on() && to != g_screens.end() && Snappable(snapped.to, to->second, &q) && ScreenPose(s, &p) && HeadPoint(head)) {
        s.join = snapped;
        // on it again: the drop fitted its curve to the head's distance (FitCurve), which moves its corners
        // (DropPanel, as the preview judged it)
        const Mat at = DropPanel(s, index, p, snapped, s.curve, head).pose;
        SetAbsolute(s, at);
        PlaceChrome(s);
        Log(index, "let go, joined", s.join);
    }
    if (!(s.join == before)) changed.push_back(index);
    // the panels joined to it: still, if they're where the join has them
    Loosen({index}, false, "no longer joined: its neighbour moved", &changed);
    Keep(changed);
}

void SnapRewound(Screen &s, int index, const Mat &to) {
    Mat p = to;
    SnapMove(s, index, edgesnap::Move::HandPinch, &p);   // (the drop was a hand's: hand input's rewind)
    SetAbsolute(s, p);
}

void SnapSettle(Screen &s, int index, const Mat &to) {
    SnapRewound(s, index, to);
    const edgesnap::Join snapped = s.snapNow;
    s.snapNow = s.kdeSpot = {};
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
    if (j.to >= 0 && (!j.on() || j.to == index)) return false;
    return TakeJoin(index, j.to >= 0 ? j : edgesnap::Join{});   // (a panel put away while hidden: where it's parked, #23)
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

std::vector<SnapPanel> RoomPanels() { return Others(-1); }

void JoinsAfterMove(const std::vector<int> &moved) {
    std::vector<int> changed;
    Loosen(moved, true, "no longer joined: moved off its neighbour", &changed);
    Keep(changed);
}

// What a swap goes by (vrpanelswap.cpp): the panels a snap can go to, and how a snap sees one; the glow's colour
// (a swap's target glows in it too), and the joins kept as one snap's are.
std::vector<SnapPanel> SnapOthers(int index) { return Others(index); }
SnapPanel SnapPanelAt(int index, const Screen &s, const Mat &p) { return PanelOf(index, s, p); }
uint32_t SnapGlowColor() { return g_glowColor; }
void KeepJoins(const std::vector<int> &changed) { Keep(changed); }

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
    UpdateSwapGlow();   // (a swap's target: vrpanelswap.cpp)
}

}  // namespace ftvr
