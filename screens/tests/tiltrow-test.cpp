// The Tilt row (screens/tiltrow.h): which rows tilt and on which edge, the whole joined row with its
// neighbours' corners still joined, the centre row refusing, rows further out riding along and tilting
// further, curved panels hinged through their corners, the hinge fixed while the laser moves, and a
// click facing it again.
#include "../tiltrow.h"

#include <array>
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
using namespace tiltrow;
using P = Panel<M>;
using edgesnap::Join;
using edgesnap::Point;
using edgesnap::Rel;

static const double kHead[3] = {0, 1.6, 0};

// A panel facing the head, its centre `dist` out at `yawDeg` round it, `up` above the eyes, w x h metres.
static P Facing(int id, double yawDeg, double dist, double up, double w, double h, double curve = 0) {
    const double a = yawDeg * M_PI / 180;
    const double at[3] = {kHead[0] - std::sin(a) * dist, kHead[1] + up, kHead[2] - std::cos(a) * dist};
    P p;
    p.id = id, p.pose = posemath::FacingPose(at, posemath::Translation<M>(kHead[0], kHead[1], kHead[2])), p.width = w, p.height = h, p.curve = curve;
    return p;
}
// A w x h panel joined to n by j, where a snap would have put it.
static P JoinedTo(int id, const P &n, const Join &j, double w, double h, double curve = 0) {
    P p;
    p.id = id, p.width = w, p.height = h, p.curve = curve;
    p.pose = edgesnap::Place(p, n, j, kHead);
    return p;
}
static double Apart(const double a[3], const double b[3]) { return std::sqrt(std::pow(a[0] - b[0], 2) + std::pow(a[1] - b[1], 2) + std::pow(a[2] - b[2], 2)); }
static P With(P p, const M &pose) { return p.pose = pose, p; }
static double Moved(const P &a, const P &b, double u, double v) {   // how far a point of a panel went
    double x[3], y[3];
    edgesnap::At(a, u, v, x), edgesnap::At(b, u, v, y);
    return Apart(x, y);
}
static double ToHead(const P &p, double u, double v) {
    double x[3];
    edgesnap::At(p, u, v, x);
    return Apart(x, kHead);
}
static double CornerGap(const P &a, double au, double av, const P &b, double bu, double bv) {
    double x[3], y[3];
    edgesnap::At(a, au, av, x), edgesnap::At(b, bu, bv, y);
    return Apart(x, y);
}
// The head's direction from the panel's centre along its axis (0 x, 1 y, 2 z).
static double Across(const M &p, int axis) {
    const double d[3] = {kHead[0] - p.m[0][3], kHead[1] - p.m[1][3], kHead[2] - p.m[2][3]};
    return (d[0] * p.m[0][axis] + d[1] * p.m[1][axis] + d[2] * p.m[2][axis]) / std::sqrt(posemath::Dot3(d, d));
}
static double Dot(const M &a, int ca, const M &b, int cb) {
    double x[3], y[3];
    posemath::Column(a, ca, x), posemath::Column(b, cb, y);
    return posemath::Dot3(x, y);
}

// The scene: the centre panel C (0) straight ahead with R (6) joined right of it; above C, a joined row
// L (3), A (1), B (2), A joined above C; above A, O (4); below C, D (5).
struct Scene {
    std::vector<P> ps;
    Joins joins;
    const P &at(int id) const { return *Get(ps, id); }
    void Set(const std::map<int, M> &poses) {
        for (P &p : ps)
            if (poses.count(p.id)) p.pose = poses.at(p.id);
    }
};
static Scene Wall(double curveA = 0, double wA = 1.6) {
    Scene s;
    const P c = Facing(0, 0, 2, 0, 1.6, 0.9);
    s.joins[1] = {0, Rel::Above, Point::Centre};
    const P a = JoinedTo(1, c, s.joins[1], wA, 0.9, curveA);
    s.joins[2] = {1, Rel::Right, Point::Bottom};
    const P b = JoinedTo(2, a, s.joins[2], 1.2, 0.7);
    s.joins[3] = {1, Rel::Left, Point::Bottom};
    const P l = JoinedTo(3, a, s.joins[3], 1.2, 0.7);
    s.joins[4] = {1, Rel::Above, Point::Centre};
    const P o = JoinedTo(4, a, s.joins[4], 1.6, 0.9);
    s.joins[5] = {0, Rel::Below, Point::Centre};
    const P d = JoinedTo(5, c, s.joins[5], 1.6, 0.9);
    s.joins[6] = {0, Rel::Right, Point::Centre};
    const P r = JoinedTo(6, c, s.joins[6], 1.6, 0.9);
    s.ps = {c, a, b, l, o, d, r};
    return s;
}

