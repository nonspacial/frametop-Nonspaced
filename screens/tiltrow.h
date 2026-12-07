// The Tilt row (#24, as decided on #6, points 8 to 11; GLOSSARY.md: centre panel, centre row, joined).
// A panel's bar menu has Tilt beside Rotate, held: moving the laser up or down tilts the panel's whole
// joined row toward you or away, about the edge nearest the centre row: a row above it hinges on its
// bottom edge, one below on its top edge. Clicked, the row faces you again. The centre row never tilts
// and has no Tilt row.
//   A row is panels joined side by side (edgesnap.h), or one panel on its own. Rows joined above or below
// the centre panel's take that side, and so on out; any other row is in the centre row when it's at the
// same height (kde_layout.py's rows: heights overlapping by an eighth of the shorter one's or more), and
// above or below it otherwise (Sides).
//   The tilt is P' = P T(H) Rx(a) T(-H) on one panel of the row, its hinge panel (the one joined toward the
// centre row, or else the one nearest the centre panel round the head), H the middle of its hinge edge
// (a curved panel's: the chord through its two corners, so the corners stay put and a thin wedge opens
// at the edge's middle; #3's research, section 5). The rest follow it along their joins: each is put
// where a snap to the one before it would put it now (edgesnap::Place, facing you about their shared
// edge), turned from there as it was from there before, so the corners stay joined and nothing jumps at
// the press. Rows further out, joined above (or below) the row that tilts, ride along the same way: they
// stay joined at its far edge and keep facing you as they did, and their own Tilt row tilts them
// further (a first guess, to revisit after testing). Panels round the head face different ways, so a
// joined neighbour can't keep its far hinge corner where it was too: only the hinge panel's hinge is fixed
// (the neighbour's far corner comes down about 13 cm at 10 degrees for 1.2 m panels 2 m away, near the
// least any turn about their shared edge allows).
//   No feedback under the laser (DEE-336): the laser's spot is read on the pressed panel's plane as it
// was at the press (posemath::RayOnPlane), and the angle is a function of that spot alone (Angle), like Rotate's knob
// (vr.cpp's RollLever, ApplyRoll). The KDE layout ignores tilt: nothing here asks for a new one.
//   M is any type with a float m[3][4] (vr::HmdMatrix34_t in vrtilt.cpp). Header only, no OpenVR, so its
// test runs anywhere (screens/tests/tiltrow-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "centrepanel.h"
#include "edgesnap.h"
#include "posemath.h"

