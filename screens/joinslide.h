// Placing joined panels again from the centre panel outward (GLOSSARY.md: joined, centre panel, centre row),
// for a swap (#21, panelswap.h), a resize (#22, as decided on #6 point 7) and a panel hidden or shown again
// (#23, as decided on #5 point 9: HideSlide). Each joined group is placed
// from its root, its centre panel (Screen 1, or a PC's primary monitor's panel: Centres, centrepanel.h; or,
// of a group without one, its shown panel nearest the centre point), each panel by its join to the one placed
// before it (or that one's join to it, the other way round: edgesnap::Place), so where a panel changed size
// its neighbours slide away from the centre panel to stay joined. A panel whose join still holds where it
// is stays exactly there (nothing re-faces the head).
//   Rows go first: a row of side-by-side joins is placed whole before the rows above and below it, which
// go outward from the centre row a row at a time. With `needRoom` (a resize), a row above or below rides
// along only where it has room: moved, none of its panels may come to collide with a panel it didn't
// collide with before (Collide: over it seen from the head, and near its depth somewhere there, not a panel
// far behind or in front that only lines up with it). Each row is judged on its own, inner rows first:
// where one would collide, that row and those past it stay where they were (the rows nearer the centre
// row still go), and their joins are judged like any others (Settle: those that don't hold break,
// as a drop's do: edgesnap.h). The resized panel's own rows always go.
//   A panel hidden on its own is a ghost there (Options::ghosts): placed like the others, but with no width,
// so the row closes up over it toward the centre panel, by its width past it and by half each side of a
// hidden centre panel, whose centre point stays. A panel joined above or below a ghost isn't placed from it
// (what it stood on is gone): it stays where it is, its join kept for when the ghost is shown again.
//   Settle then says which panels moved and which joins changed. Header only, no OpenVR, so its test runs
// anywhere (screens/tests/joinslide-test.cpp).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <utility>
#include <vector>

#include "centrepanel.h"
#include "edgesnap.h"

