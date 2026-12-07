// Swapping two panels by dropping one on the other's middle (#21, as decided on #6 point 5; GLOSSARY.md:
// joined, snap point, centre panel). While a hand moves a panel (the moves that snap: edgesnap::Snaps),
// its centre seen from the head over another panel's inner half (the middle half of its width and of its
// height) for kArmMs arms a swap, and the target glows dim cyan over its whole face; leaving it cancels.
// Its edges stay the edge snap's (edgesnap.h): over the inner half nothing snaps, so the panel stays where
// the hand has it, and nothing turns a panel under the laser (DEE-336).
//   Dropped armed, the two swap: each keeps its own size and takes the other's place, snap point and joins
// (every join to or from one becomes the other's). The joined panels are then placed again from the
// centre panel outward, each by its join (edgesnap::Place), so where the sizes differ its neighbours slide
// away from the centre panel to stay joined; the centre panel goes where the other was, and the centre
// point with it. A joined group without the centre panel goes by its panel nearest the centre point. The
// centre panel is the PC's primary monitor's panel, or Screen 1 (GLOSSARY.md): the caller says which
// (vrpanelswap.cpp, from centrepanel.h's table, which ft-layout fills: #50).
//   Over, Step and Swap are the rules; vrpanelswap.cpp hooks them into the hand's moves (vredgesnap.cpp's
// SnapMove) and the drop (vr.cpp's FinishDrag), and draws the glow. Header only, no OpenVR, so its test
// runs anywhere (screens/tests/panelswap-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "edgesnap.h"
#include "joinslide.h"

