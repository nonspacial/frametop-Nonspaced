// Edge snapping (screens/edgesnap.h): in at 5 cm and out past it, corner to corner, facing the head, the
// snap points side by side and stacked, curved panels at their real corners, which moves snap, and the
// glow's bars.
#include "../edgesnap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}
static bool near(double a, double b, double tol = 1e-3) { return std::fabs(a - b) < tol; }

struct M {  // as vr::HmdMatrix34_t
    float m[3][4];
};
using namespace edgesnap;
using P = Panel<M>;

static const double kHead[3] = {0, 1.6, 0};

// A panel facing the head, its centre `dist` out at `yawDeg` round it (positive: to the left, as
// posemath::PanelPose), `up` above the eyes, w x h metres.
static P Facing(int id, double yawDeg, double dist, double up, double w, double h, double curve = 0) {
    const double a = yawDeg * M_PI / 180;
    const double at[3] = {kHead[0] - std::sin(a) * dist, kHead[1] + up, kHead[2] - std::cos(a) * dist};
    M head = posemath::Translation<M>(kHead[0], kHead[1], kHead[2]);
    P p;
    p.id = id, p.pose = posemath::FacingPose(at, head), p.width = w, p.height = h, p.curve = curve;
    return p;
}
// p moved by (dx, dy, dz) in the room.
static P Moved(P p, double dx, double dy, double dz) {
    p.pose.m[0][3] += float(dx), p.pose.m[1][3] += float(dy), p.pose.m[2][3] += float(dz);
    return p;
}
static P With(P p, const M &pose) { return p.pose = pose, p; }
static double Apart(const double a[3], const double b[3]) { return std::sqrt(std::pow(a[0] - b[0], 2) + std::pow(a[1] - b[1], 2) + std::pow(a[2] - b[2], 2)); }
static double CornerGap(const P &a, double au, double av, const P &b, double bu, double bv) {
    double x[3], y[3];
    At(a, au, av, x), At(b, bu, bv, y);
    return Apart(x, y);
}
// How far off facing the head the snapped panel is: the head's direction from its centre, across its
// hinge (side by side: its x; stacked: its y), and whether its front is toward the head.
static double Across(const M &p, int axis) {
    const double d[3] = {kHead[0] - p.m[0][3], kHead[1] - p.m[1][3], kHead[2] - p.m[2][3]};
    const double n = std::sqrt(posemath::Dot3(d, d));
    return (d[0] * p.m[0][axis] + d[1] * p.m[1][axis] + d[2] * p.m[2][axis]) / n;
}
static bool FrontToHead(const M &p) { return Across(p, 2) > 0.5; }
// The moved panel right of n, its left edge `gap` m out from n's right edge along n's x, raised `dy`.
static P RightOf(const P &n, const P &like, double gap, double dy) {
    double edge[3];
    At(n, n.width / 2, 0, edge);
    P p = like;
    M pose = n.pose;
    for (int i = 0; i < 3; ++i) pose.m[i][3] = float(edge[i] + n.pose.m[i][0] * (gap + like.width / 2) + n.pose.m[i][1] * dy);
    return With(p, pose);
}