namespace joinslide {

using edgesnap::Join;

// Two panels seen from the head overlapping by no more than this (metres, at the nearer one's distance)
// only touch, as joined ones do.
constexpr double kTouch = 0.02;
// ...and they collide only where their surfaces are this near along the line from the head (metres): a
// panel further out or nearer in than that only lines up with the other.
constexpr double kDepth = 0.3;
// A join a re-placing leaves as it is: lined up this near (metres). Judging whether a join still holds
// after takes the drop's looser edgesnap::kTouch; placing takes this, so a resize of a few millimetres
// isn't left as a gap (Sol, #22).
constexpr double kAlign = 0.001;
// A ghost's width (metres): a hidden panel, as a re-placing closes its row over it (not quite none, so its
// top and bottom edges keep a direction).
constexpr double kGhost = 1e-4;

// Each panel's place in `panels` by its id.
template <class M>
std::map<int, size_t> IndexOf(const std::vector<edgesnap::Panel<M>> &panels) {
    std::map<int, size_t> at;
    for (size_t k = 0; k < panels.size(); ++k) at[panels[k].id] = k;
    return at;
}
inline bool Has(const std::vector<int> &ids, int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

template <class M>
bool SamePose(const M &a, const M &b, double tol = 1e-5) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            if (std::fabs(double(a.m[i][j]) - double(b.m[i][j])) > tol) return false;
    return true;
}

// A panel's corners seen from the head, on the plane square to `fwd` a metre out (lines stay straight
// there): false, a corner's not in front of it. A curved panel's corners are the ends of its edges'
// chords, as the snap judges them.
template <class M>
bool Seen(const edgesnap::Panel<M> &p, const double head[3], const double fwd[3], const double right[3], const double up[3], double out[4][2]) {
    const int sx[4] = {-1, 1, 1, -1}, sy[4] = {-1, -1, 1, 1};   // round it
    for (int k = 0; k < 4; ++k) {
        double c[3], d[3];
        edgesnap::At(p, sx[k] * p.width / 2, sy[k] * p.height / 2, c);
        for (int i = 0; i < 3; ++i) d[i] = c[i] - head[i];
        const double z = posemath::Dot3(d, fwd);
        if (z <= 0.05 * edgesnap::Len(d)) return false;
        out[k][0] = posemath::Dot3(d, right) / z, out[k][1] = posemath::Dot3(d, up) / z;
    }
    return true;
}
// Two panels seen from the head: a frame looking between them (fwd, right, up), each one's corner outline
// on the plane square to fwd a metre out, and the nearer one's distance. False: no telling (over 150
// degrees apart, straight above or below the head, a corner behind it).
struct View {
    double fwd[3], right[3], up[3];
    double pa[4][2], pb[4][2];
    double near = 0;
};
template <class M>
bool Look(const edgesnap::Panel<M> &a, const edgesnap::Panel<M> &b, const double head[3], View *v) {
    double da[3], db[3];
    for (int i = 0; i < 3; ++i) da[i] = a.pose.m[i][3] - head[i], db[i] = b.pose.m[i][3] - head[i];
    const double la = edgesnap::Len(da), lb = edgesnap::Len(db);
    if (la < 1e-6 || lb < 1e-6) return false;
    for (int i = 0; i < 3; ++i) v->fwd[i] = da[i] / la + db[i] / lb;
    const double lf = edgesnap::Len(v->fwd);
    if (lf < 0.5) return false;
    for (double &x : v->fwd) x /= lf;
    const double worldUp[3] = {0, 1, 0};
    edgesnap::Cross(v->fwd, worldUp, v->right);
    const double lr = edgesnap::Len(v->right);
    if (lr < 1e-6) return false;
    for (double &x : v->right) x /= lr;
    edgesnap::Cross(v->right, v->fwd, v->up);
    v->near = std::min(la, lb);
    return Seen(a, head, v->fwd, v->right, v->up, v->pa) && Seen(b, head, v->fwd, v->right, v->up, v->pb);
}
// Whether the two outlines overlap by more than `tol` (on the plane a metre out) along every one of their
// edges' normals (separating axes: both are convex).
inline bool Apart(const double pa[4][2], const double pb[4][2], double tol) {
    for (const auto *poly : {pa, pb})
        for (int k = 0; k < 4; ++k) {
            const double *p0 = poly[k], *p1 = poly[(k + 1) % 4];
            double n[2] = {p0[1] - p1[1], p1[0] - p0[0]};
            const double ln = std::hypot(n[0], n[1]);
            if (ln < 1e-9) continue;
            n[0] /= ln, n[1] /= ln;
            double amin = 1e9, amax = -1e9, bmin = 1e9, bmax = -1e9;
            for (int q = 0; q < 4; ++q) {
                const double x = pa[q][0] * n[0] + pa[q][1] * n[1], y = pb[q][0] * n[0] + pb[q][1] * n[1];
                amin = std::min(amin, x), amax = std::max(amax, x), bmin = std::min(bmin, y), bmax = std::max(bmax, y);
            }
            if (std::min(amax, bmax) - std::max(amin, bmin) <= tol) return true;   // apart, or only touching, along it
        }
    return false;
}
// Whether point (x, y) is inside a convex outline (either way round).
inline bool Inside(const double poly[4][2], double x, double y) {
    int sign = 0;
    for (int k = 0; k < 4; ++k) {
        const double *p0 = poly[k], *p1 = poly[(k + 1) % 4];
        const double c = (p1[0] - p0[0]) * (y - p0[1]) - (p1[1] - p0[1]) * (x - p0[0]);
        const int s = c > 1e-12 ? 1 : c < -1e-12 ? -1 : 0;
        if (s && sign && s != sign) return false;
        if (s) sign = s;
    }
    return true;
}

// Whether a and b overlap seen from the head, by more than `touch` (metres, at the nearer one's
// distance) every way.
template <class M>
bool Overlap(const edgesnap::Panel<M> &a, const edgesnap::Panel<M> &b, const double head[3], double touch = kTouch) {
    View v;
    return Look(a, b, head, &v) && !Apart(v.pa, v.pb, touch / std::max(0.1, v.near));
}

// How far from the head, along `ray` (a unit direction), it meets panel p's surface: its plane, then
// (curved) the surface's depth where that lands, once more. Negative: it doesn't, in front of the head.
template <class M>
double DepthAlong(const edgesnap::Panel<M> &p, const double head[3], const double ray[3]) {
    double h[3], r[3];
    edgesnap::ToLocal(p.pose, head, h);
    for (int j = 0; j < 3; ++j) r[j] = p.pose.m[0][j] * ray[0] + p.pose.m[1][j] * ray[1] + p.pose.m[2][j] * ray[2];
    if (std::fabs(r[2]) < 1e-6) return -1;
    double z = 0, t = -1;
    for (int k = 0; k < 2; ++k) {   // the plane z = 0, then the curve's z where the ray met it
        t = (z - h[2]) / r[2];
        if (p.curve > 0) {
            const double x = std::clamp(h[0] + t * r[0], -p.curve * 0.999, p.curve * 0.999);
            z = p.curve - std::sqrt(p.curve * p.curve - x * x);
        }
    }
    return t;
}

// Outline `poly` clipped to the convex outline `clip` (Sutherland-Hodgman): where the two overlap.
inline std::vector<std::array<double, 2>> Clip(const double poly[4][2], const double clip[4][2]) {
    std::vector<std::array<double, 2>> out;
    for (int k = 0; k < 4; ++k) out.push_back({poly[k][0], poly[k][1]});
    double area = 0;   // clip's way round
    for (int k = 0; k < 4; ++k) area += clip[k][0] * clip[(k + 1) % 4][1] - clip[(k + 1) % 4][0] * clip[k][1];
    const double way = area >= 0 ? 1 : -1;
    for (int k = 0; k < 4 && !out.empty(); ++k) {
        const double *c0 = clip[k], *c1 = clip[(k + 1) % 4];
        const auto side = [&](const std::array<double, 2> &p) { return way * ((c1[0] - c0[0]) * (p[1] - c0[1]) - (c1[1] - c0[1]) * (p[0] - c0[0])); };
        std::vector<std::array<double, 2>> in;
        in.swap(out);
        for (size_t i = 0; i < in.size(); ++i) {
            const auto &p = in[i], &q = in[(i + 1) % in.size()];
            const double sp = side(p), sq = side(q);
            if (sp >= 0) out.push_back(p);
            if ((sp >= 0) != (sq >= 0)) {
                const double t = sp / (sp - sq);
                out.push_back({p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])});
            }
        }
    }
    return out;
}

