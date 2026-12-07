// The Tilt row (#24, as decided on #6, points 8 to 11; GLOSSARY.md: centre panel, centre row, joined).
// A panel's bar menu has Tilt beside Rotate, held: moving the laser up or down tilts the panel's whole
// joined row toward you or away, about the edge nearest the centre row: a row above it hinges on its
// bottom edge, one below on its top edge. Clicked, the row faces you again. The centre row never tilts
// and has no Tilt row.
//   A row is panels joined side by side (edgesnap.h), or one panel on its own. Rows joined above or below
// the centre panel's take that side, and so on out; any other row is in the centre row when it's at the
// same height (kde_layout.py's rows: heights overlapping by an eighth of the shorter one's or more), and
// above or below it otherwise (Sides).
//   The tilt is P' = P T(H) Rx(a) T(-H) on one panel of the row, its anchor (the one joined toward the
// centre row, or else the one nearest the centre panel round the head), H the middle of its hinge edge
// (a curved panel's: the chord through its two corners, so the corners stay put and a thin wedge opens
// at the edge's middle; #3's research, section 5). The rest follow it along their joins: each is put
// where a snap to the one before it would put it now (edgesnap::Place, facing you about their shared
// edge), turned from there as it was from there before, so the corners stay joined and nothing jumps at
// the press. Rows further out, joined above (or below) the row that tilts, ride along the same way: they
// stay joined at its far edge and keep facing you as they did, and their own Tilt row tilts them
// further (a first guess, to revisit after testing). Panels round the head face different ways, so a
// joined neighbour can't keep its far hinge corner where it was too: only the anchor's hinge is fixed
// (the neighbour's far corner comes down about 13 cm at 10 degrees for 1.2 m panels 2 m away, near the
// least any turn about their shared edge allows).
//   No feedback under the laser (DEE-336): the laser's spot is read on the pressed panel's plane as it
// was at the press (Spot), and the angle is a function of that spot alone (Angle), like Rotate's knob
// (vr.cpp's RollLever, ApplyRoll). The KDE layout ignores tilt: nothing here asks for a new one.
//   M is any type with a float m[3][4] (vr::HmdMatrix34_t in vrtilt.cpp). Header only, no OpenVR, so its
// test runs anywhere (screens/tests/tiltrow-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "edgesnap.h"
#include "posemath.h"

namespace tiltrow {

constexpr double kDeadZone = 1.0 / 8;   // kde_layout.py's DEAD_ZONE: of the shorter panel's height
constexpr double kMaxDeg = 75;          // a hold turns it no further than this from where it was, either way
constexpr double kSnapDeg = 2;          // within this of facing you, it faces you
constexpr double kTapDeg = 2;           // pressed and let go having turned less than this: a click (faces you),
constexpr double kTapM = 0.015;         // ...or having moved the laser less than this along its lever
constexpr double kLeastLever = 0.12;    // posemath::kLeastLever: a small panel's lever no shorter

constexpr double Rad(double deg) { return deg * M_PI / 180; }

// Where a row is from the centre row.
enum class Side { Centre, Above, Below };
inline const char *Name(Side s) { return s == Side::Above ? "above" : s == Side::Below ? "below" : "in"; }

template <class M>
using Panel = edgesnap::Panel<M>;
using Joins = std::map<int, edgesnap::Join>;

template <class M>
const Panel<M> *Get(const std::vector<Panel<M>> &ps, int id) {
    for (const Panel<M> &p : ps)
        if (p.id == id) return &p;
    return nullptr;
}

// A panel's lowest and highest corner (kde_layout.wall's bottom and top).
template <class M>
void Heights(const Panel<M> &p, double *lo, double *hi) {
    *lo = 1e9, *hi = -1e9;
    for (double u : {-p.width / 2, p.width / 2})
        for (double v : {-p.height / 2, p.height / 2}) {
            double c[3];
            edgesnap::At(p, u, v, c);
            *lo = std::min(*lo, c[1]), *hi = std::max(*hi, c[1]);
        }
}
// kde_layout.same_row: heights overlapping by an eighth of the shorter one's or more.
template <class M>
bool SameRow(const Panel<M> &a, const Panel<M> &b) {
    double al, ah, bl, bh;
    Heights(a, &al, &ah), Heights(b, &bl, &bh);
    return std::min(ah, bh) - std::max(al, bl) >= kDeadZone * std::min(ah - al, bh - bl);
}

// How panel a sits on panel b when they're joined (either one's join to the other): a's join to b, or b's
// to a turned round (a snap point lines up the same corners either way). False: not joined.
inline bool Link(const Joins &joins, int a, int b, edgesnap::Join *out) {
    const auto ia = joins.find(a);
    if (ia != joins.end() && ia->second.on() && ia->second.to == b) return *out = ia->second, true;
    const auto ib = joins.find(b);
    if (ib != joins.end() && ib->second.on() && ib->second.to == a) {
        *out = {b, edgesnap::Opposite(ib->second.rel), ib->second.point};
        return true;
    }
    return false;
}

// Each panel's joined row, named by the lowest id in it: panels joined side by side are one row.
template <class M>
std::map<int, int> Rows(const std::vector<Panel<M>> &ps, const Joins &joins) {
    std::map<int, int> row;
    for (const Panel<M> &p : ps) row[p.id] = p.id;
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto &[a, j] : joins) {
            if (!j.on() || edgesnap::Stacked(j.rel) || !row.count(a) || !row.count(j.to)) continue;
            const int m = std::min(row[a], row[j.to]);
            if (row[a] != m || row[j.to] != m) row[a] = row[j.to] = m, changed = true;
        }
    }
    return row;
}