static void sideBySide() {
    const P n = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P m0 = Facing(2, 0, 2, 0, 1.2, 0.675);
    std::vector<P> others = {n};
    Snap<M> s;
    // equal heights first: a 1.6 m panel beside the 1.6 m one
    const P same = Facing(2, 0, 2, 0, 1.6, 0.9);
    check("4.9 cm from the edge: it snaps", Find(RightOf(n, same, 0.049, 0.01), others, kHead, &s));
    check("...to the neighbour's right, at the centre", s.join.to == 1 && s.join.rel == Rel::Right && s.join.point == Point::Centre);
    check("...corner to corner: top corners meet", CornerGap(With(same, s.pose), -0.8, 0.45, n, 0.8, 0.45) < 1e-3);
    check("...and the bottom corners", CornerGap(With(same, s.pose), -0.8, -0.45, n, 0.8, -0.45) < 1e-3);
    check("...facing the head about the shared edge", near(Across(s.pose, 0), 0) && FrontToHead(s.pose));
    check("...turned toward the head, not left flat beside it", s.pose.m[2][0] > 0.05);
    check("5.1 cm: no snap", !Find(RightOf(n, same, 0.051, 0), others, kHead, &s));
    check("touching: snaps", Find(RightOf(n, same, 0, 0), others, kHead, &s) && s.join.rel == Rel::Right);
    // the magnet: anywhere within 5 cm gives the same snapped pose, so the hand pulls 5 cm to let go
    Snap<M> a, b;
    Find(RightOf(n, same, 0.01, 0.02), others, kHead, &a);
    Find(RightOf(n, same, 0.045, -0.02), others, kHead, &b);
    bool same_pose = true;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) same_pose &= near(a.pose.m[i][j], b.pose.m[i][j], 1e-4);
    check("the magnet: the snapped pose is the same anywhere within reach", same_pose);
    // a 1.6 m panel turned 20 degrees about its own up: still its edge, within 60 degrees
    P turned = RightOf(n, same, 0.02, 0);   // (about its left edge)
    turned.pose = posemath::Mul(turned.pose, posemath::Mul(posemath::Translation<M>(-0.8, 0, 0),
                                                           posemath::Mul(posemath::PanelPose<M>(0, 0, 0, 20, 0, 0), posemath::Translation<M>(0.8, 0, 0))));
    check("turned 20 degrees about its edge's line: still snaps", Find(turned, others, kHead, &s));
    P rolled = RightOf(n, same, 0.02, 0);
    rolled.pose = posemath::Mul(rolled.pose, posemath::RollZ<M>(M_PI / 2));
    check("rolled a quarter turn: its edge isn't along the neighbour's, no snap", !Find(rolled, others, kHead, &s));
    check("in front of the neighbour, over it: no snap", !Find(Moved(n, 0.3, 0, 0.3), others, kHead, &s));

    // a smaller panel: the snap points top, centre, bottom, whichever is nearest
    check("a smaller one raised near the top: top", Find(RightOf(n, m0, 0.02, 0.1), others, kHead, &s) && s.join.point == Point::Top);
    check("...its top corner on the neighbour's top corner", CornerGap(With(m0, s.pose), -0.6, 0.3375, n, 0.8, 0.45) < 1e-3);
    check("...facing the head", near(Across(s.pose, 0), 0) && FrontToHead(s.pose));
    check("near the middle: centre", Find(RightOf(n, m0, 0.02, -0.02), others, kHead, &s) && s.join.point == Point::Centre);
    check("...its edge's middle on the neighbour's", CornerGap(With(m0, s.pose), -0.6, 0, n, 0.8, 0) < 1e-3);
    check("lowered near the bottom: bottom", Find(RightOf(n, m0, 0.02, -0.12), others, kHead, &s) && s.join.point == Point::Bottom);
    check("...bottom corner to bottom corner", CornerGap(With(m0, s.pose), -0.6, -0.3375, n, 0.8, -0.45) < 1e-3);
    // left of it
    P left = m0;
    {
        double edge[3];
        At(n, -0.8, 0, edge);
        for (int i = 0; i < 3; ++i) left.pose.m[i][3] = float(edge[i] - n.pose.m[i][0] * (0.03 + 0.6) + n.pose.m[i][1] * 0.11);
    }
    check("left of it, near the top: left, top", Find(left, others, kHead, &s) && s.join.rel == Rel::Left && s.join.point == Point::Top);
    check("...its top right corner on the neighbour's top left", CornerGap(With(m0, s.pose), 0.6, 0.3375, n, -0.8, 0.45) < 1e-3);
    check("...facing the head", near(Across(s.pose, 0), 0) && FrontToHead(s.pose));
    check("past its top altogether, beside: no side snap", !Find(RightOf(n, m0, 0.02, 0.9), others, kHead, &s));
}