// Whether a and b collide: they overlap seen from the head (Overlap), and somewhere in where they do their
// surfaces are within `depth` of each other along the line from the head. The lines go through where the
// two outlines overlap (Clip): its corners and the middles of its sides (a hair in from them), its middle,
// and a kGrid by kGrid grid over it, the nearest taken. One line alone misses a panel turned so its near
// side comes close elsewhere, and a grid over their shared bounds misses a thin wedge in a corner of them
// (Sol, #22). One far behind the other only lines up with it.
constexpr int kGrid = 7;
template <class M>
bool Collide(const edgesnap::Panel<M> &a, const edgesnap::Panel<M> &b, const double head[3], double depth = kDepth) {
    View v;
    if (!Look(a, b, head, &v) || Apart(v.pa, v.pb, kTouch / std::max(0.1, v.near))) return false;
    const std::vector<std::array<double, 2>> both = Clip(v.pa, v.pb);
    if (both.empty()) return false;
    double mid[2] = {0, 0}, lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9};
    for (const auto &p : both)
        for (int x = 0; x < 2; ++x) mid[x] += p[x] / both.size(), lo[x] = std::min(lo[x], p[x]), hi[x] = std::max(hi[x], p[x]);
    std::vector<std::array<double, 2>> at = {{mid[0], mid[1]}};
    constexpr double kIn = 0.02;   // (a hair in from its edge, toward its middle)
    for (size_t i = 0; i < both.size(); ++i) {
        const auto &p = both[i], &q = both[(i + 1) % both.size()];
        at.push_back({p[0] + kIn * (mid[0] - p[0]), p[1] + kIn * (mid[1] - p[1])});
        const double m[2] = {(p[0] + q[0]) / 2, (p[1] + q[1]) / 2};
        at.push_back({m[0] + kIn * (mid[0] - m[0]), m[1] + kIn * (mid[1] - m[1])});
    }
    for (int i = 0; i < kGrid; ++i)
        for (int k = 0; k < kGrid; ++k) {
            const double x = lo[0] + (hi[0] - lo[0]) * (0.02 + 0.96 * i / (kGrid - 1)), y = lo[1] + (hi[1] - lo[1]) * (0.02 + 0.96 * k / (kGrid - 1));
            if (Inside(v.pa, x, y) && Inside(v.pb, x, y)) at.push_back({x, y});
        }
    double nearest = 1e9;
    for (const auto &p : at) {
        double ray[3];
        for (int j = 0; j < 3; ++j) ray[j] = v.fwd[j] + p[0] * v.right[j] + p[1] * v.up[j];
        const double len = edgesnap::Len(ray);
        for (double &r : ray) r /= len;
        const double ta = DepthAlong(a, head, ray), tb = DepthAlong(b, head, ray);
        if (ta > 0 && tb > 0) nearest = std::min(nearest, std::fabs(ta - tb));
    }
    return nearest <= depth;
}