static void rows() {
    const Scene s = Wall();
    const auto row = Rows(s.ps, s.joins);
    check("rows: joined side by side, one row", row.at(1) == 1 && row.at(2) == 1 && row.at(3) == 1);
    check("rows: joined above is a row of its own", row.at(4) == 4 && row.at(0) == 0 && row.at(6) == 0);
    const auto side = Sides(s.ps, s.joins, 0, kHead);
    check("sides: the centre row is the centre panel's", side.at(0) == Side::Centre && side.at(6) == Side::Centre);
    check("sides: the joined row over it and the row over that are above", side.at(1) == Side::Above && side.at(2) == Side::Above &&
                                                                            side.at(3) == Side::Above && side.at(4) == Side::Above);
    check("sides: under it, below", side.at(5) == Side::Below);
    check("sides: no centre panel, nothing", Sides(s.ps, s.joins, 42, kHead).empty());
    // a loose panel level with the centre panel, round to the left: in the centre row (kde_layout's rows)
    Scene t = s;
    t.ps.push_back(Facing(7, 70, 2, 0.05, 1.6, 0.9));
    check("sides: a loose panel at the centre panel's height is in the centre row", Sides(t.ps, t.joins, 0, kHead).at(7) == Side::Centre);
    // overlapping its height by less than an eighth: above (the dead zone)
    t.ps.back() = Facing(7, 70, 2, 0.9 * (1 - 0.1), 1.6, 0.9);
    check("sides: overlapping it by a tenth: above", Sides(t.ps, t.joins, 0, kHead).at(7) == Side::Above);
    t.ps.back() = Facing(7, 70, 2, 0.9 * (1 - 0.2), 1.6, 0.9);   // (untilted heights: a panel facing you stands its full height)
    check("sides: by a fifth: the centre row", Sides(t.ps, t.joins, 0, kHead).at(7) == Side::Centre);
}

static void refuses() {
    const Scene s = Wall();
    check("the centre panel doesn't tilt", !Make(s.ps, s.joins, 0, 0, kHead).ok);
    check("nor does its row", !Make(s.ps, s.joins, 0, 6, kHead).ok);
    Scene t = s;
    t.ps.push_back(Facing(7, 70, 2, 0.05, 1.6, 0.9));
    check("nor a loose panel level with it", !Make(t.ps, t.joins, 0, 7, kHead).ok);
    check("a panel not in the room: no", !Make(s.ps, s.joins, 0, 42, kHead).ok);
    check("no centre panel in the room: no", !Make(s.ps, s.joins, 42, 1, kHead).ok);
    const Plan<M> pl = Make(s.ps, s.joins, 0, 1, kHead);
    std::set<int> ids;
    for (int id : pl.Ids()) ids.insert(id);
    check("a tilt above moves none of the centre row, nor the row below", !ids.count(0) && !ids.count(6) && !ids.count(5));
}

static void hinges() {
    const Scene s = Wall();
    // pressed on B, beside A: the row tilts on A, the one joined to the centre row
    const Plan<M> up = Make(s.ps, s.joins, 0, 2, kHead);
    check("above: it tilts", up.ok && up.side == Side::Above);
    check("above: hinged on the panel joined to the centre row", up.hingePanel == 1);
    check("above: on its bottom edge", near(up.hinge[1], -0.45) && near(up.hinge[0], 0) && near(up.hinge[2], 0));
    const auto got = Poses(up, Rad(20));
    const P a0 = s.at(1), a1 = With(a0, got.at(1));
    check("above: its bottom corners stay put", Moved(a0, a1, -0.8, -0.45) < 1e-4 && Moved(a0, a1, 0.8, -0.45) < 1e-4);
    check("above: its top comes toward you", ToHead(a1, 0, 0.45) < ToHead(a0, 0, 0.45) - 0.05);
    check("above: still joined to the centre panel", edgesnap::Holds(a1, s.at(0), s.joins.at(1), kHead));
    check("above: turned 20 degrees", near(Dot(a0.pose, 1, a1.pose, 1), std::cos(Rad(20))));
    // (Sol, #24 round 1) far enough that its centre crosses the centre panel's edge plane: still joined
    for (double deg : {65.0, 75.0}) {
        const P far = With(a0, Poses(up, Rad(deg)).at(1));
        const P o = With(s.at(4), Poses(up, Rad(deg)).at(4));
        char what[80];
        std::snprintf(what, sizeof what, "above: at %.0f degrees, still joined to the centre panel, and O to it", deg);
        check(what, edgesnap::Holds(far, s.at(0), s.joins.at(1), kHead) && edgesnap::Holds(o, far, s.joins.at(4), kHead));
    }

    const Plan<M> down = Make(s.ps, s.joins, 0, 5, kHead);
    check("below: it tilts", down.ok && down.side == Side::Below && down.hingePanel == 5);
    check("below: on its top edge", near(down.hinge[1], 0.45));
    const auto dg = Poses(down, Toward(Side::Below, 20));
    const P d0 = s.at(5), d1 = With(d0, dg.at(5));
    check("below: its top corners stay put", Moved(d0, d1, -0.8, 0.45) < 1e-4 && Moved(d0, d1, 0.8, 0.45) < 1e-4);
    check("below: its bottom comes toward you", ToHead(d1, 0, -0.45) < ToHead(d0, 0, -0.45) - 0.05);
    check("below: still joined under the centre panel", edgesnap::Holds(d1, s.at(0), s.joins.at(5), kHead));
    check("toward you: a row above turns its top to its front, a row below its bottom", Toward(Side::Above, 10) > 0 && Toward(Side::Below, 10) < 0);
}