// The moved panel above n, its bottom edge `gap` up from n's top edge, slid `dx` along it.
static P AboveOf(const P &n, const P &like, double gap, double dx) {
    double edge[3], l[3], r[3];   // (the middle of the line through its top corners: a curved one's chord)
    At(n, -n.width / 2, n.height / 2, l), At(n, n.width / 2, n.height / 2, r);
    for (int i = 0; i < 3; ++i) edge[i] = (l[i] + r[i]) / 2;
    P p = like;
    M pose = n.pose;
    for (int i = 0; i < 3; ++i) pose.m[i][3] = float(edge[i] + n.pose.m[i][1] * (gap + like.height / 2) + n.pose.m[i][0] * dx);
    return With(p, pose);
}

static void stacked() {
    const P n = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P m0 = Facing(2, 0, 2, 0.9, 1.0, 0.5625);
    std::vector<P> others = {n};
    Snap<M> s;
    check("above, 3 cm up, near the left: above, left", Find(AboveOf(n, m0, 0.03, -0.28), others, kHead, &s) && s.join.rel == Rel::Above &&
                                                         s.join.point == Point::Left);
    check("...bottom left corner on the neighbour's top left", CornerGap(With(m0, s.pose), -0.5, -0.28125, n, -0.8, 0.45) < 1e-3);
    check("...and its bottom right on the neighbour's top edge", CornerGap(With(m0, s.pose), 0.5, -0.28125, n, 0.2, 0.45) < 1e-3);
    check("...facing the head about the shared edge", near(Across(s.pose, 1), 0) && FrontToHead(s.pose));
    check("...tilted toward the head, above the eyes", s.pose.m[2][1] > 0.05);
    check("above, near the middle: centre", Find(AboveOf(n, m0, 0.03, 0.05), others, kHead, &s) && s.join.point == Point::Centre);
    check("...its bottom edge's middle on the neighbour's top edge's", CornerGap(With(m0, s.pose), 0, -0.28125, n, 0, 0.45) < 1e-3);
    check("above, near the right: right", Find(AboveOf(n, m0, 0.03, 0.3), others, kHead, &s) && s.join.point == Point::Right);
    check("...bottom right corner to top right corner", CornerGap(With(m0, s.pose), 0.5, -0.28125, n, 0.8, 0.45) < 1e-3);
    check("6 cm above: no snap", !Find(AboveOf(n, m0, 0.06, 0), others, kHead, &s));
    // below
    P below = With(m0, n.pose);
    {
        double edge[3];
        At(n, 0, -0.45, edge);
        for (int i = 0; i < 3; ++i) below.pose.m[i][3] = float(edge[i] - n.pose.m[i][1] * (0.02 + 0.28125) + n.pose.m[i][0] * 0.29);
    }
    check("below, near the right: below, right", Find(below, others, kHead, &s) && s.join.rel == Rel::Below && s.join.point == Point::Right);
    check("...top right corner to bottom right corner", CornerGap(With(m0, s.pose), 0.5, 0.28125, n, 0.8, -0.45) < 1e-3);
    check("...facing the head", near(Across(s.pose, 1), 0) && FrontToHead(s.pose));
    check("...below the eyes: leaning back, facing up at them", s.pose.m[2][1] < -0.05);
    // the nearer of two neighbours wins
    const P side = RightOf(n, Facing(3, 0, 2, 0, 1.6, 0.9), 0, 0);
    others.push_back(side);
    check("two near: the nearer edge", Find(AboveOf(n, m0, 0.01, -0.28), others, kHead, &s) && s.join.to == 1);
}

