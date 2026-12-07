// Placing joined panels again from the centre panel outward (GLOSSARY.md: joined, centre panel, centre row),
// for a swap (#21, panelswap.h) and a resize (#22, as decided on #6 point 7). Each joined group is placed
// from its root, the centre panel (or, of a group without it, its panel nearest the centre point), each
// panel by its join to the one placed before it (or that one's join to it, the other way round:
// edgesnap::Place), so where a panel changed size its neighbours slide away from the centre panel to stay
// joined. A panel whose join still holds where it is stays exactly there (nothing re-faces the head).
//   Rows go first: a row of side-by-side joins is placed whole before the rows above and below it, which
// go outward from the centre row a row at a time. With `room` (a resize), a row above or below, and the
// rows past it, ride along only where their own row has room: moved, none of them may come to overlap a
// panel, seen from the head, that it didn't overlap before. Where one would, that row and those past it
// stay where they were, and their joins are judged like any others (Settle: those that don't hold break,
// as a drop's do: edgesnap.h). The resized panel's own rows always go.
//   Settle then says which panels moved and which joins changed. Header only, no OpenVR, so its test runs
// anywhere (screens/tests/joinslide-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <utility>
#include <vector>

#include "edgesnap.h"

namespace joinslide {

using edgesnap::Join;

// Two panels seen from the head overlapping by no more than this (metres, at the nearer one's distance)
// only touch, as joined ones do.
constexpr double kTouch = 0.02;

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
// Whether a and b overlap seen from the head, by more than `touch` (metres, at the nearer one's
// distance) every way: the two corner outlines, each convex, overlap past `touch` along every one of
// their edges' normals (separating axes).
template <class M>
bool Overlap(const edgesnap::Panel<M> &a, const edgesnap::Panel<M> &b, const double head[3], double touch = kTouch) {
    double da[3], db[3], fwd[3], right[3], up[3];
    for (int i = 0; i < 3; ++i) da[i] = a.pose.m[i][3] - head[i], db[i] = b.pose.m[i][3] - head[i];
    const double la = edgesnap::Len(da), lb = edgesnap::Len(db);
    if (la < 1e-6 || lb < 1e-6) return false;
    for (int i = 0; i < 3; ++i) fwd[i] = da[i] / la + db[i] / lb;
    const double lf = edgesnap::Len(fwd);
    if (lf < 0.5) return false;   // (over 150 degrees apart: never)
    for (double &v : fwd) v /= lf;
    const double worldUp[3] = {0, 1, 0};
    edgesnap::Cross(fwd, worldUp, right);
    const double lr = edgesnap::Len(right);
    if (lr < 1e-6) return false;   // (straight above or below the head: no telling)
    for (double &v : right) v /= lr;
    edgesnap::Cross(right, fwd, up);
    double pa[4][2], pb[4][2];
    if (!Seen(a, head, fwd, right, up, pa) || !Seen(b, head, fwd, right, up, pb)) return false;
    const double tol = touch / std::max(0.1, std::min(la, lb));
    for (const auto *poly : {&pa, &pb})
        for (int k = 0; k < 4; ++k) {
            const double *p0 = (*poly)[k], *p1 = (*poly)[(k + 1) % 4];
            double n[2] = {p0[1] - p1[1], p1[0] - p0[0]};
            const double ln = std::hypot(n[0], n[1]);
            if (ln < 1e-9) continue;
            n[0] /= ln, n[1] /= ln;
            double amin = 1e9, amax = -1e9, bmin = 1e9, bmax = -1e9;
            for (int q = 0; q < 4; ++q) {
                const double x = pa[q][0] * n[0] + pa[q][1] * n[1], y = pb[q][0] * n[0] + pb[q][1] * n[1];
                amin = std::min(amin, x), amax = std::max(amax, x), bmin = std::min(bmin, y), bmax = std::max(bmax, y);
            }
            if (std::min(amax, bmax) - std::max(amin, bmin) <= tol) return false;   // apart, or only touching, along it
        }
    return true;
}

struct Options {
    std::vector<int> force;   // placed again by their join even where it holds (a resized panel: it faces the head again)
    bool room = false;        // rows above and below ride along only where their own row has room
    int mover = -1;           // the panel resized: its own rows always go
};

// The joined groups of `starts` placed again outward from their roots (above); `c` is the centre point
// (a group without `centre` goes by its panel nearest it). Moves the panels in `panels` (those in the room)
// and gives back the ones that stayed for want of room.
template <class M>
std::vector<int> Outward(std::vector<edgesnap::Panel<M>> &panels, const std::map<int, Join> &joins, const std::vector<int> &starts, int centre,
                         const double c[3], const double head[3], const Options &o = {}) {
    std::map<int, size_t> at;
    std::map<int, M> was;
    for (size_t k = 0; k < panels.size(); ++k) at[panels[k].id] = k, was[panels[k].id] = panels[k].pose;
    std::map<int, std::vector<int>> near;
    for (const auto &[owner, j] : joins)
        if (j.on() && at.count(owner) && at.count(j.to)) near[owner].push_back(j.to), near[j.to].push_back(owner);
    const auto forced = [&](int id) { return std::find(o.force.begin(), o.force.end(), id) != o.force.end(); };
    // v's join to u (or u's to v, turned round), and whether it holds where they are
    const auto link = [&](int u, int v, Join *j, bool *holds) {
        const auto jv = joins.find(v), ju = joins.find(u);
        if (jv != joins.end() && jv->second.on() && jv->second.to == u) {
            *j = jv->second, *holds = edgesnap::Holds(panels[at[v]], panels[at[u]], *j);
            return true;
        }
        if (ju != joins.end() && ju->second.on() && ju->second.to == v) {
            *j = {u, edgesnap::Opposite(ju->second.rel), ju->second.point};
            *holds = edgesnap::Holds(panels[at[u]], panels[at[v]], ju->second);
            return true;
        }
        return false;
    };
    const auto place = [&](int u, int v, const Join &j, bool holds) {
        if (!holds || forced(v)) panels[at[v]].pose = edgesnap::Place(panels[at[v]], panels[at[u]], j, head);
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
        double rootD = 0;
        for (int id : group) {
            const M &p = panels[at[id]].pose;
            const double d = id == centre ? -1 : std::hypot(p.m[0][3] - c[0], p.m[1][3] - c[1], p.m[2][3] - c[2]);
            if (root < 0 || d < rootD - 1e-9 || (d <= rootD + 1e-9 && id < root)) root = id, rootD = d;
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
                    across.push_back({u, v});
                    continue;
                }
                place(u, v, j, holds);
                placed[v] = true, unitOf[v] = unitOf[u];
                row.push_back(v);
            }
        }
    }
    std::vector<int> stayed;
    if (!o.room) return stayed;
    // a unit's panels: its rows and those past it
    const auto within = [&](int id, int unit) {
        for (int u = unitOf.count(id) ? unitOf[id] : -1; u >= 0; u = parent[u])
            if (u == unit) return true;
        return false;
    };
    std::vector<bool> keep(parent.size(), false);   // never held back: a root's rows, the resized panel's
    for (size_t u = 0; u < parent.size(); ++u) keep[u] = parent[u] < 0 || (unitOf.count(o.mover) && within(o.mover, int(u)));
    for (bool again = true; again;) {
        again = false;
        for (size_t u = 0; u < parent.size(); ++u) {
            if (keep[u]) continue;
            std::vector<size_t> mine, others;
            bool moved = false;
            for (size_t k = 0; k < panels.size(); ++k) {
                const bool in = within(panels[k].id, int(u));
                (in ? mine : others).push_back(k);
                moved = moved || (in && !SamePose(panels[k].pose, was[panels[k].id]));
            }
            if (!moved) continue;
            bool room = true;
            for (size_t a : mine)
                for (size_t b : others) {
                    if (!room) break;
                    edgesnap::Panel<M> a0 = panels[a], b0 = panels[b];
                    a0.pose = was[a0.id], b0.pose = was[b0.id];
                    room = !Overlap(panels[a], panels[b], head) || Overlap(a0, b0, head);
                }
            if (room) continue;
            for (size_t a : mine)   // no room: it stays, and the rows past it
                if (!SamePose(panels[a].pose, was[panels[a].id])) panels[a].pose = was[panels[a].id], stayed.push_back(panels[a].id);
            again = true;
        }
    }
    std::sort(stayed.begin(), stayed.end());
    return stayed;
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
// panel that moved (or in `touched`), or to one, that don't hold where they are now break; one with an end
// not in the room is kept, to judge once both are shown (deferred); `changed`, against `before`.
template <class M>
Placed<M> Settle(const std::vector<edgesnap::Panel<M>> &panels, const std::map<int, M> &was, const std::map<int, Join> &before,
                 std::map<int, Join> after, const std::vector<int> &always, const std::vector<int> &touched) {
    Placed<M> out;
    std::map<int, size_t> at;
    for (size_t k = 0; k < panels.size(); ++k) at[panels[k].id] = k;
    const auto has = [](const std::vector<int> &v, int id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    std::map<int, bool> moved;
    for (const auto &p : panels) {
        const auto w = was.find(p.id);
        if (has(always, p.id) || w == was.end() || !SamePose(p.pose, w->second)) out.poses[p.id] = p.pose, moved[p.id] = true;
    }
    for (auto it = after.begin(); it != after.end();) {
        const int owner = it->first;
        const Join &j = it->second;
        const bool touch = moved[owner] || moved[j.to] || has(touched, owner) || has(touched, j.to);
        const bool unseen = !at.count(owner) || !at.count(j.to);
        if (touch && unseen) out.deferred[owner] = j;
        const bool holds = unseen || edgesnap::Holds(panels[at[owner]], panels[at[j.to]], j);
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

// Panel `mover` resized (#22): `panels` the panels in the room, it at its new size where the resize left
// it; `joins` every panel's join; `centre` the centre panel (-1: none), `centreAt` its centre point when
// it isn't in `panels` (hidden). Its joined group placed again from the centre panel outward, it on its
// join too (so it faces the head again, where it's not the root), rows above and below riding along where
// their row has room. Not joined to a panel in the room: nothing moves.
template <class M>
Placed<M> Resized(std::vector<edgesnap::Panel<M>> panels, const std::map<int, Join> &joins, int mover, int centre, const double centreAt[3],
                  const double head[3]) {
    std::map<int, M> was;
    double c[3] = {centreAt[0], centreAt[1], centreAt[2]};
    for (const auto &p : panels) {
        was[p.id] = p.pose;
        if (p.id == centre)
            for (int i = 0; i < 3; ++i) c[i] = p.pose.m[i][3];
    }
    if (!was.count(mover)) return {};
    std::map<int, Join> on;
    for (const auto &[owner, j] : joins)
        if (j.on()) on[owner] = j;
    Options o;
    o.force = {mover}, o.room = true, o.mover = mover;
    const std::vector<int> stayed = Outward(panels, on, {mover}, centre, c, head, o);
    Placed<M> out = Settle(panels, was, joins, on, {}, {mover});
    out.stayed = stayed;
    return out;
}

}  // namespace joinslide