// How far round the head two points are from each other, seen from above (radians).
inline double Round(const double head[3], const double a[3], const double b[3]) {
    const double ax = a[0] - head[0], az = a[2] - head[2], bx = b[0] - head[0], bz = b[2] - head[2];
    return std::fabs(std::atan2(ax * bz - az * bx, ax * bx + az * bz));
}
template <class M>
double Round(const double head[3], const Panel<M> &a, const Panel<M> &b) {
    const double x[3] = {a.pose.m[0][3], a.pose.m[1][3], a.pose.m[2][3]}, y[3] = {b.pose.m[0][3], b.pose.m[1][3], b.pose.m[2][3]};
    return Round(head, x, y);
}

// Each panel's side of the centre row (`centre`: the centre panel's id), seen from `head`. Empty: the
// centre panel isn't among them.
//   A row joined above (below) the centre row, or above (below) a row above (below) it, is above
// (below). Any other row is in the centre row when its panel nearest the centre panel round the head
// is at the same height as one of the centre panel's joined row (SameRow), else above or below by that
// panel's height. (Not every panel of a row: one joined beside a row above you faces you about the
// shared edge, which leans toward you, so its far end hangs lower, into the centre row's heights.)
template <class M>
std::map<int, Side> Sides(const std::vector<Panel<M>> &ps, const Joins &joins, int centre, const double head[3]) {
    std::map<int, Side> out;
    const Panel<M> *c = Get(ps, centre);
    if (!c) return out;
    const std::map<int, int> row = Rows(ps, joins);
    std::map<int, Side> side = {{row.at(centre), Side::Centre}};
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto &[a, j] : joins) {
            if (!j.on() || !edgesnap::Stacked(j.rel) || !row.count(a) || !row.count(j.to) || row.at(a) == row.at(j.to)) continue;
            // a's row is j.rel of j.to's; j.to's is the other way of a's
            const struct { int of, by; edgesnap::Rel rel; } both[2] = {{row.at(a), row.at(j.to), j.rel},
                                                                      {row.at(j.to), row.at(a), edgesnap::Opposite(j.rel)}};
            for (const auto &e : both) {
                const Side want = e.rel == edgesnap::Rel::Above ? Side::Above : Side::Below;
                const auto by = side.find(e.by);
                if (side.count(e.of) || by == side.end() || (by->second != Side::Centre && by->second != want)) continue;
                side[e.of] = want, changed = true;
            }
        }
    }
    double lo, hi;
    Heights(*c, &lo, &hi);
    const double mid = (lo + hi) / 2;
    for (const Panel<M> &p : ps) {
        const int r = row.at(p.id);
        if (!side.count(r)) {
            const Panel<M> *nearest = nullptr;
            for (const Panel<M> &m : ps)
                if (row.at(m.id) == r && (!nearest || Round(head, m, *c) < Round(head, *nearest, *c) - 1e-9)) nearest = &m;
            bool level = false;
            for (const Panel<M> &q : ps) level = level || (row.at(q.id) == row.at(centre) && SameRow(*nearest, q));
            Heights(*nearest, &lo, &hi);
            side[r] = level ? Side::Centre : (lo + hi) / 2 > mid ? Side::Above : Side::Below;
        }
        out[p.id] = side.at(r);
    }
    return out;
}