static void joinedRow() {
    Scene s = Wall();
    const Plan<M> pl = Make(s.ps, s.joins, 0, 1, kHead);
    std::set<int> ids;
    for (int id : pl.Ids()) ids.insert(id);
    check("joined row: A, its neighbours B and L, and the row above go together", ids == std::set<int>({1, 2, 3, 4}));
    const auto got = Poses(pl, Rad(25));
    const Scene was = s;
    s.Set(got);
    const P &a = s.at(1), &b = s.at(2), &l = s.at(3);
    check("joined row: B still joined to A", edgesnap::Holds(b, a, s.joins.at(2), kHead));
    check("joined row: L still joined to A", edgesnap::Holds(l, a, s.joins.at(3), kHead));
    check("joined row: B's bottom-left corner on A's bottom-right", CornerGap(b, -0.6, -0.35, a, 0.8, -0.45) < 1e-3);
    {
        // B joined at A's bottom: its left edge on A's right edge, its bottom corner on A's
        double bt[3], at[3];
        edgesnap::At(b, -0.6, 0.35, bt);
        edgesnap::At(a, 0.8, -0.45 + 0.7, at);
        check("joined row: B's top-left corner on A's right edge", Apart(bt, at) < 1e-3);
        check("joined row: L's bottom-right corner on A's bottom-left", CornerGap(l, 0.6, -0.35, a, -0.8, -0.45) < 1e-3);
    }
    check("joined row: B tilts toward you too", ToHead(b, 0, 0.35) < ToHead(was.at(2), 0, 0.35) - 0.03);
    check("joined row: so does L", ToHead(l, 0, 0.35) < ToHead(was.at(3), 0, 0.35) - 0.03);
    // Panels round the head face different ways, so B can't keep its far bottom corner and its corners on
    // A's both: it turns about their shared edge to face you as it did, and that corner comes down. At most
    // a few centimetres more than the least any turn about that edge could do (31.5 cm here at 25 degrees)
    check("joined row: B's far bottom corner moves, as little as facing you allows", Moved(was.at(2), b, 0.6, -0.35) < 0.40);
    {
        Scene t = was;
        t.Set(Poses(Make(was.ps, was.joins, 0, 1, kHead), Rad(10)));
        check("joined row: at 10 degrees, under 14 cm", Moved(was.at(2), t.at(2), 0.6, -0.35) < 0.14);
    }
    check("joined row: the centre row stays", s.at(0).pose.m[0][3] == was.at(0).pose.m[0][3] && s.at(6).pose.m[1][3] == was.at(6).pose.m[1][3]);
    // no tilt: nothing moves (the joins as they were: no jump at the press)
    const auto zero = Poses(Make(was.ps, was.joins, 0, 1, kHead), 0);
    double most = 0;
    for (const auto &[id, p] : zero)
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j) most = std::max(most, double(std::fabs(p.m[i][j] - was.at(id).pose.m[i][j])));
    check("no turn: every panel where it was", most < 1e-4);
    // the head moved since they snapped: still no jump at the press (each keeps its own turn about its join)
    const double away[3] = {0.4, 1.5, 0.3};
    const auto still = Poses(Make(was.ps, was.joins, 0, 1, away), 0);
    most = 0;
    for (const auto &[id, p] : still)
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 4; ++j) most = std::max(most, double(std::fabs(p.m[i][j] - was.at(id).pose.m[i][j])));
    check("no turn, the head elsewhere: every panel where it was", most < 1e-4);
}

static void outerRows() {
    Scene s = Wall();
    const Scene was = s;
    s.Set(Poses(Make(s.ps, s.joins, 0, 1, kHead), Rad(20)));
    const P &a = s.at(1), &o = s.at(4);
    check("outer row: rides along, still joined above A", edgesnap::Holds(o, a, s.joins.at(4), kHead));
    check("outer row: its bottom corners on A's top corners", CornerGap(o, -0.8, -0.45, a, -0.8, 0.45) < 1e-3 && CornerGap(o, 0.8, -0.45, a, 0.8, 0.45) < 1e-3);
    check("outer row: still facing you, as it was (snapped there: where a snap would put it on A now)",
          near(Across(o.pose, 1), Across(was.at(4).pose, 1), 2e-3) && near(Across(o.pose, 1), 0, 2e-3));
    check("outer row: so further tilted than before", ToHead(o, 0, 0.45) < ToHead(was.at(4), 0, 0.45) - 0.05);
    // its own Tilt: it alone, about its bottom edge (A's top), further
    const Plan<M> pl = Make(s.ps, s.joins, 0, 4, kHead);
    check("outer row: tilts on its own", pl.ok && pl.side == Side::Above && pl.hingePanel == 4 && pl.Ids().size() == 1);
    const P o2 = With(o, Poses(pl, Rad(15)).at(4));
    check("outer row: on its bottom edge, A's top", Moved(o, o2, -0.8, -0.45) < 1e-4 && Moved(o, o2, 0.8, -0.45) < 1e-4);
    check("outer row: still joined to A", edgesnap::Holds(o2, a, s.joins.at(4), kHead));
    check("outer row: tilted further than A", near(Dot(o2.pose, 1, a.pose, 1), std::cos(std::acos(Dot(o.pose, 1, a.pose, 1)) + Rad(15)), 2e-3));
    check("outer row: further toward you", ToHead(o2, 0, 0.45) < ToHead(o, 0, 0.45) - 0.05);
}