static void curved() {
    // two panels curved round the head (radius 2 at 2 m), side by side, and one above
    const P n = Facing(1, 0, 2, 0, 1.6, 0.9, 2);
    P m = Facing(2, -46.5, 2, 0, 1.6, 0.9, 2);   // (1.6 m along the arc to the right is 45.8 degrees: 2.4 cm apart)
    std::vector<P> others = {n};
    Snap<M> s;
    double nc[3], mc[3];
    At(n, 0.8, 0, nc), At(m, -0.8, 0, mc);
    check("curved, side by side within 5 cm: snaps", Apart(nc, mc) < 0.05 && Find(m, others, kHead, &s) && s.join.rel == Rel::Right);
    check("...at their real corners: top corners meet", CornerGap(With(m, s.pose), -0.8, 0.45, n, 0.8, 0.45) < 1e-3);
    check("...and the bottom corners", CornerGap(With(m, s.pose), -0.8, -0.45, n, 0.8, -0.45) < 1e-3);
    check("...facing the head", FrontToHead(s.pose));
    // a flat panel above the curved one, near its left
    const P flat = AboveOf(n, Facing(2, 0, 2, 0.9, 1.0, 0.5625), 0.02, -0.3);
    check("flat above curved, near the left: above, left", Find(flat, others, kHead, &s) && s.join.rel == Rel::Above && s.join.point == Point::Left);
    check("...its corner on the curved panel's real top left corner", CornerGap(With(flat, s.pose), -0.5, -0.28125, n, -0.8, 0.45) < 1e-3);
    double r[3], q[3], l[3];
    At(n, 0.8, 0.45, r), At(n, -0.8, 0.45, l), At(With(flat, s.pose), 0.5, -0.28125, q);
    double t[3], d[3];
    for (int i = 0; i < 3; ++i) t[i] = r[i] - l[i], d[i] = q[i] - l[i];
    double c[3];
    Cross(t, d, c);
    check("...its bottom edge on the line through the curved panel's top corners", Len(c) / Len(t) < 1e-3);
    // (Sol, #20 round 1) a flat panel as wide as the 1.6 m curved one's corners are apart (2 m radius:
    // 1.558 m) over it: snapped, both corner gaps 0, its edge's middle 15.8 cm in front of the curved one's
    // surface middle. The join holds, and 2 cm further up it still snaps: the edge goes by the corners'
    // line, not the curved surface
    {
        const P wide = Facing(2, 0, 2, 0, 4 * std::sin(0.4), 0.9);
        const double hw = 2 * std::sin(0.4);
        const Join j{1, Rel::Above, Point::Centre};
        const P on = With(wide, Place(wide, n, j, kHead));
        check("flat over curved, as wide as its chord: corner to corner", CornerGap(on, -hw, -0.45, n, -0.8, 0.45) < 1e-3 &&
                                                                             CornerGap(on, hw, -0.45, n, 0.8, 0.45) < 1e-3);
        check("...its join holds", Holds(on, n, j, kHead));
        const P up = Moved(on, 0, 0.02, 0);
        check("...2 cm up: it snaps, at the centre", Find(up, others, kHead, &s) && s.join == j);
        check("...6 cm up: it doesn't", !Find(Moved(on, 0, 0.06, 0), others, kHead, &s));
    }
    // curved above curved, the same radius, narrower: its chord's middle on the other's
    // (from its place on the corners' line, 2 cm up and 3 cm right: its own chord is 6.2 cm in front of its
    // centre, the 1.6 m one's 15.8 cm in front of its)
    const P narrow = Facing(2, 0, 2, 0, 1.0, 0.5625, 2);
    const P top = Moved(With(narrow, Place(narrow, n, Join{1, Rel::Above, Point::Centre}, kHead)), 0.03, 0.02, 0);
    check("curved above curved, near the middle: centre", Find(top, others, kHead, &s) && s.join.rel == Rel::Above && s.join.point == Point::Centre);
    double tl[3], tr[3], nl[3], nr[3];
    At(With(top, s.pose), -0.5, -0.28125, tl), At(With(top, s.pose), 0.5, -0.28125, tr), At(n, -0.8, 0.45, nl), At(n, 0.8, 0.45, nr);
    double tm[3], nm[3];
    for (int i = 0; i < 3; ++i) tm[i] = (tl[i] + tr[i]) / 2, nm[i] = (nl[i] + nr[i]) / 2;
    check("...the chords' middles meet", Apart(tm, nm) < 1e-3);
}

