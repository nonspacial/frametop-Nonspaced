// Resizing a joined panel (screens/joinslide.h, #22): its neighbours slide away from the centre panel to
// stay joined, growing or shrinking, on either side of it; it goes back on its own join, facing the head;
// rows above and below ride along where their row has room, and stay, their joins judged, where it
// hasn't; curved panels; and the overlap seen from the head that "room" means.
#include "../joinslide.h"
#include "../tiltrow.h"

#include <cmath>
#include <cstdio>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct M {  // as vr::HmdMatrix34_t
    float m[3][4];
};
using namespace joinslide;
using edgesnap::Point;
using edgesnap::Rel;
using P = edgesnap::Panel<M>;
using R = Placed<M>;

static const double kHead[3] = {0, 1.6, 0};

// A panel facing the head, its centre `dist` out at `yawDeg` round it (positive: to the left), `up` above
// the eyes, w x h metres.
static P Facing(int id, double yawDeg, double dist, double up, double w, double h, double curve = 0) {
    const double a = yawDeg * M_PI / 180;
    const double at[3] = {kHead[0] - std::sin(a) * dist, kHead[1] + up, kHead[2] - std::cos(a) * dist};
    M head = posemath::Translation<M>(kHead[0], kHead[1], kHead[2]);
    P p;
    p.id = id, p.pose = posemath::FacingPose(at, head), p.width = w, p.height = h, p.curve = curve;
    return p;
}
static P Along(P p, double dx, double dy, double dz) {
    for (int i = 0; i < 3; ++i) p.pose.m[i][3] += float(p.pose.m[i][0] * dx + p.pose.m[i][1] * dy + p.pose.m[i][2] * dz);
    return p;
}
static P With(P p, const M &pose) { return p.pose = pose, p; }
static P JoinedTo(P p, const P &n, Rel rel, Point point) { return With(p, edgesnap::Place(p, n, Join{n.id, rel, point}, kHead)); }
// p resized to `w` wide, its aspect kept, its corner (kx, ky) (-1 left or bottom, 1 right or top) where
// it was: slid in its own plane, as a corner's resize leaves it (vr.cpp's ResizeScreen).
static P Resize(P p, double w, int kx, int ky) {
    const double h = p.height * w / p.width;
    P q = Along(p, kx * (p.width - w) / 2, ky * (p.height - h) / 2, 0);
    q.width = w, q.height = h;
    return q;
}
static M PoseAfter(const R &r, const P &p) {
    const auto it = r.poses.find(p.id);
    return it == r.poses.end() ? p.pose : it->second;
}
static P After(const R &r, const P &p) { return With(p, PoseAfter(r, p)); }
static Join JoinAfter(const R &r, int id) {
    const auto it = r.joins.find(id);
    return it == r.joins.end() ? Join{} : it->second;
}
static bool Holding(const R &r, const P &owner, const P &to) {
    return edgesnap::Holds(After(r, owner), After(r, to), JoinAfter(r, owner.id), kHead);
}
static double FromCentre(const M &p, const P &c) {
    return std::hypot(p.m[0][3] - c.pose.m[0][3], p.m[1][3] - c.pose.m[1][3], p.m[2][3] - c.pose.m[2][3]);
}
static double CornerGap(const P &a, double au, double av, const P &b, double bu, double bv) {
    double x[3], y[3];
    edgesnap::At(a, au, av, x), edgesnap::At(b, bu, bv, y);
    return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
}
static void CentreOf(const P &p, double out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = p.pose.m[i][3];
}

// A row: LL - L - C - A - D, the centre panel C (1.6 m), A (1.6 m) right of it, D (1.2 m) right of A,
// L (1.2 m) left of C, LL (1.0 m) left of L, each joined at the centre of its neighbour nearer C.
struct Row {
    P c = Facing(1, 0, 2, 0, 1.6, 0.9), a, d, l, ll;
    std::map<int, Join> joins;
    Row() {
        a = JoinedTo(Facing(2, -45, 2, 0, 1.6, 0.9), c, Rel::Right, Point::Centre);
        d = JoinedTo(Facing(3, -80, 2, 0, 1.2, 0.675), a, Rel::Right, Point::Centre);
        l = JoinedTo(Facing(4, 40, 2, 0, 1.2, 0.675), c, Rel::Left, Point::Centre);
        ll = JoinedTo(Facing(5, 70, 2, 0, 1.0, 0.5625), l, Rel::Left, Point::Centre);
        joins = {{2, {1, Rel::Right, Point::Centre}}, {3, {2, Rel::Right, Point::Centre}}, {4, {1, Rel::Left, Point::Centre}},
                 {5, {4, Rel::Left, Point::Centre}}};
    }
    std::vector<P> with(const P &p) const {
        std::vector<P> out = {c, a, d, l, ll};
        for (P &q : out)
            if (q.id == p.id) q = p;
        return out;
    }
    R resized(const P &p) const {
        double at[3];
        CentreOf(c, at);
        return Resized(with(p), joins, p.id, c.id, at, kHead);
    }
};