static void curved() {
    // A curved 2 m round, 1.5 m wide, above the flat centre panel
    Scene s = Wall(2.0, 1.5);
    const Plan<M> pl = Make(s.ps, s.joins, 0, 1, kHead);
    const double sag = 2.0 * (1 - std::cos(0.75 / 2.0));
    check("curved: hinged on the chord through its bottom corners", near(pl.hinge[1], -0.45) && near(pl.hinge[2], sag));
    const P a0 = s.at(1), a1 = With(a0, Poses(pl, Rad(15)).at(1));
    check("curved: its bottom corners stay put", Moved(a0, a1, -0.75, -0.45) < 1e-4 && Moved(a0, a1, 0.75, -0.45) < 1e-4);
    // the edge's middle swings about the chord: s sin 15 up or down, s (1 - cos 15) in depth (research, about 3.6 cm)
    const double mid = Moved(a0, a1, 0, -0.45);
    check("curved: a thin wedge at the edge's middle (about 3.6 cm at 15 degrees)", near(mid, 2 * sag * std::sin(Rad(15) / 2), 1e-3) && near(mid, 0.036, 0.002));
    check("curved: still joined to the centre panel", edgesnap::Holds(a1, s.at(0), s.joins.at(1), kHead));
}

// A laser from the right hand (just under and right of the head) aimed at a point in the room.
static M Laser(const double from[3], const double to[3]) {
    const double head[3] = {from[0] + 2 * (from[0] - to[0]), from[1] + 2 * (from[1] - to[1]), from[2] + 2 * (from[2] - to[2])};
    // FacingPose's z points at `head`: from the laser's origin back away from the target, so -z goes to it
    return posemath::FacingPose(from, posemath::Translation<M>(head[0], head[1], head[2]));
}

static void laser() {
    Scene s = Wall();
    const Plan<M> pl = Make(s.ps, s.joins, 0, 2, kHead);   // pressed on B
    const M plane = pl.from.at(2).pose;                    // its plane at the press
    const double hand[3] = {0.25, 1.3, -0.3};
    double target[3];
    edgesnap::At(s.at(2), 0, -0.25, target);               // the menu, low on B
    double x, y;
    check("laser: on the pressed panel", posemath::RayOnPlane(plane, Laser(hand, target), &x, &y) && near(x, 0, 1e-3) && near(y, -0.25, 1e-3));
    const Lever lever = MakeLever(y, s.at(2).height);
    check("laser: the lever is the panel's height", near(lever.length, 0.7));
    double hinge0[2][3];
    edgesnap::At(s.at(1), -0.8, -0.45, hinge0[0]), edgesnap::At(s.at(1), 0.8, -0.45, hinge0[1]);
    bool fixed = true, rising = true, same = true;
    double last = -1;
    for (int k = 0; k <= 20; ++k) {
        // the laser sweeps up B; the panels move under it every step
        double aim[3] = {target[0], target[1] + 0.02 * k, target[2]};
        const M l = Laser(hand, aim);
        double hx, hy;
        if (!posemath::RayOnPlane(plane, l, &hx, &hy)) { fixed = false; break; }
        const double a = Angle(lever, hy);
        s.Set(Poses(pl, a));
        double h[3];
        for (int c = 0; c < 2; ++c) {
            edgesnap::At(s.at(1), c ? 0.8 : -0.8, -0.45, h);
            fixed = fixed && Apart(h, hinge0[c]) < 1e-4;
        }
        rising = rising && a > last - 1e-12;
        last = a;
        // read again after the move, the laser held: the same angle (no feedback)
        double hx2, hy2;
        posemath::RayOnPlane(plane, l, &hx2, &hy2);
        same = same && Angle(lever, hy2) == a;
    }
    check("laser: the hinge stays put while the laser sweeps", fixed);
    check("laser: up turns it further, a step at a time", rising && last > Rad(10));
    check("laser: the panels moving under it don't change the angle (read on the plane at the press)", same);
    check("laser: up tips a row above toward you", ToHead(s.at(1), 0, 0.45) < ToHead(Wall().at(1), 0, 0.45));
    check("laser: as far round as the spot went along the lever", near(Angle(lever, y + 0.07), 0.1) && near(Angle(lever, y - 0.07), -0.1));
    check("laser: along the plane, no spot", !posemath::RayOnPlane(plane, posemath::Mul(plane, posemath::RotX<M>(M_PI / 2)), &x, &y));
}