// A panel's turn about the edge it's joined by (its own x stacked, its y side by side) from the pose `facing`
// (edgesnap::Place's, facing the head) to `p`: a row's tilt (tiltrow.h), radians, a row above's top
// toward its front for > 0.
template <class M>
double EdgeTurn(const M &facing, const M &p, bool stacked) {
    double r[3][3];   // p's axes in facing's frame
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r[i][j] = facing.m[0][i] * p.m[0][j] + facing.m[1][i] * p.m[1][j] + facing.m[2][i] * p.m[2][j];
    return stacked ? std::atan2(r[2][1], r[1][1]) : std::atan2(r[0][2], r[2][2]);
}
// `facing` turned by `a` (EdgeTurn's) about its own point `e` (where it meets its neighbour's snap point:
// the shared edge's line through it stays).
template <class M>
M Turned(const M &facing, const double e[3], bool stacked, double a) {
    if (std::fabs(a) < 1e-9) return facing;
    if (stacked) return posemath::TurnAbout(facing, e, posemath::RotX<M>(a));
    M turn = posemath::Identity<M>();
    turn.m[0][0] = turn.m[2][2] = float(std::cos(a)), turn.m[0][2] = float(std::sin(a)), turn.m[2][0] = float(-std::sin(a));
    return posemath::TurnAbout(facing, e, turn);
}

// The centre panels a re-placing goes by (GLOSSARY.md: centre panel; centrepanel.h): each joined group's
// root is the first of them it holds, and a group holding none goes by its panel nearest the centre point
// (own's). So a PC's row goes from that PC's primary monitor's panel and the Frame's desktop from Screen 1,
// in one swap or slide (#50).
using centrepanel::Centres;

template <class M>
struct Options {
    std::vector<int> movers;  // the panels resized (two, a grab between them): placed again on their joins even
                              // where they hold (with their turns from facing kept), and their own rows always go
    bool needRoom = false;    // rows above and below ride along only where their own row has room
    std::vector<int> goes;    // panels whose rows always go, as movers' do, but left where their joins hold
                              // (one shown again: #23)
    // Each panel as it was before the change, where that isn't how it comes in (a resized panel before its
    // resize; a swapped one, the other as it was): what its turn from facing is measured on.
    std::map<int, edgesnap::Panel<M>> before;
    // Panels hidden on their own (#23), where they were last shown: ghosts of no width (kGhost), so the row
    // closes up over them. Nothing is placed above or below one from it, and none holds a row back.
    std::vector<int> ghosts;
};