namespace tiltrow {

constexpr double kDeadZone = 1.0 / 8;   // kde_layout.py's DEAD_ZONE: of the shorter panel's height
constexpr double kMaxDeg = posemath::kTiltMaxDeg;   // no further than this from facing you, either way (Limit)
constexpr double kSnapDeg = 2;          // within this of facing you, it faces you
constexpr double kTapDeg = 2;           // pressed and let go having turned less than this: a click (faces you),
                                        // ...or having moved the laser less than posemath::kLeverTapM along its lever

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
// The heights the panel would have untilted on that edge, Above its bottom edge, Below its top: that
// edge's corners stay where they are under any tilt on it, and the panel stands its height from them
// (kde_layout.untilted's). So a row's side, read from these, doesn't change as it tilts (#24 review: a
// loose panel tilted 60 degrees had shrunk into the centre row's heights).
template <class M>
void Untilted(const Panel<M> &p, Side side, double *lo, double *hi) {
    const double v = side == Side::Above ? -p.height / 2 : p.height / 2;
    double l[3], r[3];
    edgesnap::At(p, -p.width / 2, v, l), edgesnap::At(p, p.width / 2, v, r);
    if (side == Side::Above) *lo = std::min(l[1], r[1]), *hi = *lo + p.height;
    else *hi = std::max(l[1], r[1]), *lo = *hi - p.height;
}
// kde_layout.same_row: heights overlapping by an eighth of the shorter one's or more.
inline bool SameRow(double al, double ah, double bl, double bh) {
    return std::min(ah, bh) - std::max(al, bl) >= kDeadZone * std::min(ah - al, bh - bl);
}
template <class M>
bool SameRow(const Panel<M> &a, const Panel<M> &b) {
    double al, ah, bl, bh;
    Heights(a, &al, &ah), Heights(b, &bl, &bh);
    return SameRow(al, ah, bl, bh);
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
// (below). Any other row goes by its panel nearest the centre panel round the head (not every panel of
// it: one joined beside a row above you faces you about the shared edge, which leans toward you, so its
// far end hangs lower, into the centre row's heights), as it would stand untilted (Untilted): above, if
// stood on its bottom edge it's higher than the centre panel and not at the same height as any of the
// centre panel's joined row (SameRow); below, if hung from its top edge it's lower and not; else in the
// centre row. A tilt on its bottom edge leaves the first as it was, one on its top edge the second.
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
            auto clear = [&](Side way) {   // stood untilted that way, clear of the centre row and on that side of it
                double a, b, ql, qh;
                Untilted(*nearest, way, &a, &b);
                for (const Panel<M> &q : ps)
                    if (row.at(q.id) == row.at(centre) && (Heights(q, &ql, &qh), SameRow(a, b, ql, qh))) return false;
                return way == Side::Above ? (a + b) / 2 > mid : (a + b) / 2 < mid;
            };
            side[r] = clear(Side::Above) ? Side::Above : clear(Side::Below) ? Side::Below : Side::Centre;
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

// The centre panel a tilt pressed on a panel goes by, of the panels `ps` in the room (#52): `own`, that
// panel's own centre panel (vrjoins.cpp's CentrePanelsFor, as a swap and a slide go by: its PC's primary
// monitor's panel for a PC's display panel, else Screen 1; -1: none). Not in the room (hidden, or held by
// another hand or laser), tilt's fallback from before #52: Screen 1, then the first desktop screen that is
// (`desktop(id)`), then the first panel. (Not the other layouts' centre panels a swap's joined group goes
// on to: with Screen 1 hidden, a desktop screen's row would tilt about some PC's primary.)
template <class M, class Desktop>
int CentreOf(const std::vector<Panel<M>> &ps, int own, Desktop desktop) {
    if (own >= 0 && Get(ps, own)) return own;
    if (Get(ps, centrepanel::kScreen1)) return centrepanel::kScreen1;
    for (const Panel<M> &p : ps)
        if (desktop(p.id)) return p.id;
    return ps.empty() ? -1 : ps.front().id;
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
    int hingePanel = -1;             // the panel hinged; the rest follow it
    bool faceOnly = false;           // it may only face you again (TiltedAlone): Turn
    double hinge[3] = {};            // ...about this point of it (its own frame), along its x
    double head[3] = {};             // the head at the press
    std::vector<Step> steps;         // after the hinge panel, each after the one it's placed on
    std::map<int, Panel<M>> from;    // each moving panel as it was
    std::vector<int> Ids() const {
        std::vector<int> out = {hingePanel};
        for (const Step &s : steps) out.push_back(s.id);
        return out;
    }
};

// The hinge panel's turn (as Poses takes it) that has it facing the head about its hinge (edgesnap::Hinged,
// as a snap faces it): a click on Tilt.
template <class M>
double FaceAngle(const Plan<M> &plan) {
    if (!plan.ok) return 0;
    const Panel<M> &a = plan.from.at(plan.hingePanel);
    double at[3], axis[3], front[3], y[3], z[3], fy[3];
    edgesnap::ToWorld(a.pose, plan.hinge, at);
    posemath::Column(a.pose, 0, axis), posemath::Column(a.pose, 2, front);
    const M f = edgesnap::Hinged<M>(at, axis, true, plan.hinge, plan.head, front);
    posemath::Column(a.pose, 1, y), posemath::Column(a.pose, 2, z), posemath::Column(f, 1, fy);
    return std::atan2(posemath::Dot3(fy, z), posemath::Dot3(fy, y));
}

// Panels a tilt left tilted, and on which edge (vrtilt.cpp keeps them while they stay where it left them).
using Tilted = std::map<int, Side>;

// Panel `pressed`, in a centre row now or joined to one so its row's tilt would turn it, but left tilted by
// a tilt on edge `side` (its row changed since, a neighbour snapped to it; Sol, #52 round 2): it alone, to face you again on that edge. A reset is never refused for a
// panel that's tilted (#24 review). False: it isn't (within kSnapDeg of facing you), or it's the centre panel.
template <class M>
bool TiltedAlone(const std::vector<Panel<M>> &ps, int centre, int pressed, const Tilted &tilted, Plan<M> *plan) {
    const auto t = tilted.find(pressed);
    if (t == tilted.end() || t->second == Side::Centre || pressed == centre) return false;
    plan->side = t->second, plan->hingePanel = pressed, plan->faceOnly = true;
    Hinge(*Get(ps, pressed), plan->side, plan->hinge);
    plan->from = {{pressed, *Get(ps, pressed)}};
    plan->ok = true;
    if (std::fabs(FaceAngle(*plan)) >= Rad(kSnapDeg)) return true;
    plan->ok = plan->faceOnly = false, plan->from.clear();
    return false;
}

// Whether panel id is a centre panel: `centre`, the one a tilt goes by, or one of `centres` (every layout's:
// Screen 1 and each PC's primary monitor's panel, CentrePanelsFor's).
inline bool IsCentre(int id, int centre, const centrepanel::Centres &centres) { return id >= 0 && (id == centre || centres.Rank(id) >= 0); }

// The rows (Rows' names) of every centre panel among `ps`: every centre row in the room, which no tilt turns
// (Sol, #52 round 1: a Frame panel joined beside a PC's primary, above Screen 1, tilted the primary with it).
template <class M>
std::set<int> CentreRows(const std::vector<Panel<M>> &ps, const std::map<int, int> &row, int centre, const centrepanel::Centres &centres) {
    std::set<int> out;
    for (const Panel<M> &p : ps)
        if (IsCentre(p.id, centre, centres)) out.insert(row.at(p.id));
    return out;
}

// The tilt pressed on panel `pressed`, among the panels `ps` (those in the room that can move) joined by
// `joins`, `centre` the centre panel's id it goes by, the head at `head`; `tilted`, the panels a tilt left
// tilted; `centres`, every layout's centre panel (CentrePanelsFor's). No panel of a centre row turns, its own
// or another layout's, the rows that would ride along included: a tilt that would turn one is refused (and
// not offered: Offered is Make's ok), but a panel a tilt left tilted, in one or joined to one, may still face
// you again, alone.
template <class M>
Plan<M> Make(const std::vector<Panel<M>> &ps, const Joins &joins, int centre, int pressed, const double head[3], const Tilted &tilted = {},
             const centrepanel::Centres &centres = {}) {
    Plan<M> plan;
    for (int i = 0; i < 3; ++i) plan.head[i] = head[i];
    if (!Get(ps, pressed)) return plan.why = "not a panel in the room", plan;
    const std::map<int, Side> sides = Sides(ps, joins, centre, head);
    if (sides.empty()) return plan.why = "no centre panel in the room", plan;
    plan.side = sides.at(pressed);
    const std::map<int, int> row = Rows(ps, joins);
    const std::set<int> flat = CentreRows(ps, row, centre, centres);
    const int mine = row.at(pressed);
    // A tilt that would turn a centre row: none, but a panel a tilt left tilted (not a centre panel) still
    // faces you again, alone, whatever centre row it's in or joined to (Sol, #52 round 2). Each on a fresh
    // plan: nothing half worked out kept.
    const auto refused = [&](const char *why) {
        Plan<M> no;
        for (int i = 0; i < 3; ++i) no.head[i] = head[i];
        if (!IsCentre(pressed, centre, centres) && TiltedAlone(ps, centre, pressed, tilted, &no)) return no;
        return no.why = why, no;
    };
    if (plan.side == Side::Centre || flat.count(mine)) return refused("the centre row doesn't tilt");
    const bool up = plan.side == Side::Above;
    // The hinge panel: joined above (below) a panel of a row nearer the centre row, or else nearest the centre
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
        if (score < best - 1e-9) best = score, plan.hingePanel = p.id;
    }
    const Panel<M> &a = *Get(ps, plan.hingePanel);
    Hinge(a, plan.side, plan.hinge);
    // Out from the hinge panel along the joins: its row beside it, and rows further out above (below) it,
    // never the centre row or a row nearer it.
    std::set<int> moving = {plan.hingePanel};
    std::vector<int> todo = {plan.hingePanel};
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
    for (int id : moving)
        if (flat.count(row.at(id))) return refused("it would turn a centre row");   // (one riding along)
    for (int id : moving) plan.from[id] = *Get(ps, id);
    plan.ok = true;
    return plan;
}

// Whether Tilt is offered on panel `pressed`: Make(...).ok, one rule for the bar menu and the command (Sol,
// #52 round 1: the menu's shortcut had offered what the plan should refuse).
template <class M>
bool Offered(const std::vector<Panel<M>> &ps, const Joins &joins, int centre, int pressed, const double head[3], const Tilted &tilted = {},
             const centrepanel::Centres &centres = {}) {
    return Make(ps, joins, centre, pressed, head, tilted, centres).ok;
}

// Every moving panel's pose with the hinge panel turned by `a` (radians, about its hinge, its top toward its
// front for a > 0: a row above tilts toward you for a > 0, a row below for a < 0) from where it was.
template <class M>
std::map<int, M> Poses(const Plan<M> &plan, double a) {
    std::map<int, M> out;
    if (!plan.ok) return out;
    out[plan.hingePanel] = posemath::TurnAbout(plan.from.at(plan.hingePanel).pose, plan.hinge, posemath::RotX<M>(a));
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

// The hinge panel's turn for a tilt `towardDeg` toward the head (negative: away): its top toward its front
// above the centre row, its bottom below it.
inline double Toward(Side side, double towardDeg) { return side == Side::Below ? -Rad(towardDeg) : Rad(towardDeg); }

// ---------------------------------------------------------------- the laser

// The hold: the laser's spot went up or down from y0 (posemath::RayOnPlane, on the pressed panel's plane
// as it was at the press), and the panel turns as far round its hinge as a point `length` out from it would go along its
// arc (the panel's height, at least posemath::kLeastLever). Up turns it by a > 0 (Poses): a row above tips its
// top toward you, a row below its bottom away; down, the other way. So the laser going away from the
// centre row brings the free edge toward you, which is the way that edge looks to go from where you are
// as it comes toward you.
struct Lever {
    double y0 = 0, length = 1;
};
inline Lever MakeLever(double y0, double height) { return {y0, std::max(posemath::kLeastLever, height)}; }
inline double Angle(const Lever &l, double y) { return (y - l.y0) / l.length; }
// The hinge panel's turn `a` kept within kMaxDeg of facing you (`face`: FaceAngle, the turn that faces
// it): one limit for a hold, however many, and the command (#24 review: holds added up past 75 degrees).
inline double Limit(double a, double face) { return std::clamp(a, face - Rad(kMaxDeg), face + Rad(kMaxDeg)); }
// The turn a hold or `tilt N DEGREES` asking for `a` gets: Limit's, or none at all for a panel that may
// only face you again (Plan::faceOnly: in or joined to a centre row now, Sol #24 round 1, #52 round 2); facing you (a == face)
// it always gets.
template <class M>
double Turn(const Plan<M> &plan, double a, double face) {
    if (plan.faceOnly) return a == face ? face : 0;
    return Limit(a, face);
}
// Within kSnapDeg of facing the head (`face`: FaceAngle), facing it.
inline double Snapped(double a, double face) { return std::fabs(a - face) < Rad(kSnapDeg) ? face : a; }
// Let go having turned at most `most` (radians): a click.
inline bool Tap(const Lever &l, double most) { return most < Rad(kTapDeg) || most * l.length < posemath::kLeverTapM; }

}  // namespace tiltrow