static void face() {
    Scene s = Wall();
    const Plan<M> first = Make(s.ps, s.joins, 0, 1, kHead);
    check("face: snapped where it is, it already faces you", near(FaceAngle(first), 0, 2e-3));
    s.Set(Poses(first, Rad(30)));
    const Plan<M> pl = Make(s.ps, s.joins, 0, 2, kHead);
    const double f = FaceAngle(pl);
    check("face: 30 degrees tilted, the click turns it back", near(f, -Rad(30), 2e-3));
    const auto got = Poses(pl, f);
    const P a = With(s.at(1), got.at(1));
    check("face: then it faces you about its hinge", std::fabs(Across(a.pose, 1)) < 2e-3 && Across(a.pose, 2) > 0.9);
    check("face: its hinge didn't move", Moved(s.at(1), a, -0.8, -0.45) < 1e-4);
    check("face: its row came with it", edgesnap::Holds(With(s.at(2), got.at(2)), a, s.joins.at(2), kHead));
    // the hold snaps to facing within 2 degrees; a click is under 2 degrees or 1.5 cm of laser
    check("snap: within 2 degrees of facing, facing", Snapped(f + Rad(1.5), f) == f && Snapped(f + Rad(2.5), f) == f + Rad(2.5));
    const Lever lever = MakeLever(0, 0.7);
    check("click: let go having turned under 2 degrees", Tap(lever, Rad(1.9)) && !Tap(lever, Rad(3)));
    check("click: or under 1.5 cm of laser on a big panel", Tap(MakeLever(0, 0.2), Rad(4)) && !Tap(MakeLever(0, 0.2), Rad(5)));
    check("lever: a small panel's no shorter than 12 cm", near(MakeLever(0, 0.05).length, posemath::kLeastLever));
}

// (review, #24) A loose panel's side is read from where it stands untilted (its hinge edge and its
// height), so tilting it never moves it into the centre row: its Tilt stays offered mid-hold, and a
// click or `tilt N face` can always bring it back.
static void loose() {
    Scene s = Wall();
    s.ps.push_back(Facing(7, 60, 2, 0.9, 1.2, 1.0));   // 0.9 m up, 1 m tall, joined to nothing
    check("loose: above the centre row", Sides(s.ps, s.joins, 0, kHead).at(7) == Side::Above && Offered(s.ps, s.joins, 0, 7, kHead));
    const Plan<M> first = Make(s.ps, s.joins, 0, 7, kHead);
    for (double deg : {30.0, 60.0, 75.0, -60.0}) {
        Scene t = s;
        t.Set(Poses(first, Rad(deg)));
        char what[96];
        std::snprintf(what, sizeof what, "loose: tilted %.0f degrees, still above, Tilt still offered", deg);
        check(what, Sides(t.ps, t.joins, 0, kHead).at(7) == Side::Above && Offered(t.ps, t.joins, 0, 7, kHead) && Make(t.ps, t.joins, 0, 7, kHead).ok);
        const Plan<M> back = Make(t.ps, t.joins, 0, 7, kHead);
        const P faced = With(t.at(7), Poses(back, FaceAngle(back)).at(7));
        std::snprintf(what, sizeof what, "loose: from %.0f degrees, the click faces it again on the same hinge", deg);
        check(what, back.ok && std::fabs(Across(faced.pose, 1)) < 2e-3 && Moved(s.at(7), faced, -0.6, -0.5) < 1e-3);
    }
    // a panel tilted and then counted in the centre row some other way (a join changed): it can still be faced
    Scene t = s;
    t.Set(Poses(first, Rad(50)));
    t.joins[7] = {6, Rel::Right, Point::Centre};   // joined beside R: the centre row's now
    const Tilted left = {{7, Side::Above}};   // (vrtilt.cpp: where the tilt left it)
    check("tilted in the centre row: the click is never refused", Offered(t.ps, t.joins, 0, 7, kHead, left) && Make(t.ps, t.joins, 0, 7, kHead, left).ok);
    const Plan<M> back = Make(t.ps, t.joins, 0, 7, kHead, left);
    const P faced = With(t.at(7), Poses(back, FaceAngle(back)).at(7));
    check("tilted in the centre row: facing again on its hinge, nothing else moving", back.ok && back.Ids().size() == 1 &&
                                                                                       std::fabs(Across(faced.pose, 1)) < 2e-3 && Moved(s.at(7), faced, 0.6, -0.5) < 1e-3);
    check("tilted in the centre row, not by a tilt: no Tilt", !Offered(t.ps, t.joins, 0, 7, kHead));
    t.Set({{7, faced.pose}});
    check("facing again in the centre row: no Tilt any more", !Offered(t.ps, t.joins, 0, 7, kHead, left));
    check("the centre panel: never", !Offered(s.ps, s.joins, 0, 0, kHead, {{0, Side::Above}}));
    check("facing in the centre row: still no Tilt", !Offered(s.ps, s.joins, 0, 6, kHead));
}