// The joined groups of `starts` placed again outward from their roots (above): the first of `centres` in
// the group, else its panel nearest the centre point `c` (not a ghost, but the one hidden now: #23). Moves the panels in `panels` (those in the room)
// and gives back the ones that stayed for want of room. A panel placed again keeps its turn from facing
// about the shared edge (EdgeTurn: a tilted row stays tilted, #24), as it was on its neighbour before the
// change; where that join didn't hold before (it's new: a swap's), it faces the head.
template <class M>
std::vector<int> Outward(std::vector<edgesnap::Panel<M>> &panels, const std::map<int, Join> &joins, const std::vector<int> &starts,
                         const Centres &centres, const double c[3], const double head[3], const Options<M> &o = {}) {
    std::map<int, size_t> at = IndexOf(panels);
    std::map<int, double> width;   // the ghosts' own widths, put back at the end
    for (auto &p : panels)
        if (Has(o.ghosts, p.id)) width[p.id] = p.width, p.width = kGhost;
    std::map<int, M> was;
    for (const auto &p : panels) was[p.id] = p.pose;
    std::map<int, edgesnap::Panel<M>> then;   // as they were: what each one's turn is measured on
    for (const auto &p : panels) then[p.id] = p;
    for (const auto &[id, p] : o.before) then[id] = p;
    std::map<int, std::vector<int>> near;
    for (const auto &[owner, j] : joins)
        if (j.on() && at.count(owner) && at.count(j.to)) near[owner].push_back(j.to), near[j.to].push_back(owner);
    // v's join to u (or u's to v, turned round), and whether it holds where they are
    const auto link = [&](int u, int v, Join *j, bool *holds) {
        const auto jv = joins.find(v), ju = joins.find(u);
        if (jv != joins.end() && jv->second.on() && jv->second.to == u) {
            *j = jv->second, *holds = edgesnap::Holds(panels[at[v]], panels[at[u]], *j, head, kAlign);
            return true;
        }
        if (ju != joins.end() && ju->second.on() && ju->second.to == v) {
            *j = {u, edgesnap::Opposite(ju->second.rel), ju->second.point};
            *holds = edgesnap::Holds(panels[at[u]], panels[at[v]], ju->second, head, kAlign);
            return true;
        }
        return false;
    };
    const auto place = [&](int u, int v, const Join &j, bool holds) {
        if (holds && !Has(o.movers, v)) return;
        const bool stacked = edgesnap::Stacked(j.rel);
        const edgesnap::Panel<M> &tv = then.at(v), &tu = then.at(u);
        const double turn = edgesnap::Holds(tv, tu, j, head) ? EdgeTurn(edgesnap::Place(tv, tu, j, head), tv.pose, stacked) : 0;
        double e[3];
        edgesnap::MovedPoint(panels[at[v]], j.rel, j.point, e);
        panels[at[v]].pose = Turned(edgesnap::Place(panels[at[v]], panels[at[u]], j, head), e, stacked, turn);
    };
    // each row reached across a stacked join is a unit, with the rows past it (a unit's parent: the unit
    // it was reached from; -1, a root's rows)
    std::vector<int> parent;
    std::map<int, int> unitOf;
    std::map<int, bool> placed;
    for (int start : starts) {
        if (!at.count(start) || placed[start]) continue;
        std::vector<int> group = {start};
        std::map<int, bool> in = {{start, true}};
        for (size_t k = 0; k < group.size(); ++k)
            for (int n : near[group[k]])
                if (!in[n]) in[n] = true, group.push_back(n);
        int root = -1;
        for (int id : group)
            if (centres.Rank(id) >= 0 && (root < 0 || centres.Rank(id) < centres.Rank(root))) root = id;
        // of a group without a centre panel, its panel nearest the centre point; a ghost only if it's the one
        // hidden now, or there's none else: where it was last shown isn't where the closed row has it, so it
        // never anchors a later resize or swap (Sol, #23 round 4)
        double rootD = 0;
        for (const bool ghostsToo : {false, true}) {
            if (root >= 0) break;
            for (int id : group) {
                if (!ghostsToo && Has(o.ghosts, id) && !Has(o.movers, id)) continue;
                const M &p = panels[at[id]].pose;
                const double d = std::hypot(p.m[0][3] - c[0], p.m[1][3] - c[1], p.m[2][3] - c[2]);
                if (root < 0 || d < rootD - 1e-9 || (d <= rootD + 1e-9 && id < root)) root = id, rootD = d;
            }
        }
        placed[root] = true, unitOf[root] = int(parent.size()), parent.push_back(-1);
        std::deque<int> row = {root};
        std::deque<std::pair<int, int>> across;   // stacked joins out to the next rows, (from, to)
        while (!row.empty() || !across.empty()) {
            if (row.empty()) {   // this row's done: the next row out
                const auto [u, v] = across.front();
                across.pop_front();
                Join j;
                bool holds = false;
                if (placed[v] || !link(u, v, &j, &holds)) continue;
                place(u, v, j, holds);
                placed[v] = true, unitOf[v] = int(parent.size()), parent.push_back(unitOf[u]);
                row.push_back(v);
                continue;
            }
            const int u = row.front();
            row.pop_front();
            for (int v : near[u]) {
                Join j;
                bool holds = false;
                if (placed[v] || !link(u, v, &j, &holds)) continue;
                if (edgesnap::Stacked(j.rel)) {
                    if (!Has(o.ghosts, u)) across.push_back({u, v});   // (above or below a ghost: it stays)
                    continue;
                }
                place(u, v, j, holds);
                placed[v] = true, unitOf[v] = unitOf[u];
                row.push_back(v);
            }
        }
    }
    std::vector<int> stayed;
    const auto restoreWidths = [&] {
        for (auto &p : panels)
            if (width.count(p.id)) p.width = width[p.id];
    };
    if (!o.needRoom) return restoreWidths(), stayed;
    // a unit's panels: its rows and those past it
    const auto within = [&](int id, int unit) {
        for (int u = unitOf.count(id) ? unitOf[id] : -1; u >= 0; u = parent[u])
            if (u == unit) return true;
        return false;
    };
    std::vector<bool> keep(parent.size(), false);   // never held back: a root's rows, the resized panel's
    for (size_t u = 0; u < parent.size(); ++u) {
        keep[u] = parent[u] < 0;
        for (const auto *list : {&o.movers, &o.goes})
            for (int m : *list) keep[u] = keep[u] || (unitOf.count(m) && within(m, int(u)));
    }
    // each row against what's in its own way, inner rows first (a unit's parent is numbered before it): one
    // with no room stays, with the rows past it; the rows nearer the centre row go on as they were (Sol, #22)
    std::vector<bool> held(parent.size(), false);
    for (bool again = true; again;) {
        again = false;
        for (size_t u = 0; u < parent.size(); ++u) {
            if (keep[u] || held[u]) continue;
            std::vector<size_t> own, others;
            bool moved = false;
            for (size_t k = 0; k < panels.size(); ++k) {
                if (width.count(panels[k].id)) continue;   // (a ghost holds nothing back)
                const bool in = unitOf.count(panels[k].id) && unitOf[panels[k].id] == int(u);
                (in ? own : others).push_back(k);
                moved = moved || (in && !SamePose(panels[k].pose, was[panels[k].id]));
            }
            if (!moved) continue;
            bool fits = true;
            for (size_t a : own)
                for (size_t b : others) {
                    if (!fits) break;
                    edgesnap::Panel<M> a0 = panels[a], b0 = panels[b];
                    a0.pose = was[a0.id], b0.pose = was[b0.id];
                    fits = !Collide(panels[a], panels[b], head) || Collide(a0, b0, head);
                }
            if (fits) continue;
            for (size_t k = 0; k < panels.size(); ++k)   // no room: it stays, and the rows past it
                if (within(panels[k].id, int(u))) {
                    const int id = panels[k].id;
                    if (unitOf.count(id)) held[unitOf[id]] = true;
                    if (!SamePose(panels[k].pose, was[id])) panels[k].pose = was[id], stayed.push_back(id);
                }
            again = true;   // (back where it was, it may be in another row's way)
        }
    }
    std::sort(stayed.begin(), stayed.end());
    restoreWidths();
    return stayed;
}