static void holds() {
    const P n = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P m0 = Facing(2, 0, 2, 0, 1.2, 0.675);
    std::vector<P> others = {n};
    Snap<M> s;
    Find(RightOf(n, m0, 0.03, 0.1), others, kHead, &s);
    const P snapped = With(m0, s.pose);
    check("a snapped panel's join holds where it is", Holds(snapped, n, s.join, kHead));
    check("...not at another snap point", !Holds(snapped, n, Join{1, Rel::Right, Point::Centre}, kHead));
    check("...not after its neighbour moved 3 cm away", !Holds(snapped, Moved(n, -0.03, 0, 0), s.join, kHead));
    check("...still after both moved together (a reset)", Holds(Moved(snapped, 0.4, 0.1, -0.2), Moved(n, 0.4, 0.1, -0.2), s.join, kHead));
    // placed again with a new curve (the drop fits it): the corners meet again
    P curvedNow = snapped;
    curvedNow.curve = 2;
    check("its curve changed: the corner's off", CornerGap(curvedNow, -0.6, 0.3375, n, 0.8, 0.45) > 2e-3);
    curvedNow.pose = Place(curvedNow, n, s.join, kHead);
    check("...placed again: corner to corner", CornerGap(curvedNow, -0.6, 0.3375, n, 0.8, 0.45) < 1e-3 && Holds(curvedNow, n, s.join, kHead));
    // (Sol, #24 round 1) A join kept through a turn about the shared edge (the bar menu's Tilt) holds by
    // where the edges are, wherever the turn has taken the panel's centre; only folded back over its
    // neighbour, it doesn't. Finding a new snap still wants it on the far side (Measure).
    const Join above = {1, Rel::Above, Point::Right};
    P up = m0;
    up.pose = Place(up, n, above, kHead);
    const double hinge[3] = {0, -0.3375, 0};
    for (double deg : {40.0, 65.0, 75.0, -60.0}) {
        const P t = With(up, posemath::TurnAbout(up.pose, hinge, posemath::RotX<M>(deg * M_PI / 180)));
        char what[80];
        std::snprintf(what, sizeof what, "tilted %.0f degrees on the shared edge: the join holds", deg);
        check(what, Holds(t, n, above, kHead));
    }
    // (Sol, #24 round 2) Folding is judged from where a snap faces it at the hinge (the turn a tilt added),
    // not the planes' own angle: a 0.9 m panel snapped above an equally tall one 1 m away already stands
    // 48.5 degrees off its plane, and 75 degrees of tilt takes it to 123.5. At 1 m and 2 m, 75 degrees
    // either way holds; folded flat back over the centre panel, it doesn't.
    for (double dist : {1.0, 2.0}) {
        const P c = Facing(1, 0, dist, 0, 1.6, 0.9);
        P top = Facing(2, 0, dist, 0, 1.6, 0.9);
        top.pose = Place(top, c, Join{1, Rel::Above, Point::Centre}, kHead);
        const Join j = {1, Rel::Above, Point::Centre};
        const double h[3] = {0, -0.45, 0};
        double ty[3], cy[3];
        posemath::Column(top.pose, 1, ty), posemath::Column(c.pose, 1, cy);
        const double off = std::acos(std::clamp(posemath::Dot3(ty, cy), -1.0, 1.0)) * 180 / M_PI;
        char what[120];
        std::snprintf(what, sizeof what, "%.0f m: snapped facing you, %.1f degrees off the centre panel's plane", dist, off);
        check(what, dist > 1.5 || near(off, 48.5, 0.6));
        for (double deg : {75.0, -75.0}) {
            const P t = With(top, posemath::TurnAbout(top.pose, h, posemath::RotX<M>(deg * M_PI / 180)));
            std::snprintf(what, sizeof what, "%.0f m: tilted %.0f degrees from facing you, the join holds", dist, deg);
            check(what, Holds(t, c, j, kHead));
        }
        // folded back flat over the centre panel: turned about the hinge until its up is the centre panel's down
        double a = 0;
        for (double best = -2, d = 0; d < 360; d += 0.25) {
            const M q = posemath::TurnAbout(top.pose, h, posemath::RotX<M>(d * M_PI / 180));
            const double v = -(q.m[0][1] * c.pose.m[0][1] + q.m[1][1] * c.pose.m[1][1] + q.m[2][1] * c.pose.m[2][1]);
            if (v > best) best = v, a = d;
        }
        std::snprintf(what, sizeof what, "%.0f m: folded flat back over it (%.0f degrees from facing you), not", dist, a > 180 ? 360 - a : a);
        check(what, !Holds(With(top, posemath::TurnAbout(top.pose, h, posemath::RotX<M>(a * M_PI / 180))), c, j, kHead));
    }
    const P folded = With(up, posemath::TurnAbout(up.pose, hinge, posemath::RotX<M>(170 * M_PI / 180)));
    check("folded back over its neighbour: not", !Holds(folded, n, above, kHead));
    check("...nor slid 2 cm along the edge", !Holds(With(up, posemath::TurnAbout(posemath::Mul(up.pose, posemath::Translation<M>(0.02, 0, 0)), hinge,
                                                                                    posemath::RotX<M>(0.5))), n, above, kHead));
    check("...nor lifted 2 cm off it", !Holds(Moved(up, 0, 0.02, 0), n, above, kHead));
    Snap<M> none;
    const P past = With(up, posemath::TurnAbout(up.pose, hinge, posemath::RotX<M>(80 * M_PI / 180)));
    check("a new snap still wants it beyond the edge: tilted 80 degrees, its centre's not", !Find(past, others, kHead, &none) || none.join.rel != Rel::Above);
}