namespace panelswap {

constexpr int64_t kArmMs = 500;      // over the inner half this long: armed
constexpr int64_t kGapMs = 250;      // no hand move this long (a two-hand turn, Alt's turn): the hover starts afresh
constexpr double kInner = 0.25;      // the inner half: within a quarter of its width and of its height of its centre
constexpr double kDepth = 0.5;       // metres: the moved panel's centre this near the target's surface, in front or behind
constexpr float kFaceAlpha = 0.3f;   // the target's glow: dim (edge snaps' bars are full)

// The panel `moved` (where the hand has it) is over: the one whose inner half the line from the head
// through its centre meets, its centre within kDepth of that panel's surface; of several, the nearest
// the head. -1: none.
template <class M>
int Over(const edgesnap::Panel<M> &moved, const std::vector<edgesnap::Panel<M>> &others, const double head[3], double depth = kDepth) {
    const double c[3] = {moved.pose.m[0][3], moved.pose.m[1][3], moved.pose.m[2][3]};
    int best = -1;
    double bestT = 0;
    for (const edgesnap::Panel<M> &n : others) {
        if (n.id == moved.id) continue;
        double h[3], q[3], s[3];
        edgesnap::ToLocal(n.pose, head, h), edgesnap::ToLocal(n.pose, c, q);
        posemath::OnPanel(n.curve, q, s);
        if (h[2] <= 0 || std::fabs(s[2]) > depth || h[2] - q[2] <= 1e-9) continue;   // seen from behind, too far off it
        const double t = h[2] / (h[2] - q[2]);   // along the line from the head (0) through its centre (1)
        double at[3], on[3];
        for (int i = 0; i < 3; ++i) at[i] = h[i] + t * (q[i] - h[i]);
        posemath::OnPanel(n.curve, at, on);
        if (std::fabs(on[0]) > n.width * kInner || std::fabs(on[1]) > n.height * kInner) continue;
        const double dist = t * std::hypot(q[0] - h[0], q[1] - h[1], q[2] - h[2]);
        if (best < 0 || dist < bestT - 1e-9 || (dist <= bestT + 1e-9 && n.id < best)) best = n.id, bestT = dist;
    }
    return best;
}

// The hover over a target while a hand moves a panel. Step each move with the panel it's over now (-1:
// none, or a move that doesn't swap): over the same one for kArmMs, armed; over another, or none, it
// starts again (leaving cancels). A gap of more than kGapMs between moves starts it again too.
struct Hover {
    int target = -1;
    int64_t since = -1, last = -1;   // ms: over it since, last told
    bool armed = false;
};
inline void Step(Hover &h, int over, int64_t now) {
    if (over != h.target || h.last < 0 || now - h.last > kGapMs) h.target = over, h.since = now, h.armed = false;
    h.last = now;
    if (h.target >= 0 && now - h.since >= kArmMs) h.armed = true;
}
// The hover from nothing again (a two-hand turn begun: the half second starts once one hand moves it again).
inline void Restart(Hover &h) { h = {}; }
// Armed now: the target to swap with, or -1 (not armed, or no move for kGapMs: the hand's moves stopped).
inline int Armed(const Hover &h, int64_t now) { return h.armed && h.target >= 0 && now - h.last <= kGapMs ? h.target : -1; }

// One hand's move of one panel, as the hover tracks it: the drag's generation (each drag's its own: a new
// drag, or a panel made again at the same index, never takes an old one's), where the panel was when the
// hand took it and its curve then (the drop refits it before a swap reads it: Sol, #22 round 3), and what
// it's over.
template <class M>
struct Held {
    uint64_t gen = 0;
    M from{};
    double fromCurve = 0;
    Hover hover;
};
// Panel `index`'s entry in `drags` for its drag `gen`: the one kept, or a new one from `now` (where it is)
// at `curve` (its curve now).
template <class M>
Held<M> &Track(std::map<int, Held<M>> &drags, int index, uint64_t gen, const M &now, double curve) {
    auto it = drags.find(index);
    if (it == drags.end() || it->second.gen != gen) it = drags.insert_or_assign(index, Held<M>{gen, now, curve, {}}).first;
    return it->second;
}

// A swap's outcome: the panels that move, every join after, those that changed, and those left to judge
// (joinslide.h's Placed).
template <class M>
using Swapped = joinslide::Placed<M>;
using joinslide::SamePose;

// Panels a and b swapped. `panels`: the panels in the room (a at its pose from before the hand moved it;
// each at the curve it's to have); `joins`: every panel's join now; `centres`: the centre panels
// (centrepanel::Centres: own, a's), `centreAt` own's centre point when it isn't in `panels` (hidden);
// `curvesBefore`, a's and b's curves as they were, where refitted (what their turns from facing are
// measured on). Every join to or from a becomes b's and the other way round; a goes where b is and b where
// a was (its centre and its turn); then each joined group of theirs is placed again from its root outward
// (joinslide::Outward), each panel by its join to the one placed before it (or that one's join to it, the
// other way round): the root is its centre panel (the first of `centres` it holds: a PC's row goes from its
// primary monitor's panel, #50), or of a group without one, its panel nearest the centre point as it was
// before the swap (so the one that took the centre panel's place, when it went). A panel whose join still
// holds where the exchange put it stays exactly there (the same sizes: nothing re-faces the head); only
// where the sizes differ is it placed again.
// A join of a moved panel that doesn't hold after (a loop of joins) is broken; one with an end not in
// `panels` (hidden, say) is kept, re-pointed, and left to Judge once both are shown (Swapped::deferred).
// `hidden`: the panels hidden on their own, ghosts their rows close over (joinslide::WithGhosts, #23).
template <class M>
Swapped<M> Swap(std::vector<edgesnap::Panel<M>> panels, const std::map<int, edgesnap::Join> &joins, int a, int b,
                const centrepanel::Centres &centres, const double centreAt[3], const double head[3], const std::map<int, double> &curvesBefore = {},
                const std::vector<edgesnap::Panel<M>> &hidden = {}) {
    using edgesnap::Join;
    std::map<int, size_t> at = joinslide::IndexOf(panels);
    if (a == b || !at.count(a) || !at.count(b)) return {};
    const auto sigma = [&](int x) { return x == a ? b : x == b ? a : x; };
    std::map<int, M> was;
    for (const auto &p : panels) was[p.id] = p.pose;
    // each takes the other's place and joins
    std::swap(panels[at[a]].pose, panels[at[b]].pose);
    std::map<int, Join> after;
    for (const auto &[owner, j] : joins) {
        if (!j.on()) continue;
        Join n = j;
        n.to = sigma(j.to);
        after[sigma(owner)] = n;
    }
    // the centre point as it was (a group the centre panel isn't in goes by its panel nearest it: the one
    // that took the centre panel's place, when it was swapped away)
    double c[3] = {centreAt[0], centreAt[1], centreAt[2]};
    if (was.count(centres.own))
        for (int i = 0; i < 3; ++i) c[i] = was[centres.own].m[i][3];
    // where a join holds as it is (the same sizes: the poses exchanged exactly), it stays; only where the
    // sizes differ is it placed again, facing the head now (Sol, #21)
    // each keeps the turn from facing the other had there (a tilted row stays tilted: #24), measured on the
    // other as it was: its pose and its curve then, not the one it's refitted to where it goes (Sol, #22 round 2)
    joinslide::Options<M> o;
    o.before[a] = panels[at[b]], o.before[b] = panels[at[a]];
    o.before[a].pose = was[b], o.before[b].pose = was[a];
    o.before[a].id = a, o.before[b].id = b;
    for (const int x : {a, b})
        if (const auto k = curvesBefore.find(x == a ? b : a); k != curvesBefore.end()) o.before[x].curve = k->second;
    std::vector<edgesnap::Panel<M>> room = joinslide::WithGhosts(panels, hidden, &o);
    joinslide::Outward(room, after, {a, b}, centres, c, head, o);
    // (the dropped one always moves: it's where the hand let it go, not at was[a]); joins that don't hold
    // where they are now break, one with an end not in the room (hidden) is kept re-pointed, to be judged
    // once both are shown (Sol, #21)
    return joinslide::Settle(joinslide::Shown(room, o), was, joins, std::move(after), {a}, {a, b}, head);
}

// The joins a swap left to judge, judged once both ends are shown (joinslide.h's, which a resize's use too).
using joinslide::Judge;

// The glow over the target's whole face: `w` x `h` RGBA (straight alpha) in `rgb` (0xRRGGBB, the edge
// snaps' colour), solid, softening over its outer `soft` pixels. Shown dim (kFaceAlpha).
inline std::vector<uint8_t> FaceTexture(int w, int h, uint32_t rgb, int soft = 3) {
    std::vector<uint8_t> px(size_t(std::max(0, w)) * size_t(std::max(0, h)) * 4, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int edge = std::min({x, y, w - 1 - x, h - 1 - y});
            uint8_t *p = &px[(size_t(y) * size_t(w) + size_t(x)) * 4];
            p[0] = uint8_t(rgb >> 16), p[1] = uint8_t(rgb >> 8), p[2] = uint8_t(rgb);
            p[3] = uint8_t(std::lround(255.0 * std::min(1.0, (edge + 0.5) / std::max(1, soft))));
        }
    return px;
}

}  // namespace panelswap