// A PC's row (#50): DP-2's panel Q (1.2 m) - the primary's P (1.6 m) - a virtual monitor's V (1.2 m), each
// joined to P at its centre; Screen 1 off to the left, nearer Q than P. Q resized: the row goes by the PC's
// primary monitor's panel, which stays, and Q goes back onto its edge, not by Screen 1.
static void pcPrimary() {
    const P s1 = Facing(0, 120, 2, 0, 1.6, 0.9), p = Facing(102, 0, 2, 0, 1.6, 0.9);
    const P q = JoinedTo(Facing(101, 40, 2, 0, 1.2, 0.675), p, Rel::Left, Point::Centre);
    const P v = JoinedTo(Facing(103, -40, 2, 0, 1.2, 0.675), p, Rel::Right, Point::Centre);
    const std::map<int, Join> joins = {{101, {102, Rel::Left, Point::Centre}}, {103, {102, Rel::Right, Point::Centre}}};
    // Q grown 1.2 -> 1.6 m by its top left corner (its bottom right kept, by P): its right edge's middle rose
    const P big = Resize(q, 1.6, 1, -1);
    double at[3];
    CentreOf(p, at);
    const R r = Resized(std::vector<P>{s1, big, p, v}, joins, 101, Centres(102, {0}), at, kHead);
    check("a PC's panel resized: the PC's primary monitor's panel stays still", r.ok && !r.poses.count(102));
    check("...the resized one back on its left edge's middle", CornerGap(After(r, big), 0.8, 0, p, -0.8, 0) < 1e-3);
    check("...the virtual monitor's panel and Screen 1 stay", !r.poses.count(103) && !r.poses.count(0) && r.changed.empty());
    double s1At[3];
    CentreOf(s1, s1At);
    const R old = Resized(std::vector<P>{s1, big, p, v}, joins, 101, 0, s1At, kHead);
    check("(with Screen 1 its centre, as before #50, the primary would have moved)", old.ok && old.poses.count(102));

    // Joined across two layouts: Screen 1 joined left of Q. A PC's panel resized goes from its own centre panel,
    // a desktop screen's from Screen 1.
    const P s1q = JoinedTo(Facing(0, 80, 2, 0, 1.6, 0.9), q, Rel::Left, Point::Centre);
    std::map<int, Join> across = joins;
    across[0] = {101, Rel::Left, Point::Centre};
    const R pcs = Resized(std::vector<P>{s1q, big, p, v}, across, 101, Centres(102, {0}), at, kHead);
    check("one group, Screen 1 joined to a PC's row: a PC's panel resized keeps the primary still, Screen 1 slides",
          !pcs.poses.count(102) && pcs.poses.count(0) && Holding(pcs, s1q, big));
    double s1qAt[3];
    CentreOf(s1q, s1qAt);
    const R desk = Resized(std::vector<P>{s1q, big, p, v}, across, 101, Centres(0, {102}), s1qAt, kHead);
    check("...gone by Screen 1 first (a desktop screen's own centre panel), Screen 1 stays and the primary slides",
          !desk.poses.count(0) && desk.poses.count(102));
}

static void growRight() {
    const Row w;
    // A grown 1.6 -> 2.0 m by its bottom right corner: its top left kept, so its left edge's middle went down
    const P big = Resize(w.a, 2.0, -1, 1);
    const R r = w.resized(big);
    const P a2 = After(r, big), d2 = After(r, w.d);
    check("A grown right of the centre panel: done", r.ok);
    check("...C, L and LL stay", !r.poses.count(1) && !r.poses.count(4) && !r.poses.count(5));
    check("...A back on its join to C, at C's right edge's middle", Holding(r, big, w.c) && CornerGap(a2, -1.0, 0, w.c, 0.8, 0) < 1e-3);
    check("...D slid out to stay joined, onto A's new right edge", edgesnap::Holds(d2, a2, JoinAfter(r, 3), kHead) &&
                                                                      CornerGap(d2, -0.6, 0, a2, 1.0, 0) < 1e-3);
    const double out = FromCentre(d2.pose, w.c) - FromCentre(w.d.pose, w.c);
    check("...away from the centre panel, by about the 0.4 m A grew", out > 0.3 && out < 0.45);
    check("...no join changed", r.changed.empty() && r.stayed.empty());

    // grown by its top left corner, toward C (its bottom right kept): it lay over C as it grew; let go,
    // it goes back out onto C's edge and D with it
    const P inner = Resize(w.a, 2.0, 1, -1);
    const R s = w.resized(inner);
    const P a3 = After(s, inner), d3 = After(s, w.d);
    check("grown toward C: A back out on C's edge", CornerGap(a3, -1.0, 0, w.c, 0.8, 0) < 1e-3);
    check("...D out past it, joined", edgesnap::Holds(d3, a3, JoinAfter(s, 3), kHead) && FromCentre(d3.pose, w.c) > FromCentre(w.d.pose, w.c) + 0.3);
}

static void shrinkRight() {
    const Row w;
    // A shrunk 1.6 -> 1.2 m by its top left corner (its bottom right kept): a gap opened between it and C
    const P small = Resize(w.a, 1.2, 1, -1);
    const R r = w.resized(small);
    const P a2 = After(r, small), d2 = After(r, w.d);
    check("A shrunk right of C: back on C's edge, closing the gap", CornerGap(a2, -0.6, 0, w.c, 0.8, 0) < 1e-3);
    check("...D slid in toward the centre panel, still joined", edgesnap::Holds(d2, a2, JoinAfter(r, 3), kHead) &&
                                                                   FromCentre(d2.pose, w.c) < FromCentre(w.d.pose, w.c) - 0.3);
    check("...C and the left side stay", !r.poses.count(1) && !r.poses.count(4) && !r.poses.count(5) && r.changed.empty());
}

static void leftSide() {
    const Row w;
    // L grown 1.2 -> 1.6 m by its top left corner (its bottom right kept, next to C)
    const P big = Resize(w.l, 1.6, 1, -1);
    const R r = w.resized(big);
    const P l2 = After(r, big), ll2 = After(r, w.ll);
    check("L grown left of C: on C's left edge's middle", CornerGap(l2, 0.8, 0, w.c, -0.8, 0) < 1e-3);
    check("...LL slid left, away from the centre panel, joined", edgesnap::Holds(ll2, l2, JoinAfter(r, 5), kHead) &&
                                                                     FromCentre(ll2.pose, w.c) > FromCentre(w.ll.pose, w.c) + 0.3);
    check("...the right side stays", !r.poses.count(1) && !r.poses.count(2) && !r.poses.count(3));
    // L shrunk 1.2 -> 0.8 m by its bottom right corner (its top left kept): off C's edge
    const P small = Resize(w.l, 0.8, -1, 1);
    const R s = w.resized(small);
    const P l3 = After(s, small), ll3 = After(s, w.ll);
    check("L shrunk: back on C's edge", CornerGap(l3, 0.4, 0, w.c, -0.8, 0) < 1e-3);
    check("...LL slid in toward the centre panel, joined", edgesnap::Holds(ll3, l3, JoinAfter(s, 5), kHead) &&
                                                               FromCentre(ll3.pose, w.c) < FromCentre(w.ll.pose, w.c) - 0.15);
}