// (Sol, #20 round 3) A panel curved automatically is fitted to the head's distance as it drops (vr.cpp's
// FitCurve: FittedCurve), which moves its corners, then put back on its snap: the preview judges the
// joins to it on that panel (Dropped), as the drop does, not on the panel before the fit.
static void dropped() {
    const double cap = 100 * M_PI / 180;
    check("fitted: the head's distance", near(FittedCurve(3.0, false, 2.0, 1.6, cap), 2.0));
    check("...at least 0.5 m", near(FittedCurve(3.0, false, 0.3, 0.4, cap), 0.5));
    check("...bending no farther than the cap", near(FittedCurve(3.0, false, 0.6, 1.6, cap), 1.6 / cap));
    check("...within a centimetre: as it was", near(FittedCurve(2.005, false, 2.0, 1.6, cap), 2.005));
    check("flat, or set by hand: as it is", FittedCurve(0, false, 2.0, 1.6, cap) == 0 && FittedCurve(3.0, true, 2.0, 1.6, cap) == 3.0);
    // B, curved at 3 m from an earlier drop, dropped 2 m out; A was joined above it at its left where
    // B will be once fitted to 2 m. Judged on B before the fit, the join looks broken (B's top corners
    // 5 cm off); on B as it drops, it holds
    P b = Facing(2, 0, 2, 0, 1.6, 0.9, 3.0);
    P fitted = b;
    fitted.curve = 2.0;
    const P a0 = Facing(1, 0, 2, 0.9, 1.0, 0.5625);
    const Join j{2, Rel::Above, Point::Left};
    const P a = With(a0, Place(a0, fitted, j, kHead));
    check("before the fit: A's join to it looks broken", !Holds(a, b, j, kHead));
    const P drop = Dropped<M>(b, nullptr, Join{}, kHead, FittedCurve(b.curve, false, 2.0, b.width, cap));
    check("as it drops: fitted, and A's join holds", near(drop.curve, 2.0) && Holds(a, drop, j, kHead));
    // snapped as it drops: put back on its neighbour with the fitted curve, corner to corner
    const P n = Facing(3, 0, 2, -0.9, 1.6, 0.9);
    const Join below{3, Rel::Above, Point::Centre};
    const P on = With(b, Place(b, n, below, kHead));   // (snapped with its curve before the fit)
    const P dn = Dropped(on, &n, below, kHead, 2.0);
    check("snapped, as it drops: on its neighbour again with the fitted curve", near(dn.curve, 2.0) && Holds(dn, n, below, kHead) &&
                                                                                 CornerGap(dn, -0.8, -0.45, n, -0.8, 0.45) < 0.03);
}