// The middle of the panel's hinge edge in its own frame: its bottom edge (a row above) or its top edge (a
// row below); curved, on the chord through that edge's corners.
template <class M>
void Hinge(const Panel<M> &p, Side side, double out[3]) {
    double l[3], r[3];
    const double v = side == Side::Above ? -p.height / 2 : p.height / 2;
    edgesnap::Surface(p.curve, -p.width / 2, v, l), edgesnap::Surface(p.curve, p.width / 2, v, r);
    for (int i = 0; i < 3; ++i) out[i] = (l[i] + r[i]) / 2;
}

// One panel moving with the tilt: placed on panel `on` by `link` (link.to == on).
struct Step {
    int id = -1, on = -1;
    edgesnap::Join link;
};

// What one tilt moves, worked out at the press.
template <class M>
struct Plan {
    bool ok = false;
    const char *why = "";            // refused: why
    Side side = Side::Centre;
    int anchor = -1;                 // the panel hinged; the rest follow it
    double hinge[3] = {};            // ...about this point of it (its own frame), along its x
    double head[3] = {};             // the head at the press
    std::vector<Step> steps;         // after the anchor, each after the one it's placed on
    std::map<int, Panel<M>> from;    // each moving panel as it was
    std::vector<int> Ids() const {
        std::vector<int> out = {anchor};
        for (const Step &s : steps) out.push_back(s.id);
        return out;
    }
};

// The tilt pressed on panel `pressed`, among the panels `ps` (those in the room that can move) joined by
// `joins`, `centre` the centre panel's id, the head at `head`.
template <class M>
Plan<M> Make(const std::vector<Panel<M>> &ps, const Joins &joins, int centre, int pressed, const double head[3]) {
    Plan<M> plan;
    for (int i = 0; i < 3; ++i) plan.head[i] = head[i];
    if (!Get(ps, pressed)) return plan.why = "not a panel in the room", plan;
    const std::map<int, Side> sides = Sides(ps, joins, centre, head);
    if (sides.empty()) return plan.why = "no centre panel in the room", plan;
    plan.side = sides.at(pressed);
    if (plan.side == Side::Centre) return plan.why = "the centre row doesn't tilt", plan;
    const std::map<int, int> row = Rows(ps, joins);
    const int mine = row.at(pressed);
    const bool up = plan.side == Side::Above;
    // The anchor: joined above (below) a panel of a row nearer the centre row, or else nearest the centre
    // panel round the head; then the lower id.
    const Panel<M> *c = Get(ps, centre);
    double best = 1e9;
    for (const Panel<M> &p : ps) {
        if (row.at(p.id) != mine) continue;
        bool inward = false;
        for (const Panel<M> &q : ps) {
            edgesnap::Join l;
            if (row.at(q.id) != mine && Link(joins, p.id, q.id, &l) && l.rel == (up ? edgesnap::Rel::Above : edgesnap::Rel::Below))
                inward = true;
        }
        const double score = (inward ? 0 : 10) + Round(head, p, *c);
        if (score < best - 1e-9) best = score, plan.anchor = p.id;
    }
    const Panel<M> &a = *Get(ps, plan.anchor);
    Hinge(a, plan.side, plan.hinge);
    // Out from the anchor along the joins: its row beside it, and rows further out above (below) it,
    // never the centre row or a row nearer it.
    std::set<int> moving = {plan.anchor};
    std::vector<int> todo = {plan.anchor};
    for (size_t k = 0; k < todo.size(); ++k) {
        const int x = todo[k];
        for (const Panel<M> &q : ps) {
            edgesnap::Join l;
            if (moving.count(q.id) || !Link(joins, q.id, x, &l)) continue;
            if (edgesnap::Stacked(l.rel) && (sides.at(q.id) != plan.side || l.rel != (up ? edgesnap::Rel::Above : edgesnap::Rel::Below)))
                continue;
            moving.insert(q.id), todo.push_back(q.id);
            plan.steps.push_back({q.id, x, l});
        }
    }
    for (int id : moving) plan.from[id] = *Get(ps, id);
    plan.ok = true;
    return plan;
}