static void centreResized() {
    const Row w;
    // the centre panel grown 1.6 -> 2.0 m by its top right corner (its bottom left kept): it stays where
    // the resize left it, both sides go by it
    const P big = Resize(w.c, 2.0, -1, -1);
    const R r = w.resized(big);
    check("the centre panel resized: it stays as the resize left it", !r.poses.count(1));
    const P a2 = After(r, w.a), l2 = After(r, w.l), d2 = After(r, w.d), ll2 = After(r, w.ll);
    check("...A slid right onto its right edge, D with it", CornerGap(a2, -0.8, 0, big, 1.0, 0) < 1e-3 && edgesnap::Holds(d2, a2, JoinAfter(r, 3), kHead) &&
                                                               FromCentre(d2.pose, w.c) > FromCentre(w.d.pose, w.c) + 0.1);
    check("...L up onto its left edge's middle (its bottom left stayed: the middle rose)", CornerGap(l2, 0.6, 0, big, -1.0, 0) < 1e-3 &&
                                                                                                l2.pose.m[1][3] > w.l.pose.m[1][3] + 0.1);
    check("...LL with L", edgesnap::Holds(ll2, l2, JoinAfter(r, 5), kHead));
    check("...every join kept", r.changed.empty() && r.joins.size() == 4);
}

// Rows above and below: U (1.0 m) above D at its left edge, T (0.8 m) above U at its centre; W (1.2 m)
// below D at its centre. A grows and D slides out: they ride along, unless their own row has no room.
static void stacked() {
    const Row w;
    const P u = JoinedTo(Facing(6, -80, 2, 0.8, 1.0, 0.5625), w.d, Rel::Above, Point::Left);
    const P t = JoinedTo(Facing(7, -80, 2, 1.4, 0.8, 0.45), u, Rel::Above, Point::Centre);
    const P wb = JoinedTo(Facing(8, -80, 2, -0.8, 1.2, 0.675), w.d, Rel::Below, Point::Centre);
    std::map<int, Join> joins = w.joins;
    joins[6] = {3, Rel::Above, Point::Left}, joins[7] = {6, Rel::Above, Point::Centre}, joins[8] = {3, Rel::Below, Point::Centre};
    const P big = Resize(w.a, 2.0, -1, 1);
    double at[3];
    CentreOf(w.c, at);
    std::vector<P> room = w.with(big);
    room.insert(room.end(), {u, t, wb});
    const R r = Resized(room, joins, 2, 1, at, kHead);
    const P d2 = After(r, w.d), u2 = After(r, u), t2 = After(r, t), w2 = After(r, wb);
    check("the row above rides along with D, joined at its left edge", r.poses.count(6) && edgesnap::Holds(u2, d2, JoinAfter(r, 6), kHead) &&
                                                                          CornerGap(u2, -0.5, -0.28125, d2, -0.6, 0.3375) < 1e-3);
    check("...and the row above that", r.poses.count(7) && edgesnap::Holds(t2, u2, JoinAfter(r, 7), kHead));
    check("the row below rides along too", r.poses.count(8) && edgesnap::Holds(w2, d2, JoinAfter(r, 8), kHead));
    check("...no join changed, none stayed", r.changed.empty() && r.stayed.empty());

    // V (1.0 m) on its own just right of U, touching it: U riding right would go over it; no room, so U
    // stays where it was, T with it, and U's join to D breaks. W below still rides along
    const P v = JoinedTo(Facing(9, -110, 2, 0.8, 1.0, 0.5625), u, Rel::Right, Point::Centre);
    room.push_back(v);
    const R s = Resized(room, joins, 2, 1, at, kHead);
    check("no room in the row above: U and T stay", !s.poses.count(6) && !s.poses.count(7) && Has(s.stayed, 6) && Has(s.stayed, 7));
    check("...U's join to D, which no longer holds, breaks", !JoinAfter(s, 6).on() && Has(s.changed, 6));
    check("...T's join to U, which still holds, is kept", JoinAfter(s, 7) == (Join{6, Rel::Above, Point::Centre}) && !Has(s.changed, 7));
    check("...V doesn't move", !s.poses.count(9));
    check("...the row below has room: it rides along", s.poses.count(8) && Holding(s, wb, w.d));

    // V just left of U instead: U rides away from it, so there's room
    const P vl = JoinedTo(Facing(9, -60, 2, 0.8, 1.0, 0.5625), u, Rel::Left, Point::Centre);
    room.back() = vl;
    const R q = Resized(room, joins, 2, 1, at, kHead);
    check("a panel on the side U moves away from: room, U rides along", q.poses.count(6) && Holding(q, u, w.d) && q.stayed.empty());

    // already over V before the slide (a floating window in front, say): not pushed into it, so room
    const P over = Along(u, 0.4, -0.1, 0.05);
    room.back() = With(Facing(9, 0, 2, 0, 0.6, 0.3), over.pose);
    const R o = Resized(room, joins, 2, 1, at, kHead);
    check("a panel it already overlapped doesn't hold it back", o.poses.count(6) && o.stayed.empty());

    // a small panel 6 m out, lined up behind where U goes (review, #22): it only lines up, so there's room
    {
        // on the line from the head through U's right part where it rides to (0.4 m right of its centre)
        const P u2 = After(r, u);
        double pt[3];
        edgesnap::At(u2, 0.4, 0, pt);
        const double d[3] = {pt[0] - kHead[0], pt[1] - kHead[1], pt[2] - kHead[2]}, flat = std::hypot(d[0], d[2]);
        const double yaw = std::atan2(-d[0], -d[2]) * 180 / M_PI, up = d[1] * 6 / flat;
        const P far = Facing(9, yaw, 6, up, 0.4, 0.225);
        check("...the probe is seen over where U rides to, and not over where it was",
              Overlap(u2, far, kHead) && !Overlap(u, far, kHead));
        room.back() = far;
        const R b = Resized(room, joins, 2, 1, at, kHead);
        check("a panel far behind the row above only lines up with it: U rides along, joined", b.poses.count(6) && Holding(b, u, w.d) &&
                                                                                                  b.stayed.empty() && b.changed.empty());
    }

    // the row below with no room: X touching W on the right; W stays and its join to D breaks; U rides along
    const P x = JoinedTo(Facing(9, -110, 2, -0.8, 1.0, 0.5625), wb, Rel::Right, Point::Centre);
    room.back() = x;
    const R y = Resized(room, joins, 2, 1, at, kHead);
    check("no room in the row below: W stays", !y.poses.count(8) && Has(y.stayed, 8) && !y.poses.count(9));
    check("...its join to D breaks", !JoinAfter(y, 8).on() && Has(y.changed, 8));
    check("...the row above, with room, still rides along", y.poses.count(6) && Holding(y, u, w.d));
}