static void moves() {
    check("the laser's drag snaps", Snaps(Move::LaserDrag));
    check("a hand's pinch snaps", Snaps(Move::HandPinch));
    check("the 3D mouse snaps", Snaps(Move::Mouse3D));
    check("Meta+A's carry snaps", Snaps(Move::MetaCarry));
    check("resets, spins, profiles, presets and commands don't",
          !Snaps(Move::Reset) && !Snaps(Move::Spin) && !Snaps(Move::Profile) && !Snaps(Move::Preset) && !Snaps(Move::Command));
    check("a two-hand turn and Move All Windows don't", !Snaps(Move::TwoHandTurn) && !Snaps(Move::MoveAll));
    // hand input's carries (handinput::Carry): one hand's move snaps, both hands' stretch and turn don't
    check("one hand's carry is a pinch: it snaps", HandCarry(false) == Move::HandPinch && Snaps(HandCarry(false)));
    check("both hands on one panel: a stretch, it doesn't snap", HandCarry(true) == Move::TwoHandStretch && !Snaps(HandCarry(true)));
}

static void names() {
    Rel r;
    Point p;
    check("names read back", Parse("above", &r) && r == Rel::Above && Parse("centre", &p) && p == Point::Centre && !Parse("middle", &p));
    check("side by side: top, centre, bottom", Fits(Rel::Left, Point::Top) && Fits(Rel::Right, Point::Bottom) && !Fits(Rel::Right, Point::Left));
    check("stacked: left, centre, right", Fits(Rel::Above, Point::Left) && Fits(Rel::Below, Point::Centre) && !Fits(Rel::Below, Point::Top));
    check("a join on, one off", Join{2, Rel::Above, Point::Left}.on() && !Join{}.on() && !Join{2, Rel::Above, Point::Top}.on());
}

static void bars() {
    Bar b[2];
    Bars({1, Rel::Right, Point::Top}, 1.2, 0.675, 1.6, 0.9, 0.01, b);
    check("side by side at the top: a bar down the moved panel's left edge, at its top", b[0].vertical && near(b[0].u, -0.59) &&
                                                                                           near(b[0].v, 0.3375 - b[0].length / 2));
    check("...and one down the neighbour's right edge, at its top", b[1].vertical && near(b[1].u, 0.79) && near(b[1].v, 0.45 - b[1].length / 2));
    check("...short", b[0].length <= 0.15 && b[1].length <= 0.15);
    Bars({1, Rel::Above, Point::Centre}, 1.0, 0.5625, 1.6, 0.9, 0.01, b);
    check("above, centre: along the moved panel's bottom edge, the neighbour's top, in the middle", !b[0].vertical && !b[1].vertical &&
                                                                                                        near(b[0].v, -0.27125) && near(b[1].v, 0.44) && near(b[0].u, 0) && near(b[1].u, 0));
    Bars({1, Rel::Below, Point::Right}, 1.0, 0.5625, 1.6, 0.9, 0.01, b);
    check("below, right: at the right ends", near(b[0].u, 0.5 - b[0].length / 2) && near(b[1].u, 0.8 - b[1].length / 2) && near(b[1].v, -0.44));
    const auto px = BarTexture(64, 8, kCyan);
    const uint8_t *mid = &px[(4 * 64 + 32) * 4], *corner = &px[0];
    check("the bar: cyan, solid along its middle, clear at its corners", mid[0] == 0x00 && mid[1] == 0xe5 && mid[2] == 0xff && mid[3] > 200 && corner[3] == 0);
}

int main() {
    sideBySide();
    stacked();
    curved();
    holds();
    dropped();
    moves();
    names();
    bars();
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
