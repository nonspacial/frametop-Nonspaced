// The bar menu's Tilt on OpenVR (#24; tiltrow.h has the rules, as decided on #6). Held, it tilts the
// panel's joined row about the edge nearest the centre row as the laser goes up or down (StartDrag's
// Drag::Tilt, UpdateDrag), the rows further out riding along; clicked or tapped, the row faces you
// again. The centre row has no Tilt row (TiltOffered, vrbarmenu.cpp's KindOf).
//   The centre panel is Screen 1, as on the Frame's desktop (GLOSSARY.md; ft_layout.py's kde_arranged);
// with Screen 1 not in the room, the first desktop screen that is, then the first panel that is.
//   Like Rotate (vr.cpp's RollLever, ApplyRoll), the laser is read on the pressed panel's plane as it
// was at the press, so the panels turning under it never feed back into the angle (DEE-336). The
// poses go where any panel's do (`get`, so profiles and named layouts keep them); the KDE layout isn't
// asked again: it ignores tilt. Let go, the joins the tilt moved are checked (JoinsAfterMove).

#include "vrpanel.h"
#include "tiltrow.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace ftvr {
namespace {

using TiltPanel = tiltrow::Panel<Mat>;

struct Tilting {
    tiltrow::Plan<Mat> plan;
    tiltrow::Lever lever;
    Mat plane{};       // the pressed panel as it was at the press: the laser's spot is read on its plane
    double face = 0;   // the anchor's turn facing the head (a hold snaps to it)
    double most = 0;   // the most it has turned (under kTap when let go: a click)
};
std::map<int, Tilting> g_tilts;   // by the pressed panel

int CentrePanel(const std::vector<TiltPanel> &ps) {
    for (const TiltPanel &p : ps)
        if (p.id == 0) return 0;
    for (const TiltPanel &p : ps) {
        const auto it = g_screens.find(p.id);
        if (it != g_screens.end() && it->second.Desktop()) return p.id;
    }
    return ps.empty() ? -1 : ps.front().id;
}

// Panel i's tilt as things are now: the panels in the room but those another hand or laser is moving.
tiltrow::Plan<Mat> PlanFor(int i) {
    tiltrow::Plan<Mat> plan;
    Mat head;
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head)) return plan.why = "no head pose", plan;
    const double eye[3] = {head.m[0][3], head.m[1][3], head.m[2][3]};
    std::vector<TiltPanel> ps;
    for (const TiltPanel &p : RoomPanels()) {
        const auto it = g_screens.find(p.id);
        if (p.id == i || (it != g_screens.end() && it->second.drag == Drag::None)) ps.push_back(p);
    }
    return tiltrow::Make(ps, JoinsNow(), CentrePanel(ps), i, eye);
}

void Apply(const tiltrow::Plan<Mat> &plan, double a) {
    for (const auto &[id, pose] : tiltrow::Poses(plan, a)) {
        const auto it = g_screens.find(id);
        if (it == g_screens.end() || !it->second.visible || it->second.pinned != kNone) continue;
        Screen &s = it->second;
        if (s.drag != Drag::None && s.drag != Drag::Tilt) continue;   // (a hand took it meanwhile)
        SetAbsolute(s, pose, s.universe);
    }
}

void Say(int i, const tiltrow::Plan<Mat> &plan, const char *what, double a, const char *by) {
    std::printf("screen %d: tilt %s (%s): its row %s the centre row, hinged on screen %d's %s edge, %.1f deg, %zu panel%s moved\n", i + 1, what,
                by, tiltrow::Name(plan.side), plan.anchor + 1, plan.side == tiltrow::Side::Above ? "bottom" : "top", a * 180 / M_PI,
                plan.Ids().size(), plan.Ids().size() == 1 ? "" : "s");
    std::fflush(stdout);
}

bool Refused(std::string *why, const char *what) {
    if (why) *why = what;
    return false;
}

bool Once(int i, double a, bool face, const char *by, std::string *why) {
    if (g_screens.find(i) == g_screens.end()) return Refused(why, "no such screen");
    const tiltrow::Plan<Mat> plan = PlanFor(i);
    if (!plan.ok) {
        std::printf("screen %d: no tilt (%s): %s\n", i + 1, by, plan.why);
        return Refused(why, plan.why);
    }
    if (face) a = tiltrow::FaceAngle(plan);
    else a = tiltrow::Toward(plan.side, a);
    Apply(plan, a);
    Say(i, plan, face ? "facing you" : "set", a, by);
    JoinsAfterMove(plan.Ids());
    return true;
}

}  // namespace

bool TiltOffered(int i) { return PlanFor(i).ok; }

bool TiltBegin(Screen &s, int i, vr::TrackedDeviceIndex_t dev) {
    Tilting t;
    t.plan = PlanFor(i);
    if (!t.plan.ok) return std::printf("screen %d: no tilt: %s\n", i + 1, t.plan.why), false;
    Mat l;
    double x, y;
    t.plane = t.plan.from.at(i).pose;
    if (!LaserPose(dev, &l) || !tiltrow::Spot(t.plane, l, &x, &y)) return std::printf("screen %d: no tilt: the laser isn't on it\n", i + 1), false;
    t.lever = tiltrow::MakeLever(y, s.heightMetres());
    t.face = tiltrow::FaceAngle(t.plan);
    Say(i, t.plan, "held", 0, DeviceLabel(dev).c_str());
    g_tilts[i] = t;
    return true;
}

void UpdateTilt(Screen &s, int i) {
    const auto it = g_tilts.find(i);
    Mat l;
    double x, y;
    if (it == g_tilts.end() || !LaserPose(s.dragDevice, &l) || !tiltrow::Spot(it->second.plane, l, &x, &y)) return;
    Tilting &t = it->second;
    const double a = tiltrow::Angle(t.lever, y);
    t.most = std::max(t.most, std::fabs(a));
    Apply(t.plan, tiltrow::Snapped(a, t.face));
}

bool TiltClick(int i) {
    const auto it = g_tilts.find(i);
    return it != g_tilts.end() && tiltrow::Tap(it->second.lever, it->second.most);
}

void TiltEnded(int i) {
    const auto it = g_tilts.find(i);
    if (it == g_tilts.end()) return;
    const std::vector<int> moved = it->second.plan.Ids();
    g_tilts.erase(it);
    JoinsAfterMove(moved);
}

bool TiltFace(int i, const char *by, std::string *why) { return Once(i, 0, true, by, why); }
bool TiltBy(int i, double towardDeg, const char *by, std::string *why) { return Once(i, towardDeg, false, by, why); }

}  // namespace ftvr