// The panel resized in a row above: its own rows always go, room or not.
static void moverAbove() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P u = JoinedTo(Facing(2, 0, 2, 0.8, 1.0, 0.5625), c, Rel::Above, Point::Centre);
    const P u2 = JoinedTo(Facing(3, -30, 2, 0.8, 1.0, 0.5625), u, Rel::Right, Point::Centre);
    const P z = JoinedTo(Facing(4, 30, 2, 0.8, 1.0, 0.5625), u, Rel::Left, Point::Centre);   // (touching, not joined)
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Centre}}, {3, {2, Rel::Right, Point::Centre}}};
    // U grown 1.0 -> 1.4 m by its top right corner (its bottom left kept): its bottom edge's middle moved
    // 0.2 m right of C's; back on C's centre it goes 0.2 m left, over Z, and U2 slides out
    const P big = Resize(u, 1.4, -1, -1);
    double at[3];
    CentreOf(c, at);
    const R r = Resized(std::vector<P>{c, big, u2, z}, joins, 2, 1, at, kHead);
    const P b2 = After(r, big);
    check("resized in the row above: back on C's centre", r.poses.count(2) && Holding(r, big, c) && CornerGap(b2, 0, -0.39375, c, 0, 0.45) < 1e-3);
    check("...its own row goes, though it now lies over Z", r.stayed.empty() && edgesnap::Holds(After(r, u2), b2, JoinAfter(r, 3), kHead));
    check("...C and Z stay", !r.poses.count(1) && !r.poses.count(4));
}

static void curved() {
    // curved at 2 m (their distance): C - A - D, and U above D at its right edge
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9, 2.0);
    const P a = JoinedTo(Facing(2, -45, 2, 0, 1.6, 0.9, 2.0), c, Rel::Right, Point::Top);
    const P d = JoinedTo(Facing(3, -80, 2, 0, 1.2, 0.675, 2.0), a, Rel::Right, Point::Bottom);
    const P u = JoinedTo(Facing(4, -80, 2, 0.8, 1.0, 0.5625, 2.0), d, Rel::Above, Point::Right);
    const std::map<int, Join> joins = {{2, {1, Rel::Right, Point::Top}}, {3, {2, Rel::Right, Point::Bottom}}, {4, {3, Rel::Above, Point::Right}}};
    double at[3];
    CentreOf(c, at);
    for (double width : {2.0, 1.2}) {
        const P sized = Resize(a, width, -1, 1);   // (its top left kept: at C's top corner)
        const R r = Resized(std::vector<P>{c, sized, d, u}, joins, 2, 1, at, kHead);
        const P a2 = After(r, sized), d2 = After(r, d), u2 = After(r, u);
        const bool grew = width > 1.6;
        char what[96];
        std::snprintf(what, sizeof what, "curved, A %s: every join holds, corner to corner", grew ? "grown" : "shrunk");
        check(what, edgesnap::Holds(a2, c, JoinAfter(r, 2), kHead) && edgesnap::Holds(d2, a2, JoinAfter(r, 3), kHead) && edgesnap::Holds(u2, d2, JoinAfter(r, 4), kHead) &&
                        CornerGap(d2, -0.6, -0.3375, a2, width / 2, -a2.height / 2) < 2e-3);
        std::snprintf(what, sizeof what, "...D and U slid %s the centre panel", grew ? "away from" : "toward");
        const double moved = FromCentre(d2.pose, c) - FromCentre(d.pose, c);
        check(what, grew ? moved > 0.2 : moved < -0.2);
        check("...nothing broken", r.changed.empty() && r.stayed.empty());
    }
}

static void unjoined() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9), b = Facing(2, -60, 2, 0, 1.0, 0.5625);
    double at[3];
    CentreOf(a, at);
    const R r = Resized(std::vector<P>{a, Resize(b, 1.4, -1, 1)}, {}, 2, 1, at, kHead);
    check("a panel joined to none resized: nothing moves", r.ok && r.poses.empty() && r.changed.empty());
    check("one not in the room: nothing", !Resized(std::vector<P>{a}, {}, 2, 1, at, kHead).ok);
}

// A hidden neighbour (not in the room) joined to the one resized: its join kept, to judge once it's shown.
static void hidden() {
    const Row w;
    double at[3];
    CentreOf(w.c, at);
    const P big = Resize(w.a, 2.0, -1, 1);
    const R r = Resized(std::vector<P>{w.c, big}, w.joins, 2, 1, at, kHead);
    check("a hidden neighbour's join: kept, left to judge", JoinAfter(r, 3) == (Join{2, Rel::Right, Point::Centre}) && r.deferred.count(3));
}

static void overlap() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P b = JoinedTo(Facing(2, -45, 2, 0, 1.2, 0.675), a, Rel::Right, Point::Top);
    const P up = JoinedTo(Facing(3, 0, 2, 0.8, 1.0, 0.5625), a, Rel::Above, Point::Left);
    check("side by side, touching: no overlap", !Overlap(a, b, kHead) && !Overlap(b, a, kHead));
    check("stacked, touching: no overlap", !Overlap(a, up, kHead));
    check("slid 10 cm into it: overlap", Overlap(a, Along(b, -0.1, 0, 0), kHead) && Overlap(Along(b, -0.1, 0, 0), a, kHead));
    check("a centimetre in: still touching", !Overlap(a, Along(b, -0.01, 0, 0), kHead));
    check("in front of it, seen over it from the head: overlap", Overlap(a, Facing(4, 0, 1.2, 0, 0.5, 0.3), kHead));
    check("behind the head: no overlap", !Overlap(a, Facing(5, 180, 2, 0, 1.6, 0.9), kHead));
    check("slid 10 cm into it at its depth: they collide", Collide(a, Along(b, -0.1, 0, 0), kHead));
    check("seen over it 0.8 m nearer the head: they don't collide", !Collide(a, Facing(4, 0, 1.2, 0, 0.5, 0.3), kHead));
    check("...nor 4 m behind it", !Collide(a, Facing(6, 0, 6, 0, 0.4, 0.225), kHead));
    check("...but 0.2 m behind it, they do", Collide(a, Facing(7, 5, 2.2, 0, 0.6, 0.3), kHead));
    // a diamond's corner poking 4 cm into a panel's edge at its depth, off the middle of their shared bounds:
    // a thin wedge a grid over those bounds missed (Sol, #22 round 2)
    P diamond = Facing(11, 0, 2, 0, 1.0, 1.0);
    diamond.pose = posemath::Mul(diamond.pose, posemath::RollZ<M>(M_PI / 4));
    const P beside = Along(Facing(12, 0, 2, 0, 1.0, 0.5625), std::sqrt(0.5) - 0.04 + 0.5, 0.04, 0);
    check("a corner poking 4 cm into it, at its depth: they collide", Overlap(diamond, beside, kHead) && Collide(diamond, beside, kHead));
    const P curvedA = Facing(8, 0, 2, 0, 1.6, 0.9, 2.0);
    check("curved: a panel at its edge's depth (its edges come 16 cm nearer) collides there",
          Collide(curvedA, Facing(10, -20, 1.9, 0, 0.4, 0.3), kHead));
}