// (Sol, #24 round 1) A panel faced back alone (in the centre row now) may only face back: a hold or a
// command doesn't tilt it further.
static void faceOnly() {
    Scene s = Wall();
    s.ps.push_back(Facing(7, 60, 2, 0.9, 1.2, 1.0));
    s.Set(Poses(Make(s.ps, s.joins, 0, 7, kHead), Rad(50)));
    s.joins[7] = {6, Rel::Right, Point::Centre};
    const Plan<M> pl = Make(s.ps, s.joins, 0, 7, kHead, {{7, Side::Above}});
    const double f = FaceAngle(pl);
    check("face only: the plan says so", pl.ok && pl.faceOnly);
    check("face only: a hold or a command turns it nowhere", Turn(pl, Rad(30), f) == 0 && Turn(pl, -Rad(10), f) == 0);
    check("face only: facing it is what it does", near(Turn(pl, f, f), f));
    const Plan<M> row = Make(s.ps, s.joins, 0, 1, kHead);
    check("a row above: not face only, held as far as the limit", !row.faceOnly && near(Turn(row, Rad(30), FaceAngle(row)), Rad(30)) &&
                                                                    near(Turn(row, Rad(200), FaceAngle(row)), Limit(Rad(200), FaceAngle(row))));
}

// (review, #24) One limit for a hold, again and again, and the command: kMaxDeg from facing you.
static void limits() {
    const double face = Rad(10);   // facing is 10 degrees on from here
    check("limit: within 75 degrees of facing, as asked", near(Limit(Rad(40), face), Rad(40)) && near(Limit(Rad(-50), face), Rad(-50)));
    check("limit: no further than 75 degrees from facing", near(Limit(Rad(120), face), face + Rad(kMaxDeg)) && near(Limit(Rad(-90), face), face - Rad(kMaxDeg)));
    Scene s = Wall();
    s.ps.push_back(Facing(7, 60, 2, 0.9, 1.2, 1.0));
    for (int k = 0; k < 3; ++k) {   // three holds of 60 degrees each
        const Plan<M> pl = Make(s.ps, s.joins, 0, 7, kHead);
        s.Set(Poses(pl, Limit(Rad(60), FaceAngle(pl))));
    }
    const Plan<M> pl = Make(s.ps, s.joins, 0, 7, kHead);
    check("limit: three holds of 60 degrees end 75 from facing", near(FaceAngle(pl), -Rad(kMaxDeg), 2e-3));
    check("the command's limit is the hold's", kMaxDeg == posemath::kTiltMaxDeg);
}

// (#52) A PC's display panels tilt about the row with that PC's primary monitor's panel, its centre panel
// (centrepanel.h, as a swap and a slide go by it); the Frame's desktop still about Screen 1's row. The
// Wall's desktop screens (0 to 6) and a PC's panels off to the right, higher: its primary P (10) with Q
// (11) joined beside it, U (13) joined above it and W (12) joined below it, W level with Screen 1.
static void pcCentre() {
    Scene s = Wall();
    const P p = Facing(10, -100, 2, 1.1, 1.6, 0.9);
    s.joins[11] = {10, Rel::Right, Point::Centre};
    s.joins[12] = {10, Rel::Below, Point::Centre};
    s.joins[13] = {10, Rel::Above, Point::Centre};
    s.ps.push_back(p);
    s.ps.push_back(JoinedTo(11, p, s.joins[11], 1.6, 0.9));
    s.ps.push_back(JoinedTo(12, p, s.joins[12], 1.6, 0.9));
    s.ps.push_back(JoinedTo(13, p, s.joins[13], 1.6, 0.9));
    const auto desktop = [](int id) { return id < 10; };
    // as ft-layout tells ft-screens (`centre PC 11 11 12 13 14`), read as CentrePanelsFor reads it
    centrepanel::Table told;
    told.Tell("pc", 10, {10, 11, 12, 13});
    const auto in = [&s](int id) { return Get(s.ps, id) != nullptr; };
    const int centreOfPc = CentreOf(s.ps, told.For(12, in).own, desktop);
    const int centreOfFrame = CentreOf(s.ps, told.For(1, in).own, desktop);
    check("pc centre: a PC's panel goes by its primary's panel", centreOfPc == 10 && CentreOf(s.ps, told.For(13, in).own, desktop) == 10);
    check("pc centre: the Frame's desktop by Screen 1", centreOfFrame == 0);
    check("pc centre: its primary's panel never tilts", !Make(s.ps, s.joins, centreOfPc, 10, kHead).ok && !Offered(s.ps, s.joins, centreOfPc, 10, kHead));
    check("pc centre: nor its row", !Make(s.ps, s.joins, centreOfPc, 11, kHead).ok && !Offered(s.ps, s.joins, centreOfPc, 11, kHead));
    const Plan<M> below = Make(s.ps, s.joins, centreOfPc, 12, kHead);
    check("pc centre: the row under its primary is below, hinged on its own top edge",
          below.ok && below.side == Side::Below && below.hingePanel == 12 && below.Ids().size() == 1);
    const P w = s.at(12), tilted = below.ok ? With(w, Poses(below, Toward(below.side, 20)).at(12)) : w;
    check("pc centre: tilted, its top edge stays on the primary's bottom edge",
          below.ok && Moved(w, tilted, -0.8, 0.45) < 1e-3 && Moved(w, tilted, 0.8, 0.45) < 1e-3 && Moved(w, tilted, 0, -0.45) > 0.1);
    const Plan<M> above = Make(s.ps, s.joins, centreOfPc, 13, kHead);
    check("pc centre: the row over its primary is above, hinged on its bottom edge, nothing else moving",
          above.ok && above.side == Side::Above && above.hingePanel == 13 && above.Ids().size() == 1);
    // the Frame's own desktop: as before, about Screen 1's row
    check("pc centre: the Frame's centre row still doesn't tilt", !Make(s.ps, s.joins, centreOfFrame, 0, kHead).ok && !Make(s.ps, s.joins, centreOfFrame, 6, kHead).ok);
    const Plan<M> a = Make(s.ps, s.joins, centreOfFrame, 1, kHead);
    check("pc centre: the Frame's row over Screen 1 still tilts on its bottom edge", a.ok && a.side == Side::Above && a.hingePanel == 1);
    // its primary's panel not in the room (hidden, or held): Screen 1's, as before #52
    std::vector<P> without;
    for (const P &q : s.ps)
        if (q.id != 10) without.push_back(q);
    check("pc centre: its primary's panel not in the room: Screen 1", CentreOf(without, 10, desktop) == 0);
    check("pc centre: no centre panel at all: Screen 1", CentreOf(s.ps, -1, desktop) == 0);
    std::vector<P> pcOnly;
    for (const P &q : without)
        if (!desktop(q.id)) pcOnly.push_back(q);
    check("pc centre: nor Screen 1 nor a desktop screen: the first panel", CentreOf(pcOnly, 10, desktop) == 11);
}

