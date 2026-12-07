// The bar menu's Tilt on OpenVR (#24; tiltrow.h has the rules, as decided on #6). Held, it tilts the
// panel's joined row about the edge nearest the centre row as the laser goes up or down (StartDrag's
// Drag::Tilt, UpdateDrag), the rows further out riding along; clicked or tapped, the row faces you
// again. No centre row tilts, nor has a Tilt row (TiltOffered, vrbarmenu.cpp's KindOf): the pressed panel's
// own, nor any other layout's, through a join (Sol, #52 round 1).
//   The centre panel is the pressed panel's own (GLOSSARY.md; CentrePanelsFor, vrjoins.cpp, as a swap and a
// slide go by, #52): a PC's display panel's, its PC's primary monitor's panel; the Frame's desktop screens'
// and every other's, Screen 1 (ft_layout.py's kde_arranged). Not in the room, tiltrow::CentreOf's fallback.
//   Like Rotate (vr.cpp's RollLever, ApplyRoll), the laser is read on the pressed panel's plane as it
// was at the press, so the panels turning under it never feed back into the angle (DEE-336). The
// poses go where any panel's do (`get`, so profiles and named layouts keep them); the KDE layout isn't
// asked again: it ignores tilt. Let go, the joins the tilt moved are checked (JoinsAfterMove).

#include "vrpanel.h"
#include "tiltrow.h"

#include <cmath>
#include <cstdio>
#include <cstring>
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
    double face = 0;   // the hinge panel's turn facing the head (a hold snaps to it)
    double most = 0;   // the most it has turned (under kTap when let go: a click)
};
std::map<int, Tilting> g_tilts;   // by the pressed panel

// Where a tilt left each panel it moved, and on which edge: while it's still there (nothing else moved
// it), it was left tilted, and Tilt stays offered to face it again even if its row is counted in the
// centre row since (tiltrow::TiltedAlone; #24 review: a reset is never refused for a tilted panel).
struct Left {
    tiltrow::Side side = tiltrow::Side::Centre;
    Mat pose{};
};
std::map<int, Left> g_left;

tiltrow::Tilted StillTilted() {
    tiltrow::Tilted out;
    for (auto it = g_left.begin(); it != g_left.end();) {
        const auto s = g_screens.find(it->first);
        if (s == g_screens.end() || std::memcmp(&s->second.pose, &it->second.pose, sizeof(Mat)) != 0) {
            it = g_left.erase(it);
            continue;
        }
        out[it->first] = it->second.side;
        ++it;
    }
    return out;
}

// A tilt moves panels and may break their joins: a PC's display panels' PCs get their KDE layouts again, as
// after a drag (#19). (Their rule reads tilted panels untilted, so only a broken join changes them; the Frame's
// own desktop isn't asked again: its joins' change is kept by ft-layout join.)
void PcLayoutsAfterTilt(const std::vector<int> &moved) {
    for (int i : moved) {
        const auto it = g_screens.find(i);
        if (it != g_screens.end() && !it->second.Desktop()) ArrangeAfterMove(it->second);
    }
}

// The centre panel a tilt goes by among the panels `ps` in the room, `own` the pressed panel's own.
int CentrePanel(int own, const std::vector<TiltPanel> &ps) {
    return tiltrow::CentreOf(ps, own, [](int id) {
        const auto it = g_screens.find(id);
        return it != g_screens.end() && it->second.Desktop();
    });
}

// What panel i's tilt goes by now: the head, and the panels in the room but those another hand or laser
// is moving. False: no head pose.
bool Room(int i, double eye[3], std::vector<TiltPanel> *ps) {
    Mat head;
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head)) return false;
    for (int k = 0; k < 3; ++k) eye[k] = head.m[k][3];
    for (const TiltPanel &p : RoomPanels()) {
        const auto it = g_screens.find(p.id);
        if (p.id == i || (it != g_screens.end() && it->second.drag == Drag::None)) ps->push_back(p);
    }
    return true;
}

// Panel i's tilt as it would go now: about its own centre panel's row, every layout's centre row (Screen
// 1's, each PC's primary monitor's panel's) kept flat (Sol, #52 round 1). The bar menu offers Tilt and the
// command and the hold take it by this one plan.
tiltrow::Plan<Mat> PlanFor(int i) {
    tiltrow::Plan<Mat> plan;
    double eye[3];
    std::vector<TiltPanel> ps;
    if (!Room(i, eye, &ps)) return plan.why = "no head pose", plan;
    double at[3];   // (its centre point: a swap's and a slide's, not a tilt's)
    const centrepanel::Centres centres = CentrePanelsFor(i, eye, at);
    return tiltrow::Make(ps, JoinsNow(), CentrePanel(centres.own, ps), i, eye, StillTilted(), centres);
}

void Apply(const tiltrow::Plan<Mat> &plan, double a) {
    for (const auto &[id, pose] : tiltrow::Poses(plan, a)) {
        const auto it = g_screens.find(id);
        if (it == g_screens.end() || !it->second.visible || it->second.pinned != kNone) continue;
        Screen &s = it->second;
        if (s.drag != Drag::None && s.drag != Drag::Tilt) continue;   // (a hand took it meanwhile)
        SetAbsolute(s, pose, s.universe);
        g_left[id] = {plan.side, s.pose};
    }
}

void Say(int i, const tiltrow::Plan<Mat> &plan, const char *what, double a, const char *by) {
    std::printf("screen %d: tilt %s (%s): its row %s the centre row, hinged on screen %d's %s edge, %.1f deg, %zu panel%s moved\n", i + 1, what,
                by, tiltrow::Name(plan.side), plan.hingePanel + 1, plan.side == tiltrow::Side::Above ? "bottom" : "top", a * 180 / M_PI,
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
    if (!face && plan.faceOnly) {   // (in or joined to a centre row now: only facing you again, Sol #24 round 1, #52 round 2)
        std::printf("screen %d: no tilt (%s): in or joined to a centre row, it only faces you again\n", i + 1, by);
        return Refused(why, "in or joined to a centre row: only `tilt N face`");
    }
    const double facing = tiltrow::FaceAngle(plan);
    a = tiltrow::Turn(plan, face ? facing : tiltrow::Toward(plan.side, a), facing);
    Apply(plan, a);
    Say(i, plan, face ? "facing you" : "set", a, by);
    JoinsAfterMove(plan.Ids());
    PcLayoutsAfterTilt(plan.Ids());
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
    if (!LaserPose(dev, &l) || !posemath::RayOnPlane(t.plane, l, &x, &y)) return std::printf("screen %d: no tilt: the laser isn't on it\n", i + 1), false;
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
    if (it == g_tilts.end() || !LaserPose(s.dragDevice, &l) || !posemath::RayOnPlane(it->second.plane, l, &x, &y)) return;
    Tilting &t = it->second;
    const double a = tiltrow::Angle(t.lever, y);
    if (t.plan.faceOnly) return;   // (it only faces you again, on the release: a click whatever the laser did)
    t.most = std::max(t.most, std::fabs(a));
    Apply(t.plan, tiltrow::Turn(t.plan, tiltrow::Snapped(a, t.face), t.face));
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
    PcLayoutsAfterTilt(moved);
}

bool TiltFace(int i, const char *by, std::string *why) { return Once(i, 0, true, by, why); }
bool TiltBy(int i, double towardDeg, const char *by, std::string *why) { return Once(i, towardDeg, false, by, why); }

}  // namespace ftvr