// Sol, #22 round 1: each row is judged against what's in its own way. A panel only beside where the SECOND
// row above goes holds that row back, not the first: the first rides along, joined to the row below it,
// and the second stays, its join to the first broken.
static void rowByRow() {
    const Row w;
    const P u = JoinedTo(Facing(6, -80, 2, 0.8, 1.0, 0.5625), w.d, Rel::Above, Point::Left);
    const P t = JoinedTo(Facing(7, -80, 2, 1.4, 0.8, 0.45), u, Rel::Above, Point::Centre);
    // (beside T at its top, 0.15 m clear of U's row: not joined)
    const P v = JoinedTo(Facing(9, -110, 2, 1.4, 0.533, 0.3), t, Rel::Right, Point::Top);
    std::map<int, Join> joins = w.joins;
    joins[6] = {3, Rel::Above, Point::Left}, joins[7] = {6, Rel::Above, Point::Centre};
    double at[3];
    CentreOf(w.c, at);
    std::vector<P> room = w.with(Resize(w.a, 2.0, -1, 1));
    room.insert(room.end(), {u, t, v});
    const R r = Resized(room, joins, 2, 1, at, kHead);
    check("a panel in the second row's way: the first row above still rides along, joined",
          r.poses.count(6) && Holding(r, u, w.d) && !Has(r.stayed, 6) && !Has(r.changed, 6));
    check("...the second stays, its join to the first broken", !r.poses.count(7) && Has(r.stayed, 7) && !JoinAfter(r, 7).on() && Has(r.changed, 7));
    check("...the panel in its way doesn't move", !r.poses.count(9));
}

// A panel turned 50 degrees, 0.4 m behind the moved one's middle: 0.4 m apart there, but its near side
// comes within a few centimetres of it elsewhere in where they overlap (Sol, #22 round 1): they collide.
static void angled() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9);
    P b = Facing(2, 0, 2.4, 0, 1.0, 0.5625);
    const double t = 50 * M_PI / 180;
    M turn = posemath::Identity<M>();
    turn.m[0][0] = float(std::cos(t)), turn.m[0][2] = float(std::sin(t)), turn.m[2][0] = float(-std::sin(t)), turn.m[2][2] = float(std::cos(t));
    b.pose = posemath::Mul(b.pose, turn);
    check("turned, 0.4 m behind its middle, its near side close: they collide", Collide(a, b, kHead));
    check("...turned the same but 1 m behind: they don't", !Collide(a, Along(b, 0, 0, -0.6), kHead));
}

// The mover's only neighbour hidden (Sol, #22 round 1): nothing slides, and the join is left to judge.
static void onlyNeighbourHidden() {
    const Row w;
    double at[3];
    CentreOf(w.c, at);
    const P big = Resize(w.d, 1.6, -1, 1);
    const std::map<int, Join> joins = {{3, {2, Rel::Right, Point::Centre}}};
    const R r = Resized(std::vector<P>{w.c, big}, joins, 3, 1, at, kHead);   // (A hidden: not in the room)
    check("its only neighbour hidden: nothing moves", r.ok && r.poses.empty());
    check("...its join kept, left to judge once A's shown", JoinAfter(r, 3) == (Join{2, Rel::Right, Point::Centre}) && r.deferred.count(3));
}

// A few millimetres' resize (Sol, #22 round 1): the neighbour goes back corner to corner, not left
// within the drop's looser tolerance.
static void millimetres() {
    const Row w;
    const P big = Resize(w.a, 1.608, -1, 0);   // (8 mm wider, about its left edge's middle)
    const R r = w.resized(big);
    const P a2 = After(r, big), d2 = After(r, w.d);
    check("8 mm wider: D back corner to corner on A's edge, within a millimetre", r.poses.count(3) && CornerGap(d2, -0.6, 0, a2, 0.804, 0) < 1e-3);
}

// A row's turn from facing about its join's edge: Place's pose for it on n, turned to where it is (tiltrow's
// tilt, which a re-placing keeps).
static double TurnDeg(const P &p, const P &n, const Join &j) {
    return EdgeTurn(edgesnap::Place(p, n, j, kHead), p.pose, edgesnap::Stacked(j.rel)) * 180 / M_PI;
}