// (Sol, #52 round 1) Every centre row in the room is kept flat, not only the pressed panel's: Screen 1's
// and each PC's primary monitor's panel's, the rows riding along included. Sol's scene: a PC's primary P
// (10) snapped above Screen 1 (0), a Frame panel F (1) joined beside P. F goes by Screen 1, so its row
// (P's) counted as above it, and a 20 degree tilt on F turned P 20 degrees. Under Screen 1, D (5) and a
// second PC's primary P2 (20) joined below D; over F, a Frame panel G (2).
static void centreRows() {
    Scene s;
    const P c = Facing(0, 0, 2, 0, 1.6, 0.9);
    s.joins[10] = {0, Rel::Above, Point::Centre};
    const P p = JoinedTo(10, c, s.joins[10], 1.6, 0.9);
    s.joins[1] = {10, Rel::Right, Point::Centre};
    const P f = JoinedTo(1, p, s.joins[1], 1.6, 0.9);
    s.joins[2] = {1, Rel::Above, Point::Centre};
    s.joins[5] = {0, Rel::Below, Point::Centre};
    const P d = JoinedTo(5, c, s.joins[5], 1.6, 0.9);
    s.joins[20] = {5, Rel::Below, Point::Centre};
    s.ps = {c, p, f, JoinedTo(2, f, s.joins[2], 1.6, 0.9), d, JoinedTo(20, d, s.joins[20], 1.6, 0.9)};
    centrepanel::Table told;
    told.Tell("pc", 10, {10});
    told.Tell("pc2", 20, {20});
    const auto in = [&s](int id) { return Get(s.ps, id) != nullptr; };
    const auto desktop = [](int id) { return id < 10; };
    const auto plan = [&](int pressed, const Tilted &tilted = {}) {
        const centrepanel::Centres cs = told.For(pressed, in);
        return Make(s.ps, s.joins, CentreOf(s.ps, cs.own, desktop), pressed, kHead, tilted, cs);
    };
    const auto offered = [&](int pressed, const Tilted &tilted = {}) {
        const centrepanel::Centres cs = told.For(pressed, in);
        return Offered(s.ps, s.joins, CentreOf(s.ps, cs.own, desktop), pressed, kHead, tilted, cs);
    };
    const Plan<M> onF = plan(1);
    bool turnsP = false;
    if (onF.ok) turnsP = Moved(p, With(p, Poses(onF, Toward(onF.side, 20)).at(10)), 0, 0.45) > 1e-3;
    check("centre rows: a Frame panel beside a PC's primary doesn't tilt it", !onF.ok && !turnsP);
    check("centre rows: nor is Tilt offered there", !offered(1));
    check("centre rows: the primary itself, neither", !plan(10).ok && !offered(10));
    const Plan<M> onD = plan(5);
    check("centre rows: a row a centre row would ride along on doesn't tilt", !onD.ok && !offered(5));
    const Plan<M> onG = plan(2);
    check("centre rows: a row over them still tilts, alone", onG.ok && onG.Ids() == std::vector<int>{2} && offered(2));
    for (int id : {0, 1, 2, 5, 10, 20}) {
        char what[80];
        std::snprintf(what, sizeof what, "centre rows: the menu and the command agree on screen %d", id + 1);
        check(what, offered(id) == plan(id).ok);
    }
    // F left tilted by a tilt (before it was joined so): it can still face you again, alone
    Scene t = s;
    t.Set({{1, posemath::TurnAbout(f.pose, std::array<double, 3>{0, -0.45, 0}.data(), posemath::RotX<M>(Rad(20)))}});
    const auto in2 = [&t](int id) { return Get(t.ps, id) != nullptr; };
    const centrepanel::Centres cs = told.For(1, in2);
    const Plan<M> back = Make(t.ps, t.joins, CentreOf(t.ps, cs.own, desktop), 1, kHead, {{1, Side::Above}}, cs);
    check("centre rows: a panel in one left tilted faces you again, alone", back.ok && back.faceOnly && back.Ids() == std::vector<int>{1});
    check("centre rows: and only faces you", back.ok && Turn(back, Rad(30), FaceAngle(back)) == 0);
}