// Every moving panel's pose with the anchor turned by `a` (radians, about its hinge, its top toward its
// front for a > 0: a row above tilts toward you for a > 0, a row below for a < 0) from where it was.
template <class M>
std::map<int, M> Poses(const Plan<M> &plan, double a) {
    std::map<int, M> out;
    if (!plan.ok) return out;
    out[plan.anchor] = posemath::TurnAbout(plan.from.at(plan.anchor).pose, plan.hinge, posemath::RotX<M>(a));
    for (const Step &st : plan.steps) {
        // placed on the one before it by their join, the way it is placed on it now: the same turn about
        // their shared edge, wherever that edge has gone
        const Panel<M> &me = plan.from.at(st.id), &was = plan.from.at(st.on);
        Panel<M> now = was;
        now.pose = out.at(st.on);
        const M before = edgesnap::Place(me, was, st.link, plan.head), after = edgesnap::Place(me, now, st.link, plan.head);
        out[st.id] = posemath::Mul(posemath::Mul(after, posemath::Inverse(before)), me.pose);
    }
    return out;
}

// The anchor's turn (as Poses takes it) that has it facing the head about its hinge (edgesnap::Hinged,
// as a snap faces it): a click on Tilt.
template <class M>
double FaceAngle(const Plan<M> &plan) {
    if (!plan.ok) return 0;
    const Panel<M> &a = plan.from.at(plan.anchor);
    double at[3], axis[3], front[3], y[3], z[3], fy[3];
    edgesnap::ToWorld(a.pose, plan.hinge, at);
    posemath::Column(a.pose, 0, axis), posemath::Column(a.pose, 2, front);
    const M f = edgesnap::Hinged<M>(at, axis, true, plan.hinge, plan.head, front);
    posemath::Column(a.pose, 1, y), posemath::Column(a.pose, 2, z), posemath::Column(f, 1, fy);
    return std::atan2(posemath::Dot3(fy, z), posemath::Dot3(fy, y));
}

// The anchor's turn for a tilt `towardDeg` toward the head (negative: away): its top toward its front
// above the centre row, its bottom below it.
inline double Toward(Side side, double towardDeg) { return side == Side::Below ? -Rad(towardDeg) : Rad(towardDeg); }

// ---------------------------------------------------------------- the laser

// Where a laser (its pose: from its origin down its -z) meets the plane of pose `plane`: x right, y up,
// metres from its centre. False: along the plane, or pointing away from it. vr.cpp's RayOnPlane.
template <class M>
bool Spot(const M &plane, const M &laser, double *x, double *y) {
    const double o[3] = {laser.m[0][3], laser.m[1][3], laser.m[2][3]}, dir[3] = {-laser.m[0][2], -laser.m[1][2], -laser.m[2][2]};
    double n[3], ax[3], ay[3];
    posemath::Column(plane, 2, n), posemath::Column(plane, 0, ax), posemath::Column(plane, 1, ay);
    const double denom = posemath::Dot3(dir, n);
    if (std::fabs(denom) < 1e-4) return false;
    const double co[3] = {plane.m[0][3] - o[0], plane.m[1][3] - o[1], plane.m[2][3] - o[2]};
    const double t = posemath::Dot3(co, n) / denom;
    if (t <= 0) return false;
    const double rel[3] = {o[0] + dir[0] * t - plane.m[0][3], o[1] + dir[1] * t - plane.m[1][3], o[2] + dir[2] * t - plane.m[2][3]};
    *x = posemath::Dot3(rel, ax), *y = posemath::Dot3(rel, ay);
    return true;
}

// The hold: the laser's spot went up or down from y0 (on the pressed panel's plane as it was at the
// press), and the panel turns as far round its hinge as a point `length` out from it would go along its
// arc (the panel's height, at least kLeastLever). Up turns it by a > 0 (Poses): a row above tips its
// top toward you, a row below its bottom away; down, the other way. So the laser going away from the
// centre row brings the free edge toward you, which is the way that edge looks to go from where you are
// as it comes toward you.
struct Lever {
    double y0 = 0, length = 1;
};
inline Lever MakeLever(double y0, double height) { return {y0, std::max(kLeastLever, height)}; }
inline double Angle(const Lever &l, double y) { return std::clamp((y - l.y0) / l.length, -Rad(kMaxDeg), Rad(kMaxDeg)); }
// Within kSnapDeg of facing the head (`face`: FaceAngle), facing it.
inline double Snapped(double a, double face) { return std::fabs(a - face) < Rad(kSnapDeg) ? face : a; }
// Let go having turned at most `most` (radians): a click.
inline bool Tap(const Lever &l, double most) { return most < Rad(kTapDeg) || most * l.length < kTapM; }

}  // namespace tiltrow