// `room` with the panels hidden on their own (`hidden`, where they were last shown) added after it as ghosts
// (o->ghosts, #23), so a resize, a swap or a hide's slide closes the row over them; one shown after all, in
// `room` already, isn't. Shown() is the room without them again, for Settle.
template <class M>
std::vector<edgesnap::Panel<M>> WithGhosts(std::vector<edgesnap::Panel<M>> room, const std::vector<edgesnap::Panel<M>> &hidden, Options<M> *o) {
    const std::map<int, size_t> at = IndexOf(room);
    for (const auto &h : hidden)
        if (!at.count(h.id)) room.push_back(h), o->ghosts.push_back(h.id);
    return room;
}
template <class M>
std::vector<edgesnap::Panel<M>> Shown(const std::vector<edgesnap::Panel<M>> &room, const Options<M> &o) {
    std::vector<edgesnap::Panel<M>> out;
    for (const auto &p : room)
        if (!Has(o.ghosts, p.id)) out.push_back(p);
    return out;
}
// ...and of panel ids (a re-placing's `stayed`), those not ghosts.
template <class M>
std::vector<int> Shown(const std::vector<int> &ids, const Options<M> &o) {
    std::vector<int> out;
    for (int id : ids)
        if (!Has(o.ghosts, id)) out.push_back(id);
    return out;
}

// What a re-placing did.
template <class M>
struct Placed {
    bool ok = false;
    std::map<int, M> poses;                  // the panels that move, where to
    std::map<int, Join> joins;               // every join after (a panel not in it: not joined)
    std::vector<int> changed;                // the panels whose join changed
    std::map<int, Join> deferred;            // joins with an end not in the room, touched: to judge once both are shown
    std::vector<int> stayed;                 // panels left where they were for want of room (Outward's)
};