// A tilted row above the centre row (#22 with #24): U1 above C at its left edge, U2 beside it, the row
// tilted 30 degrees toward the head on its bottom edge (tiltrow). U1 resized: the row stays tilted 30
// degrees and joined, and U2 slides out with it.
static void tilted() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675), c, Rel::Above, Point::Left);
    const P u2 = JoinedTo(Facing(3, -35, 2, 0.8, 1.2, 0.675), u1, Rel::Right, Point::Bottom);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Left}}, {3, {2, Rel::Right, Point::Bottom}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1, u2}, joins, 1, 2, kHead);
    const auto poses = tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30));
    const P t1 = With(u1, poses.at(2)), t2 = With(u2, poses.at(3));
    const double was1 = TurnDeg(t1, c, joins.at(2)), was2 = TurnDeg(t2, t1, joins.at(3));
    check("set up: the row above tilted 30 degrees, joined", plan.ok && std::fabs(std::fabs(was1) - 30) < 0.5 &&
                                                                  edgesnap::Holds(t1, c, joins.at(2), kHead) && edgesnap::Holds(t2, t1, joins.at(3), kHead));
    double at[3];
    CentreOf(c, at);
    for (double width : {1.6, 0.9}) {
        const P big = Resize(t1, width, -1, -1);   // (its bottom left kept: on C's left corner)
        const R r = Resized(std::vector<P>{c, big, t2}, joins, 2, 1, at, kHead, &t1);
        const P a1 = After(r, big), a2 = After(r, t2);
        char what[120];
        std::snprintf(what, sizeof what, "tilted row, U1 %s: still tilted 30 degrees, U2 turned as it was", width > 1.2 ? "grown" : "shrunk");
        check(what, std::fabs(TurnDeg(a1, c, joins.at(2)) - was1) < 0.5 && std::fabs(TurnDeg(a2, a1, joins.at(3)) - was2) < 0.5);
        check("...joined", edgesnap::Holds(a1, c, joins.at(2), kHead) && edgesnap::Holds(a2, a1, joins.at(3), kHead) && r.changed.empty());
        check("...U2 slid with U1's edge, corner to corner", r.poses.count(3) && CornerGap(a2, -0.6, -0.3375, a1, width / 2, -a1.height / 2) < 1e-3);
    }
}

// A grab between the centre panel and the tilted row above it resizes both (vrresizeboth.cpp; Sol, #22
// round 2): placed in one go, each measured as it was before, the row stays tilted 30 degrees on C's new
// top edge, joined, and its neighbour comes with it.
static void bothTilted() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675), c, Rel::Above, Point::Left);
    const P u2 = JoinedTo(Facing(3, -35, 2, 0.8, 1.2, 0.675), u1, Rel::Right, Point::Bottom);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Left}}, {3, {2, Rel::Right, Point::Bottom}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1, u2}, joins, 1, 2, kHead);
    const auto poses = tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30));
    const P t1 = With(u1, poses.at(2)), t2 = With(u2, poses.at(3));
    const double was1 = TurnDeg(t1, c, joins.at(2)), was2 = TurnDeg(t2, t1, joins.at(3));
    // C grown from its bottom left (its top edge up 9 cm), U1 shrunk from its top left (its bottom edge up)
    const P c2 = Resize(c, 1.92, -1, -1), s1 = Resize(t1, 1.0, -1, 1);
    double at[3];
    CentreOf(c2, at);
    const R r = Resized(std::vector<P>{c2, s1, t2}, joins, std::vector<int>{1, 2}, 1, at, kHead, std::map<int, P>{{1, c}, {2, t1}});
    const P a1 = After(r, s1), a2 = After(r, t2);
    check("both of a grab between C and the tilted row: C stays as resized", !r.poses.count(1));
    check("...U1 on C's new top left corner, joined", edgesnap::Holds(a1, c2, joins.at(2), kHead) && CornerGap(a1, -0.5, -0.28125, c2, -0.96, 0.54) < 1e-3);
    check("...still tilted 30 degrees", std::fabs(TurnDeg(a1, c2, joins.at(2)) - was1) < 0.5);
    check("...U2 with it, turned as it was", edgesnap::Holds(a2, a1, joins.at(3), kHead) && std::fabs(TurnDeg(a2, a1, joins.at(3)) - was2) < 0.5);
}


// Hiding a joined panel closes its row up toward the centre panel, and showing it again opens the row back
// out (#23, as decided on #5 point 9): a hidden panel is a ghost of no width, so the panels past it slide in
// by its width, rows above them riding along where their row has room, and back out when it's shown.
static R Close(const std::vector<P> &shown, const std::vector<P> &hidden, const std::map<int, Join> &joins, int id, const P &centre) {
    double at[3];
    CentreOf(centre, at);
    return HideSlide(shown, hidden, joins, id, false, centre.id, at, kHead);
}
static R Open(const std::vector<P> &shown, const std::vector<P> &hidden, const std::map<int, Join> &joins, int id, const P &centre) {
    double at[3];
    CentreOf(centre, at);
    return HideSlide(shown, hidden, joins, id, true, centre.id, at, kHead);
}
static std::vector<P> Moved(const R &r, std::vector<P> ps) {
    for (P &p : ps) p = After(r, p);
    return ps;
}

static void hideInRow() {
    const Row w;
    // A hidden: D slides in onto C's right edge, by A's 1.6 m
    const R r = Close({w.c, w.d, w.l, w.ll}, {w.a}, w.joins, 2, w.c);
    const P d2 = After(r, w.d);
    check("A hidden: D slides in onto C's right edge, corner to corner", r.ok && CornerGap(d2, -0.6, 0, w.c, 0.8, 0) < 1e-3);
    check("...toward the centre panel", FromCentre(d2.pose, w.c) < FromCentre(w.d.pose, w.c) - 1.0);
    check("...C, L and LL stay, A isn't moved", !r.poses.count(1) && !r.poses.count(4) && !r.poses.count(5) && !r.poses.count(2));
    check("...no join changed: D's to A kept, to judge when A's shown", r.changed.empty() && JoinAfter(r, 3) == w.joins.at(3) &&
                                                                            JoinAfter(r, 2) == w.joins.at(2));
    // shown again: A back where it was, D back out on its edge
    const R s = Open({w.c, d2, w.l, w.ll, w.a}, {}, w.joins, 2, w.c);
    const P a3 = After(s, w.a), d3 = After(s, d2);
    check("A shown again: back where it was", SamePose(a3.pose, w.a.pose, 1e-3));
    check("...D slides back out, where it was, joined", SamePose(d3.pose, w.d.pose, 1e-3) && Holding(s, d2, w.a));
    check("...nothing else moves, no join changed", !s.poses.count(1) && !s.poses.count(4) && !s.poses.count(5) && s.changed.empty());

    // the left side the same: L hidden, LL slides right onto C's left edge
    const R l = Close({w.c, w.a, w.d, w.ll}, {w.l}, w.joins, 4, w.c);
    check("L hidden: LL slides in onto C's left edge", CornerGap(After(l, w.ll), 0.5, 0, w.c, -0.8, 0) < 1e-3 && !l.poses.count(2));
    // the outermost hidden: nothing past it, nothing moves
    const R e = Close({w.c, w.a, w.l, w.ll}, {w.d}, w.joins, 3, w.c);
    check("D, the row's end, hidden: nothing moves", e.ok && e.poses.empty() && e.changed.empty());
}