// (Sol, #52 round 2) Facing a tilted panel to you again is never refused for a centre row joined to it.
// Sol's scene: a Frame panel F (1) joined above Screen 1 (0) is tilted 20 degrees, then a PC's primary P
// (10) is snapped to its outer (top) edge. Its row tilting would turn P, so a tilt isn't offered, but a
// click still faces F to you, alone, P staying where it is; the menu and the command agree.
static void faceAgain() {
    Scene s;
    const P c = Facing(0, 0, 2, 0, 1.6, 0.9);
    s.joins[1] = {0, Rel::Above, Point::Centre};
    s.ps = {c, JoinedTo(1, c, s.joins[1], 1.6, 0.9)};
    s.Set(Poses(Make(s.ps, s.joins, 0, 1, kHead), Rad(20)));   // F tilted toward you
    s.joins[10] = {1, Rel::Above, Point::Centre};
    s.ps.push_back(JoinedTo(10, s.at(1), s.joins[10], 1.6, 0.9));   // P snapped on its top edge
    check("face again: P's join on F holds", edgesnap::Holds(s.at(10), s.at(1), s.joins[10], kHead));
    centrepanel::Table told;
    told.Tell("pc", 10, {10});
    const auto in = [&s](int id) { return Get(s.ps, id) != nullptr; };
    const auto desktop = [](int id) { return id < 10; };
    const auto plan = [&](int pressed, const Tilted &tilted) {
        const centrepanel::Centres cs = told.For(pressed, in);
        return Make(s.ps, s.joins, CentreOf(s.ps, cs.own, desktop), pressed, kHead, tilted, cs);
    };
    const auto offered = [&](int pressed, const Tilted &tilted) {
        const centrepanel::Centres cs = told.For(pressed, in);
        return Offered(s.ps, s.joins, CentreOf(s.ps, cs.own, desktop), pressed, kHead, tilted, cs);
    };
    const Tilted left = {{1, Side::Above}};   // (vrtilt.cpp: where the tilt left it)
    const Plan<M> back = plan(1, left);
    check("face again: a tilted panel under a PC's primary still faces you, alone", back.ok && back.faceOnly && back.Ids() == std::vector<int>{1});
    check("face again: Tilt offered for it", offered(1, left));
    const P faced = back.ok ? With(s.at(1), Poses(back, FaceAngle(back)).at(1)) : s.at(1);
    check("face again: facing you on its hinge, P not in what moves", back.ok && std::fabs(Across(faced.pose, 1)) < 2e-3 &&
                                                                       Moved(s.at(1), faced, 0, -0.45) < 1e-3 && !Poses(back, FaceAngle(back)).count(10));
    check("face again: only faces you, no further tilt", back.ok && Turn(back, Rad(30), FaceAngle(back)) == 0);
    check("face again: not left tilted by a tilt, no Tilt (it would turn P)", !plan(1, {}).ok && !offered(1, {}));
    check("face again: the menu and the command agree", offered(1, left) == plan(1, left).ok && offered(1, {}) == plan(1, {}).ok);
    check("face again: P itself, never", !plan(10, {{10, Side::Above}}).ok && !offered(10, {{10, Side::Above}}));
}

static void turnAbout() {
    const M p = Facing(0, 30, 2, 0.5, 1, 1).pose;
    const double h[3] = {0.2, -0.5, 0.1};
    const M t = posemath::TurnAbout(p, h, posemath::RotX<M>(0.7));
    double a[3], b[3];
    edgesnap::ToWorld(p, h, a), edgesnap::ToWorld(t, h, b);
    check("TurnAbout: its point stays put", Apart(a, b) < 1e-5);
    check("RotX: top toward the front for a turn > 0", Dot(t, 1, p, 2) > 0.6 && near(Dot(t, 0, p, 0), 1));
}

int main() {
    rows();
    refuses();
    hinges();
    joinedRow();
    outerRows();
    curved();
    laser();
    face();
    loose();
    faceOnly();
    limits();
    pcCentre();
    centreRows();
    faceAgain();
    turnAbout();
    std::printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed ? 1 : 0;
}