// Which panels moved (from `was`; those in `always` whatever), and the joins judged: `after`'s joins of a
// panel that moved (or in `touched`), or to one, that don't hold where they are now (edgesnap::Holds, seen
// from `head`) break; one with an end not in the room is kept, to judge once both are shown (deferred);
// `changed`, against `before`.
template <class M>
Placed<M> Settle(const std::vector<edgesnap::Panel<M>> &panels, const std::map<int, M> &was, const std::map<int, Join> &before,
                 std::map<int, Join> after, const std::vector<int> &always, const std::vector<int> &touched, const double head[3]) {
    Placed<M> out;
    std::map<int, size_t> at = IndexOf(panels);
    std::map<int, bool> moved;
    for (const auto &p : panels) {
        const auto w = was.find(p.id);
        if (Has(always, p.id) || w == was.end() || !SamePose(p.pose, w->second)) out.poses[p.id] = p.pose, moved[p.id] = true;
    }
    for (auto it = after.begin(); it != after.end();) {
        const int owner = it->first;
        const Join &j = it->second;
        const bool touch = moved[owner] || moved[j.to] || Has(touched, owner) || Has(touched, j.to);
        const bool unseen = !at.count(owner) || !at.count(j.to);
        if (touch && unseen) out.deferred[owner] = j;
        const bool holds = unseen || edgesnap::Holds(panels[at[owner]], panels[at[j.to]], j, head);
        it = touch && !holds ? after.erase(it) : std::next(it);
    }
    out.joins = std::move(after);
    std::map<int, bool> seen;
    for (const auto &[owner, j] : before)
        if (j.on()) seen[owner] = true;
    for (const auto &[owner, j] : out.joins) seen[owner] = true;
    for (const auto &[owner, _] : seen) {
        const auto x = before.find(owner), y = out.joins.find(owner);
        const Join b = x != before.end() && x->second.on() ? x->second : Join{}, a = y != out.joins.end() ? y->second : Join{};
        if (!(b == a)) out.changed.push_back(owner);
    }
    out.ok = true;
    return out;
}

// Panels `movers` resized together (#22: one, or both of a grab between two): `panels` the panels in the
// room, each resized one at its new size where the resize left it; `joins` every panel's join; `centres` the
// centre panels (Centres: own, the resized panel's), `centreAt` own's centre point when it isn't in `panels`
// (hidden); `before`, each resized one as it was before the resize (its pose and size; one not in it: as it
// comes in). Their joined groups placed again from their centre panels outward in one go, each on its join
// too (where it's not the root), with its turn from facing as it was (a tilted row stays tilted), measured
// on all of them as they were together (Sol, #22 round 2), rows above and below riding along where their
// row has room. Not joined to a panel in the room: nothing moves. `hidden`: the panels hidden on their own,
// ghosts the row closes over (WithGhosts, #23), their joins kept.
template <class M>
Placed<M> Resized(std::vector<edgesnap::Panel<M>> panels, const std::map<int, Join> &joins, const std::vector<int> &movers,
                  const Centres &centres, const double centreAt[3], const double head[3],
                  const std::map<int, edgesnap::Panel<M>> &before = {}, const std::vector<edgesnap::Panel<M>> &hidden = {}) {
    std::map<int, M> was;
    double c[3] = {centreAt[0], centreAt[1], centreAt[2]};
    for (const auto &p : panels) {
        was[p.id] = p.pose;
        if (p.id == centres.own)
            for (int i = 0; i < 3; ++i) c[i] = p.pose.m[i][3];
    }
    Options<M> o;
    for (int m : movers)
        if (was.count(m) && !Has(o.movers, m)) o.movers.push_back(m);
    if (o.movers.empty()) return {};
    std::map<int, Join> on;
    for (const auto &[owner, j] : joins)
        if (j.on()) on[owner] = j;
    o.needRoom = true;
    for (const auto &[id, p] : before)
        if (Has(o.movers, id)) o.before[id] = p, o.before[id].id = id;
    std::vector<edgesnap::Panel<M>> room = WithGhosts(panels, hidden, &o);
    const std::vector<int> stayed = Outward(room, on, o.movers, centres, c, head, o);
    Placed<M> out = Settle(Shown(room, o), was, joins, on, {}, o.movers, head);
    out.stayed = Shown(stayed, o);
    return out;
}
// ...one panel resized.
template <class M>
Placed<M> Resized(const std::vector<edgesnap::Panel<M>> &panels, const std::map<int, Join> &joins, int mover, const Centres &centres,
                  const double centreAt[3], const double head[3], const edgesnap::Panel<M> *before = nullptr) {
    std::map<int, edgesnap::Panel<M>> b;
    if (before) b[mover] = *before;
    return Resized(panels, joins, std::vector<int>{mover}, centres, centreAt, head, b);
}