static void hideCentre() {
    const Row w;
    // C hidden: its centre point stays, both sides close in by half its width
    const R r = Close({w.a, w.d, w.l, w.ll}, {w.c}, w.joins, 1, w.c);
    const P a2 = After(r, w.a), l2 = After(r, w.l), d2 = After(r, w.d), ll2 = After(r, w.ll);
    double cl[3], ar[3], lr[3];
    CentreOf(w.c, cl);
    edgesnap::At(a2, -0.8, 0, ar), edgesnap::At(l2, 0.6, 0, lr);
    check("the centre panel hidden: A's left edge's middle at its centre point",
          std::hypot(ar[0] - cl[0], ar[1] - cl[1], ar[2] - cl[2]) < 1e-3);
    check("...and L's right edge's middle", std::hypot(lr[0] - cl[0], lr[1] - cl[1], lr[2] - cl[2]) < 1e-3);
    check("...D and LL ride in with them, joined", Holding(r, w.d, w.a) && Holding(r, w.ll, w.l) &&
                                                     FromCentre(d2.pose, w.c) < FromCentre(w.d.pose, w.c) - 0.5 &&
                                                     FromCentre(ll2.pose, w.c) < FromCentre(w.ll.pose, w.c) - 0.4);
    check("...C isn't moved, no join changed", !r.poses.count(1) && r.changed.empty());
    const R s = Open(Moved(r, {w.a, w.d, w.l, w.ll, w.c}), {}, w.joins, 1, w.c);
    check("C shown again: every panel back where it was",
          SamePose(After(s, a2).pose, w.a.pose, 1e-3) && SamePose(After(s, d2).pose, w.d.pose, 1e-3) &&
              SamePose(After(s, l2).pose, w.l.pose, 1e-3) && SamePose(After(s, ll2).pose, w.ll.pose, 1e-3) && !s.poses.count(1));
}

// Panels with a gap between them don't slide: G, right of D but not joined to it, stays when A's hidden.
static void hideGap() {
    const Row w;
    const P g = Facing(9, -125, 2, 0, 1.0, 0.5625);
    const R r = Close({w.c, w.d, w.l, w.ll, g}, {w.a}, w.joins, 2, w.c);
    check("a panel not joined, past the hidden one: it stays", r.poses.count(3) && !r.poses.count(9));
}

// Rows above: U above D rides along as D slides in, where its row has room; V just left of U (touching,
// not joined) in its way: U stays, its join to D broken. A panel standing on the hidden one stays.
static void hideRowsAbove() {
    const Row w;
    const P u = JoinedTo(Facing(6, -80, 2, 0.8, 1.0, 0.5625), w.d, Rel::Above, Point::Left);
    std::map<int, Join> joins = w.joins;
    joins[6] = {3, Rel::Above, Point::Left};
    const R r = Close({w.c, w.d, w.l, w.ll, u}, {w.a}, joins, 2, w.c);
    check("the row above D rides along, joined", r.poses.count(6) && Holding(r, u, w.d) && r.stayed.empty());
    const P v = JoinedTo(Facing(9, -60, 2, 0.8, 1.0, 0.5625), u, Rel::Left, Point::Centre);
    const R s = Close({w.c, w.d, w.l, w.ll, u, v}, {w.a}, joins, 2, w.c);
    check("...no room (a panel where it would go): it stays, its join to D broken",
          !s.poses.count(6) && Has(s.stayed, 6) && !JoinAfter(s, 6).on() && Has(s.changed, 6) && s.poses.count(3));

    // T above A: what it stood on is gone, so it stays, its join kept for when A's back
    const P t = JoinedTo(Facing(7, -45, 2, 0.8, 1.0, 0.5625), w.a, Rel::Above, Point::Centre);
    joins = w.joins;
    joins[7] = {2, Rel::Above, Point::Centre};
    const R o = Close({w.c, w.d, w.l, w.ll, t}, {w.a}, joins, 2, w.c);
    check("a panel standing on the hidden one stays, its join kept", !o.poses.count(7) && JoinAfter(o, 7) == joins.at(7));
    const R b = Open(Moved(o, {w.c, w.d, w.l, w.ll, t, w.a}), {}, joins, 2, w.c);
    check("...A shown again under it: still joined", !b.poses.count(7) && Holding(b, t, w.a) && b.changed.empty());
}

// Two hidden in one row, C - A - D - E: A, then D. Each shown again opens its part back out.
static void hideTwo() {
    const Row w;
    const P e = JoinedTo(Facing(10, -110, 2, 0, 1.0, 0.5625), w.d, Rel::Right, Point::Centre);
    std::map<int, Join> joins = w.joins;
    joins[10] = {3, Rel::Right, Point::Centre};
    const R r1 = Close({w.c, w.d, e}, {w.a}, joins, 2, w.c);
    const P d1 = After(r1, w.d), e1 = After(r1, e);
    const R r2 = Close({w.c, e1}, {w.a, w.d}, joins, 3, w.c);
    const P e2 = After(r2, e1);
    check("A then D hidden: E on C's right edge", CornerGap(e2, -0.5, 0, w.c, 0.8, 0) < 1e-3);
    const R r3 = Open({w.c, e2, w.a}, {w.d}, joins, 2, w.c);
    const P e3 = After(r3, e2);
    check("A shown again (D still hidden): E on A's right edge", !r3.poses.count(2) && CornerGap(e3, -0.5, 0, w.a, 0.8, 0) < 1e-3);
    const R r4 = Open({w.c, e3, w.a, w.d}, {}, joins, 3, w.c);
    check("D shown again: D and E back where they were", SamePose(After(r4, w.d).pose, w.d.pose, 1e-3) && SamePose(After(r4, e3).pose, e.pose, 1e-3));
    (void)d1;
}

// A tilted row above C (Tilt row, #24): U1 - U2 - U3 tilted 30 degrees on their bottom edge. U2 hidden: U3
// slides in onto U1's edge, still tilted; shown again, it goes back as it was.
static void hideTilted() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675), c, Rel::Above, Point::Left);
    const P u2 = JoinedTo(Facing(3, -35, 2, 0.8, 1.2, 0.675), u1, Rel::Right, Point::Bottom);
    const P u3 = JoinedTo(Facing(4, -70, 2, 0.8, 1.2, 0.675), u2, Rel::Right, Point::Bottom);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Left}}, {3, {2, Rel::Right, Point::Bottom}}, {4, {3, Rel::Right, Point::Bottom}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1, u2, u3}, joins, 1, 2, kHead);
    const auto poses = tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30));
    const P t1 = With(u1, poses.at(2)), t2 = With(u2, poses.at(3)), t3 = With(u3, poses.at(4));
    const double was = TurnDeg(t3, t2, joins.at(4));
    const R r = Close({c, t1, t3}, {t2}, joins, 3, c);
    const P a3 = After(r, t3);
    check("a tilted row's panel hidden: the next slides in onto U1's edge", CornerGap(a3, -0.6, -0.3375, t1, 0.6, -0.3375) < 1e-3);
    check("...still tilted as it was", std::fabs(TurnDeg(a3, t1, Join{2, Rel::Right, Point::Bottom}) - was) < 0.5);
    const R s = Open({c, t1, a3, t2}, {}, joins, 3, c);
    check("...shown again: it goes back as it was", SamePose(After(s, a3).pose, t3.pose, 1e-3) && !s.poses.count(3) && s.changed.empty());
}

// A resize past a closed-up hidden panel (Sol, #23 round 3): A hidden, D slid onto C's edge; C grown, D
// slides out with C's edge, the hidden A a ghost between them.
static void resizePastHidden() {
    const Row w;
    const R r = Close({w.c, w.d, w.l, w.ll}, {w.a}, w.joins, 2, w.c);
    const P d2 = After(r, w.d);
    const P big = Resize(w.c, 2.0, -1, 0);   // (grown 0.4 m at its right edge)
    double at[3];
    CentreOf(big, at);
    const R g = Resized(std::vector<P>{big, d2, w.l, w.ll}, w.joins, std::vector<int>{1}, 1, at, kHead, {}, {w.a});
    check("C grown with A hidden: D slides out onto C's new right edge", g.poses.count(3) && CornerGap(After(g, d2), -0.6, 0, big, 1.0, 0) < 1e-3);
    check("...D's join to A kept, A not moved", JoinAfter(g, 3) == w.joins.at(3) && !g.poses.count(2));
}

// A row with no centre panel in it, X - G - Y (Sol, #23 round 4): G hidden, Y closes onto X, X its root.
// Y grown later by its right edge, the centre point at G's old place: a hidden panel is never the root of a
// resize (it would stay there, and X go onto it), so Y, nearest of the rest, is, and X stays.
static void ghostNotRoot() {
    const P x = Facing(11, 40, 2, 0, 1.2, 0.675);
    const P g = JoinedTo(Facing(12, 0, 2, 0, 1.6, 0.9), x, Rel::Right, Point::Centre);
    const P y = JoinedTo(Facing(13, -40, 2, 0, 1.2, 0.675), g, Rel::Right, Point::Centre);
    const std::map<int, Join> joins = {{12, {11, Rel::Right, Point::Centre}}, {13, {12, Rel::Right, Point::Centre}}};
    double nearX[3];
    CentreOf(x, nearX);
    const R r = HideSlide(std::vector<P>{x, y}, std::vector<P>{g}, joins, 12, false, -1, nearX, kHead);
    const P y2 = After(r, y);
    check("no centre panel: G hidden, Y closes onto X", !r.poses.count(11) && CornerGap(y2, -0.6, 0, x, 0.6, 0) < 1e-3);
    double nearG[3];
    CentreOf(g, nearG);
    const R s = Resized(std::vector<P>{x, Resize(y2, 1.4, -1, 0)}, joins, std::vector<int>{13}, -1, nearG, kHead, {}, {g});
    check("...Y resized, the centre point by G's old place: X stays", s.ok && !s.poses.count(11));
    // G itself nearest the centre point as it's hidden: it roots its own group, so both sides close in by half
    const R h = HideSlide(std::vector<P>{x, y}, std::vector<P>{g}, joins, 12, false, -1, nearG, kHead);
    check("...G hidden nearest the centre point: X and Y both close in onto its middle",
          h.poses.count(11) && h.poses.count(13) && CornerGap(After(h, y), -0.6, 0, g, 0, 0) < 1e-3 && CornerGap(After(h, x), 0.6, 0, g, 0, 0) < 1e-3);
}

// The head 1.6 m behind the arc the row was laid out round (the Frame proof of #23): hiding A and showing it
// again puts D back exactly where it was, its turn and all, as it does with the head at the arc's centre.
static void hideWithTheHeadAside() {
    const Row w;   // (laid out round kHead)
    const double behind[3] = {kHead[0], kHead[1], kHead[2] + 1.6};
    double at[3];
    CentreOf(w.c, at);
    for (int id : {2, 4, 1}) {   // A, L, then C itself
        std::vector<P> shown, hidden;
        for (const P &p : {w.c, w.a, w.d, w.l, w.ll}) (p.id == id ? hidden : shown).push_back(p);
        const R r = HideSlide(shown, hidden, w.joins, id, false, w.c.id, at, behind);
        std::vector<P> back = Moved(r, shown);
        back.push_back(hidden[0]);
        const R s = HideSlide(back, {}, w.joins, id, true, w.c.id, at, behind);
        bool exact = r.ok && s.ok;
        for (const P &p : {w.c, w.a, w.d, w.l, w.ll}) {
            const P moved = After(r, p);
            exact = exact && SamePose(After(s, moved).pose, p.pose, 1e-3);
        }
        char what[96];
        std::snprintf(what, sizeof what, "the head 1.6 m behind the arc: screen %d hidden and shown, every panel back exactly", id + 1);
        check(what, exact);
    }
}

int main() {
    growRight();
    pcPrimary();
    shrinkRight();
    leftSide();
    centreResized();
    stacked();
    moverAbove();
    curved();
    unjoined();
    hidden();
    overlap();
    rowByRow();
    angled();
    onlyNeighbourHidden();
    millimetres();
    tilted();
    bothTilted();
    hideInRow();
    hideCentre();
    hideGap();
    hideRowsAbove();
    hideTwo();
    hideTilted();
    resizePastHidden();
    ghostNotRoot();
    hideWithTheHeadAside();
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