// Panel `id` hidden on its own (`shown` false), or shown again (true) (#23, as decided on #5 point 9): its
// joined group placed again from its centre panel outward (Outward), every panel hidden on its own a ghost
// (Options::ghosts), so hiding one closes its row up toward the centre panel and showing it opens the row
// back out; the centre panel hidden, its centre point stays and both sides close in by half its width. Rows
// above and below ride along where their own row has room (else they stay, their joins judged); the row
// of the panel hidden or shown always goes. A panel standing on a hidden one stays where it is.
//   `panels`: the shown panels in the room (`id` among them when shown); `hidden`: each panel hidden on its
// own where it was last shown (`id` among them when hidden), which nothing here moves; `centres`, `centreAt`:
// Resized's. A row tilted (#24) stays tilted: each panel keeps its turn from facing about the edge it's
// joined by, measured on the hidden panel as it was (hiding) or as the closed row has it (showing), so a
// show puts back exactly what the hide moved, wherever the head is. The joins with a hidden end are kept (Settle's deferred: each is judged when that panel is
// shown again, by its own HideSlide). `id` in neither: nothing (not ok).
template <class M>
Placed<M> HideSlide(std::vector<edgesnap::Panel<M>> panels, const std::vector<edgesnap::Panel<M>> &hidden, const std::map<int, Join> &joins,
                    int id, bool shown, const Centres &centres, const double centreAt[3], const double head[3]) {
    std::map<int, M> was;
    for (const auto &p : panels) was[p.id] = p.pose;
    std::map<int, Join> on;
    for (const auto &[owner, j] : joins)
        if (j.on()) on[owner] = j;
    Options<M> o;
    o.needRoom = true;
    // hidden, its ghost is placed in any case; shown again, it stays where its join holds (it comes back
    // where it was) and only its row always goes
    (shown ? o.goes : o.movers) = {id};
    std::vector<edgesnap::Panel<M>> room = WithGhosts(panels, hidden, &o);
    bool self = false;
    for (const auto &p : room)
        if (p.id == id && shown != Has(o.ghosts, id)) {
            self = true;
            if (!shown) o.before[id] = p;   // (its neighbours' turns: on it as it was)
        }
    if (!self) return {};
    double c[3] = {centreAt[0], centreAt[1], centreAt[2]};
    for (const auto &p : room)
        if (p.id == centres.own)
            for (int i = 0; i < 3; ++i) c[i] = p.pose.m[i][3];
    if (shown) {
        // its neighbours' turns from facing, measured on it as the closed row has it (a ghost where it was
        // placed then), so showing it puts each back exactly as hiding it found it, wherever the head is
        // (the Frame proof of #23: the head 1.6 m off the arc's centre, a slid panel came back turned)
        std::vector<edgesnap::Panel<M>> closed = room;
        Options<M> d;
        d.ghosts = o.ghosts, d.ghosts.push_back(id);
        Outward(closed, on, {id}, centres, c, head, d);
        for (auto p : closed)
            if (p.id == id) p.width = kGhost, o.before[id] = p;
    }
    const std::vector<int> stayed = Outward(room, on, {id}, centres, c, head, o);
    Placed<M> out = Settle(Shown(room, o), was, joins, on, {}, {id}, head);
    out.stayed = Shown(stayed, o);
    return out;
}

// The joins a swap or a resize left to judge (Placed::deferred), judged once both their ends are in
// `shown` by the same rule (edgesnap::Holds, seen from `head`): those that don't hold are returned, to break; each judged
// leaves `deferred`. One whose join in `joins` isn't the one deferred any more (a drop, a profile since)
// leaves it unjudged.
template <class M>
std::vector<int> Judge(const std::vector<edgesnap::Panel<M>> &shown, const std::map<int, Join> &joins, std::map<int, Join> &deferred,
                       const double head[3]) {
    std::map<int, const edgesnap::Panel<M> *> by;
    for (const auto &p : shown) by[p.id] = &p;
    std::vector<int> broken;
    for (auto it = deferred.begin(); it != deferred.end();) {
        const auto j = joins.find(it->first);
        if (j == joins.end() || !(j->second == it->second)) {
            it = deferred.erase(it);
            continue;
        }
        const auto o = by.find(it->first), t = by.find(it->second.to);
        if (o == by.end() || t == by.end()) {
            ++it;
            continue;
        }
        if (!edgesnap::Holds(*o->second, *t->second, it->second, head)) broken.push_back(it->first);
        it = deferred.erase(it);
    }
    return broken;
}

}  // namespace joinslide
