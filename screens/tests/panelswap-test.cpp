// Swapping two panels (screens/panelswap.h): over the inner half and not the edges, arming after half a
// second and cancelling on leaving, the swap keeping each panel's size, its neighbours sliding away from
// the centre panel, the centre point going with the centre panel, and the joins re-pointed.
#include "../panelswap.h"
#include "../tiltrow.h"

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
using namespace panelswap;
using edgesnap::Join;
using edgesnap::Point;
using edgesnap::Rel;
using P = edgesnap::Panel<M>;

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
// p moved along its own axes by (dx, dy, dz).
static P Along(P p, double dx, double dy, double dz) {
    for (int i = 0; i < 3; ++i) p.pose.m[i][3] += float(p.pose.m[i][0] * dx + p.pose.m[i][1] * dy + p.pose.m[i][2] * dz);
    return p;
}
static P With(P p, const M &pose) { return p.pose = pose, p; }
// p joined to n by j: placed there (as a let-go snapped puts it).
static P JoinedTo(P p, const P &n, Rel rel, Point point) { return With(p, edgesnap::Place(p, n, Join{n.id, rel, point}, kHead)); }
static double Apart(const M &a, const M &b) { return std::hypot(a.m[0][3] - b.m[0][3], a.m[1][3] - b.m[1][3], a.m[2][3] - b.m[2][3]); }
static double CornerGap(const P &a, double au, double av, const P &b, double bu, double bv) {
    double x[3], y[3];
    edgesnap::At(a, au, av, x), edgesnap::At(b, bu, bv, y);
    return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
}
static M PoseAfter(const Swapped<M> &r, const P &p) {
    const auto it = r.poses.find(p.id);
    return it == r.poses.end() ? p.pose : it->second;
}
static bool Changed(const Swapped<M> &r, int id) {
    for (int c : r.changed)
        if (c == id) return true;
    return false;
}
static Join JoinAfter(const Swapped<M> &r, int id) {
    const auto it = r.joins.find(id);
    return it == r.joins.end() ? Join{} : it->second;
}
static bool Holding(const Swapped<M> &r, const P &owner, const P &to) {
    return edgesnap::Holds(With(owner, PoseAfter(r, owner)), With(to, PoseAfter(r, to)), JoinAfter(r, owner.id), kHead);
}

static void over() {
    const P n = Facing(1, 0, 2, 0, 1.6, 0.9);
    const std::vector<P> others = {n};
    const P m = Facing(2, 0, 2, 0, 0.8, 0.45);
    check("its centre on the other's centre: over it", Over(m, others, kHead) == 1);
    check("in its inner half across (0.39 of 0.4 m off)", Over(Along(m, 0.39, 0, 0), others, kHead) == 1);
    check("...but not at its edge (0.41 off): that's the edge snap's", Over(Along(m, 0.41, 0, 0), others, kHead) == -1);
    check("in its inner half up and down (0.22 of 0.225 m)", Over(Along(m, 0, -0.22, 0), others, kHead) == 1);
    check("...not past it (0.23)", Over(Along(m, 0, 0.23, 0), others, kHead) == -1);
    check("seen from the head: nearer, its line from the head still meets the inner half", Over(Along(m, 0.3, 0, 0.4), others, kHead) == 1);
    check("...and off it, though straight out from the inner half", Over(Along(m, 0.36, 0, 0.45), others, kHead) == -1);
    check("half a metre or more in front of it: not over it", Over(Along(m, 0, 0, 0.55), others, kHead) == -1);
    check("just behind it: over it", Over(Along(m, 0, 0, -0.3), others, kHead) == 1);
    P away = n;
    for (int i = 0; i < 3; ++i) away.pose.m[i][0] = -away.pose.m[i][0], away.pose.m[i][2] = -away.pose.m[i][2];   // its back to the head
    check("seen from behind: not over it", Over(m, std::vector<P>{away}, kHead) == -1);
    const P behind = Along(Facing(3, 0, 2, 0, 1.6, 0.9), 0, 0, -0.3);
    check("two behind each other: the nearer the head", Over(Along(m, 0, 0, 0.1), std::vector<P>{behind, n}, kHead) == 1);
    check("itself: never", Over(m, std::vector<P>{With(Facing(2, 0, 2, 0, 1.6, 0.9), m.pose)}, kHead) == -1);
    const P curved = Facing(4, 0, 2, 0, 1.6, 0.9, 2.0);
    check("a curved panel's inner half", Over(Along(m, 0.35, 0, 0.02), std::vector<P>{curved}, kHead) == 4);
}

static void arming() {
    Hover h;
    Step(h, 1, 1000);
    check("over it: not armed at once", Armed(h, 1000) == -1);
    for (int64_t t = 1010; t < 1500; t += 10) Step(h, 1, t);
    Step(h, 1, 1499);
    check("...nor at 499 ms", Armed(h, 1499) == -1 && !h.armed);
    Step(h, 1, 1500);
    check("armed at half a second", Armed(h, 1500) == 1);
    Step(h, -1, 1510);
    check("leaving it cancels", Armed(h, 1510) == -1 && !h.armed);
    Step(h, 1, 1520);
    Step(h, 1, 1700);
    check("back over it: from the start again", Armed(h, 1700) == -1);
    Step(h, 1, 1900);
    Step(h, 1, 2020);
    check("...armed half a second after coming back", Armed(h, 2020) == 1);
    Step(h, 2, 2030);
    check("onto another: that one, from the start", h.target == 2 && Armed(h, 2030) == -1);
    Hover g;
    for (int64_t t = 0; t <= 600; t += 100) Step(g, 3, t);
    check("armed", Armed(g, 600) == 3);
    check("no hand move for over a quarter second (a two-hand turn): not armed to drop", Armed(g, 900) == -1);
    Step(g, 3, 900);
    check("...and the hover starts again when the hand moves it", Armed(g, 900) == -1 && g.since == 900);
}

// A row: the centre panel C (1.6 m), A joined right of it at its centre (1.6 m), D right of A (1.2 m);
// B (1.0 m) on its own up and to the left.
struct Row {
    P c = Facing(1, 0, 2, 0, 1.6, 0.9), a, d, b;
    std::map<int, Join> joins;
    Row() {
        a = JoinedTo(Facing(2, -45, 2, 0, 1.6, 0.9), c, Rel::Right, Point::Centre);
        d = JoinedTo(Facing(3, -80, 2, 0, 1.2, 0.675), a, Rel::Right, Point::Centre);
        b = Facing(4, 40, 2, 0.8, 1.0, 0.5625);
        joins = {{2, {1, Rel::Right, Point::Centre}}, {3, {2, Rel::Right, Point::Centre}}};
    }
    std::vector<P> all() const { return {c, a, d, b}; }
};
static double CentreAt(const P &p, double out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = p.pose.m[i][3];
    return 0;
}

// A PC's row (#50): DP-2's panel Q (1.2 m) - the primary's P (1.6 m) - a virtual monitor's V (1.2 m), joined
// to P at its centres; B (1.0 m), another virtual monitor's, on its own up and to the left; Screen 1 off to
// the right. B dropped on V: the row goes by the PC's primary monitor's panel, not Screen 1.
static void pcPrimary() {
    const P s1 = Facing(0, -120, 2, 0, 1.6, 0.9), p = Facing(102, 0, 2, 0, 1.6, 0.9);
    const P q = JoinedTo(Facing(101, 40, 2, 0, 1.2, 0.675), p, Rel::Left, Point::Centre);
    const P v = JoinedTo(Facing(103, -40, 2, 0, 1.2, 0.675), p, Rel::Right, Point::Centre);
    const P b = Facing(104, 45, 2, 0.9, 1.0, 0.5625);
    const std::map<int, Join> joins = {{101, {102, Rel::Left, Point::Centre}}, {103, {102, Rel::Right, Point::Centre}}};
    const std::vector<P> room = {s1, q, p, v, b};
    double at[3];
    CentreAt(p, at);
    const Swapped<M> r = Swap(room, joins, 104, 103, centrepanel::Centres(102, {0}), at, kHead);
    check("a PC's row: B swapped for V", r.ok && JoinAfter(r, 104) == (Join{102, Rel::Right, Point::Centre}));
    check("...the PC's primary monitor's panel stays still", !r.poses.count(102));
    check("...B on its right edge, at its own size", CornerGap(With(b, PoseAfter(r, b)), -0.5, 0, p, 0.8, 0) < 1e-3 && Holding(r, b, p));
    check("...DP-2's panel and Screen 1 stay", !r.poses.count(101) && !r.poses.count(0));
    double s1At[3];
    CentreAt(s1, s1At);
    const Swapped<M> old = Swap(room, joins, 104, 103, 0, s1At, kHead);
    check("(with Screen 1 its centre, as before #50, the primary would have slid the 0.1 m B is narrower)", old.ok && old.poses.count(102) &&
                                                                                   near(Apart(old.poses.at(102), p.pose), 0.1, 0.02));
}

static void unjoined() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9), b = Facing(2, 50, 2.5, 0.3, 1.0, 0.5625);
    double c[3];
    CentreAt(a, c);
    const Swapped<M> r = Swap(std::vector<P>{a, b}, {}, 1, 2, 1, c, kHead);
    check("two on their own swap", r.ok);
    check("...each where the other was, turned as it was", SamePose(r.poses.at(1), b.pose) && SamePose(r.poses.at(2), a.pose));
    check("...each its own size (the corners of the bigger out past the smaller's)",
          CornerGap(With(a, r.poses.at(1)), 0.8, 0.45, b, 0.5, 0.28125) > 0.2);
    check("...no joins", r.joins.empty() && r.changed.empty());
    check("itself, or a panel not there: no swap", !Swap(std::vector<P>{a, b}, {}, 1, 1, 1, c, kHead).ok &&
                                                       !Swap(std::vector<P>{a, b}, {}, 1, 7, 1, c, kHead).ok);
}

static void inARow() {
    const Row w;
    double c[3];
    CentreAt(w.c, c);
    // B (1.0 m) dropped on A: B joins C where A was, D slides 0.6 m in to stay joined, A goes up where B was
    const Swapped<M> r = Swap(w.all(), w.joins, 4, 2, 1, c, kHead);
    check("swapped", r.ok);
    check("the centre panel doesn't move", !r.poses.count(1));
    check("B takes A's join: right of C at its centre", JoinAfter(r, 4) == (Join{1, Rel::Right, Point::Centre}) && Holding(r, w.b, w.c));
    check("...corner to corner with C, at its own size", CornerGap(With(w.b, PoseAfter(r, w.b)), -0.5, 0, w.c, 0.8, 0) < 1e-3);
    check("D's join to A is B's now, and holds", JoinAfter(r, 3) == (Join{4, Rel::Right, Point::Centre}) && Holding(r, w.d, w.b));
    check("...D slid in toward the centre panel, onto B's edge", CornerGap(With(w.d, PoseAfter(r, w.d)), -0.6, 0, With(w.b, PoseAfter(r, w.b)), 0.5, 0) < 1e-3);
    double was[3], now[3];
    edgesnap::At(w.d, -0.6, 0, was), edgesnap::At(With(w.d, PoseAfter(r, w.d)), -0.6, 0, now);
    check("...by about the 0.6 m B is narrower", near(std::hypot(was[0] - now[0], was[2] - now[2]), 0.6, 0.05));
    check("A where B was, not joined (B wasn't)", SamePose(r.poses.at(2), w.b.pose) && !JoinAfter(r, 2).on());
    check("the joins that changed: A, B and D", r.changed.size() == 3 && Changed(r, 2) && Changed(r, 3) && Changed(r, 4));

    // A and D swapped within the row: D right of C, A right of D
    const Swapped<M> s = Swap(w.all(), w.joins, 2, 3, 1, c, kHead);
    check("two in one row: D next to C, A past it", JoinAfter(s, 3) == (Join{1, Rel::Right, Point::Centre}) &&
                                                     JoinAfter(s, 2) == (Join{3, Rel::Right, Point::Centre}) && Holding(s, w.d, w.c) &&
                                                     Holding(s, w.a, w.d));
    check("...each at its own size, edge to edge", CornerGap(With(w.d, PoseAfter(s, w.d)), -0.6, 0.3375, w.c, 0.8, 0.3375) < 1e-3 &&
                                                       CornerGap(With(w.a, PoseAfter(s, w.a)), -0.8, 0, With(w.d, PoseAfter(s, w.d)), 0.6, 0) < 1e-3);
    check("...C and B stay", !s.poses.count(1) && !s.poses.count(4));
}

static void centrePanel() {
    // L - C - R, the centre panel C (1.6 m) between two 1.2 m panels; B (1.0 m) on its own above
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P l = JoinedTo(Facing(2, 40, 2, 0, 1.2, 0.675), c, Rel::Left, Point::Centre);
    const P r = JoinedTo(Facing(3, -40, 2, 0, 1.2, 0.675), c, Rel::Right, Point::Centre);
    const P b = Facing(4, 0, 2, 1.0, 1.0, 0.5625);
    const std::map<int, Join> joins = {{2, {1, Rel::Left, Point::Centre}}, {3, {1, Rel::Right, Point::Centre}}};
    double at[3];
    CentreAt(c, at);
    const Swapped<M> s = Swap(std::vector<P>{c, l, r, b}, joins, 1, 4, 1, at, kHead);
    check("the centre panel swapped: it goes where B was, and the centre point with it", SamePose(s.poses.at(1), b.pose));
    check("...B takes its place, centred where it was", near(Apart(s.poses.at(4), c.pose), 0));
    check("...L and R joined to B now, holding", JoinAfter(s, 2) == (Join{4, Rel::Left, Point::Centre}) &&
                                                     JoinAfter(s, 3) == (Join{4, Rel::Right, Point::Centre}) && Holding(s, l, b) && Holding(s, r, b));
    check("...they slid in 0.3 m each side, onto B's narrower edges",
          CornerGap(With(l, PoseAfter(s, l)), 0.6, 0, With(b, PoseAfter(s, b)), -0.5, 0) < 1e-3 &&
              CornerGap(With(r, PoseAfter(s, r)), -0.6, 0, With(b, PoseAfter(s, b)), 0.5, 0) < 1e-3 &&
              CornerGap(With(l, PoseAfter(s, l)), 0.6, 0, l, 0.6, 0) > 0.299 && CornerGap(With(l, PoseAfter(s, l)), 0.6, 0, l, 0.6, 0) < 0.301);

    // C swapped with R in its own row: C goes where R was and the row goes by it
    const Swapped<M> t = Swap(std::vector<P>{c, l, r, b}, joins, 1, 3, 1, at, kHead);
    check("swapped with its neighbour: the centre panel centred where R was", near(Apart(t.poses.at(1), r.pose), 0));
    check("...R's join is C's now, turned round: C right of R", JoinAfter(t, 1) == (Join{3, Rel::Right, Point::Centre}) &&
                                                                      !JoinAfter(t, 3).on() && Holding(t, c, r));
    check("...L left of R, holding", JoinAfter(t, 2) == (Join{3, Rel::Left, Point::Centre}) && Holding(t, l, r));
    check("...R's right edge on C's left: R placed from C, the other way round its join",
          CornerGap(With(r, PoseAfter(t, r)), 0.6, 0, With(c, PoseAfter(t, c)), -0.8, 0) < 1e-3);
}

static void stackedAndBroken() {
    // P above A at its left edge; swapping A (1.6 m) with B (1.0 m): P above B at its left edge
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P p = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675), a, Rel::Above, Point::Left);
    const P b = Facing(3, -60, 2, 0, 1.0, 0.5625);
    std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Left}}, {9, {1, Rel::Right, Point::Top}}};   // (9: hidden, not in the room)
    double at[3];
    CentreAt(a, at);
    const Swapped<M> s = Swap(std::vector<P>{a, p, b}, joins, 1, 3, 1, at, kHead);
    check("the panel above A is above B now, at its left edge", JoinAfter(s, 2) == (Join{3, Rel::Above, Point::Left}) && Holding(s, p, b));
    check("...its left corner on B's", CornerGap(With(p, PoseAfter(s, p)), -0.6, -0.3375, With(b, PoseAfter(s, b)), -0.5, 0.28125) < 1e-3);
    // (9's join was to A: B's now, kept unchecked till both are shown: Sol, #21)
    check("a hidden panel's join to one swapped: re-pointed, kept", JoinAfter(s, 9) == (Join{3, Rel::Right, Point::Top}) && Changed(s, 9));
    joins[1] = {8, Rel::Below, Point::Centre};   // (A joined below hidden 8)
    const Swapped<M> h = Swap(std::vector<P>{a, p, b}, joins, 1, 3, 1, at, kHead);
    check("...and one swapped's join to a hidden panel: the other's now, kept", JoinAfter(h, 3) == (Join{8, Rel::Below, Point::Centre}) &&
                                                                                    !JoinAfter(h, 1).on());
}

// Equal sizes, the head elsewhere than when they were joined (Sol, #21): each takes the other's pose
// exactly, and nothing else moves; only different sizes re-place.
static void equalSizes() {
    const double head[3] = {0.5, 1.6, 0};
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P a = JoinedTo(Facing(2, -45, 2, 0, 1.6, 0.9), c, Rel::Right, Point::Centre);
    const P d = JoinedTo(Facing(3, -80, 2, 0, 1.6, 0.9), a, Rel::Right, Point::Centre);
    const P b = Facing(4, 40, 2, 0.8, 1.6, 0.9);
    const std::map<int, Join> joins = {{2, {1, Rel::Right, Point::Centre}}, {3, {2, Rel::Right, Point::Centre}}};
    double at[3];
    CentreAt(c, at);
    const Swapped<M> r = Swap(std::vector<P>{c, a, d, b}, joins, 4, 2, 1, at, head);
    check("equal sizes, the head moved: B exactly where A was, A where B was", SamePose(r.poses.at(4), a.pose) && SamePose(r.poses.at(2), b.pose));
    check("...C and D stay exactly", !r.poses.count(1) && !r.poses.count(3));
    check("...the joins re-pointed", JoinAfter(r, 4) == (Join{1, Rel::Right, Point::Centre}) && JoinAfter(r, 3) == (Join{4, Rel::Right, Point::Centre}));
    const Swapped<M> s = Swap(std::vector<P>{c, a, d, b}, joins, 2, 3, 1, at, head);
    check("two of a row, equal sizes: their poses exchanged exactly", SamePose(s.poses.at(2), d.pose) && SamePose(s.poses.at(3), a.pose) &&
                                                                         s.poses.size() == 2);
}

// A two-hand turn begun (Sol, #21): the hover starts again, the drag's start kept.
static void turned() {
    std::map<int, Held<M>> drags;
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9);
    Held<M> &h = Track(drags, 1, 3, a.pose, a.curve);
    for (int64_t t = 0; t <= 400; t += 100) Step(h.hover, 2, t);
    Restart(h.hover);
    check("a turn begun: not armed, the start kept", Armed(h.hover, 400) == -1 && SamePose(h.from, a.pose));
    Step(h.hover, 2, 500), Step(h.hover, 2, 600);
    check("...a short turn doesn't count toward the half second", Armed(h.hover, 600) == -1);
}

// The drag a hover belongs to (review, #21): a new drag, or a panel made again at the same index (a remote
// display back), starts afresh from where it is now, never from an old drag's start.
static void tracked() {
    std::map<int, Held<M>> drags;
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9), there = Facing(1, 60, 2, 0, 1.6, 0.9);
    Held<M> &first = Track(drags, 1, 7, a.pose, a.curve);
    for (int64_t t = 0; t <= 600; t += 100) Step(first.hover, 2, t);
    check("a drag's start, kept through it", SamePose(Track(drags, 1, 7, there.pose, there.curve).from, a.pose) && Armed(drags.at(1).hover, 600) == 2);
    const Held<M> &next = Track(drags, 1, 8, there.pose, there.curve);
    check("the next drag of that index: from where it is now, nothing armed", SamePose(next.from, there.pose) && next.gen == 8 &&
                                                                                    Armed(next.hover, 600) == -1);
    check("...one entry per panel", drags.size() == 1);
}

// The dropped panel is always placed (review, #21): where it goes may be where its drag began.
static void droppedPlaced() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9), b = Facing(2, 0, 2, 0, 1.0, 0.5625);   // (b where a began)
    double c[3];
    CentreAt(a, c);
    const Swapped<M> r = Swap(std::vector<P>{a, b}, {}, 1, 2, 1, c, kHead);
    check("dropped where it goes is where its drag began: placed all the same", r.ok && r.poses.count(1) && SamePose(r.poses.at(1), a.pose));
}

// A hidden neighbour's join re-pointed in a swap is judged once it's shown again (Sol, #21 round 2): N
// joined right of A (1.6 m), hidden; B (1.0 m) swapped in for A: N's join is B's, unjudged, and shown
// again where it was, 0.6 m off B's edge, it breaks.
static void revealed() {
    const P a = Facing(1, 0, 2, 0, 1.6, 0.9), b = Facing(2, 50, 2, 0.8, 1.0, 0.5625);
    const P n = JoinedTo(Facing(3, -45, 2, 0, 1.6, 0.9), a, Rel::Right, Point::Centre);
    std::map<int, Join> joins = {{3, {1, Rel::Right, Point::Centre}}};
    double at[3];
    CentreAt(a, at);
    const Swapped<M> r = Swap(std::vector<P>{a, b}, joins, 2, 1, 1, at, kHead);   // (N hidden: not in the room)
    check("the hidden one's join: re-pointed, left to judge", JoinAfter(r, 3) == (Join{2, Rel::Right, Point::Centre}) &&
                                                                 r.deferred.count(3) && r.deferred.at(3) == JoinAfter(r, 3));
    std::map<int, Join> deferred = r.deferred;
    const P b2 = With(b, PoseAfter(r, b));
    check("still hidden: not judged yet", Judge(std::vector<P>{b2}, r.joins, deferred, kHead).empty() && deferred.count(3));
    check("shown again: it doesn't hold, broken", Judge(std::vector<P>{b2, n}, r.joins, deferred, kHead) == std::vector<int>{3} && deferred.empty());
    // the same size: it holds, kept
    const P c = Facing(4, 50, 2, 0.8, 1.6, 0.9);
    const Swapped<M> q = Swap(std::vector<P>{a, c}, joins, 4, 1, 1, at, kHead);
    std::map<int, Join> d2 = q.deferred;
    check("the same size: shown again, it holds", Judge(std::vector<P>{With(c, PoseAfter(q, c)), n}, q.joins, d2, kHead).empty() && d2.empty());
    // its join changed meanwhile (a drop, a profile): not this swap's to judge
    std::map<int, Join> d3 = r.deferred, now = r.joins;
    now[3] = {2, Rel::Left, Point::Top};
    check("its join changed since: dropped from the judging, not broken", Judge(std::vector<P>{b2, n}, now, d3, kHead).empty() && d3.empty());
}

static void face() {
    const auto px = FaceTexture(32, 18, edgesnap::kCyan);
    const uint8_t *mid = &px[(9 * 32 + 16) * 4], *corner = &px[0];
    check("the face glow: cyan all over, solid in the middle, soft at its corners",
          mid[0] == 0x00 && mid[1] == 0xe5 && mid[2] == 0xff && mid[3] == 255 && corner[3] < 100 && corner[3] > 0);
    check("...shown dim", kFaceAlpha > 0.1f && kFaceAlpha < 0.5f);
}

// A tilted row (#24): swapping its two panels of different sizes keeps it tilted. U1 (1.2 m) above C at
// its left edge, U2 (0.9 m) beside it, the row tilted 30 degrees toward the head; U2 dropped on U1: U2
// takes U1's place on C, tilted as U1 was, and U1 goes beside it, turned as U2 was.
static double TurnDeg(const P &p, const P &n, const Join &j) {
    return joinslide::EdgeTurn(edgesnap::Place(p, n, j, kHead), p.pose, edgesnap::Stacked(j.rel)) * 180 / M_PI;
}
static void tiltedRow() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675), c, Rel::Above, Point::Left);
    const P u2 = JoinedTo(Facing(3, -35, 2, 0.8, 0.9, 0.50625), u1, Rel::Right, Point::Bottom);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Left}}, {3, {2, Rel::Right, Point::Bottom}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1, u2}, joins, 1, 2, kHead);
    const auto poses = tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30));
    const P t1 = With(u1, poses.at(2)), t2 = With(u2, poses.at(3));
    const double turn1 = TurnDeg(t1, c, joins.at(2)), turn2 = TurnDeg(t2, t1, joins.at(3));
    double at[3];
    CentreAt(c, at);
    const Swapped<M> r = Swap(std::vector<P>{c, t1, t2}, joins, 3, 2, 1, at, kHead);
    const P a1 = With(t1, PoseAfter(r, t1)), a2 = With(t2, PoseAfter(r, t2));
    check("a tilted row's two swapped: U2 on C where U1 was, joined", JoinAfter(r, 3) == (Join{1, Rel::Above, Point::Left}) && Holding(r, t2, c));
    check("...tilted as U1 was (30 degrees)", std::fabs(std::fabs(turn1) - 30) < 0.5 && std::fabs(TurnDeg(a2, c, JoinAfter(r, 3)) - turn1) < 0.5);
    check("...U1 beside it, joined, turned as U2 was", JoinAfter(r, 2) == (Join{3, Rel::Right, Point::Bottom}) && Holding(r, t1, t2) &&
                                                          std::fabs(TurnDeg(a1, a2, JoinAfter(r, 2)) - turn2) < 0.5);
}

// An automatically curved panel swapped with one at another distance (Sol, #22 round 2): each is refitted
// where it goes, but its turn from facing is measured with its curve as it was. U1 (curved 2.0) above C,
// tilted 30 degrees; B (curved 2.6, 2.6 m out) dropped on it: B on C tilted 30 degrees.
static void refitted() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9, 2.0);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675, 2.0), c, Rel::Above, Point::Centre);
    const P b = Facing(4, 60, 2.6, 0, 1.0, 0.5625, 2.6);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Centre}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1}, joins, 1, 2, kHead);
    const P t1 = With(u1, tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30)).at(2));
    const double turn1 = TurnDeg(t1, c, joins.at(2));
    double at[3];
    CentreAt(c, at);
    P go1 = t1, goB = b;   // (each at the curve it's refitted to where it goes)
    go1.curve = 2.6, goB.curve = 2.0;
    const Swapped<M> r = Swap(std::vector<P>{c, go1, goB}, joins, 4, 2, 1, at, kHead, {{2, 2.0}, {4, 2.6}});
    const P bOn = With(goB, PoseAfter(r, goB));
    check("refitted where they go: B on C where U1 was, joined", std::fabs(std::fabs(turn1) - 30) < 0.5 && JoinAfter(r, 4) == (Join{1, Rel::Above, Point::Centre}) &&
                                                                    edgesnap::Holds(bOn, c, JoinAfter(r, 4), kHead));
    check("...tilted as U1 was, its turn measured with U1's curve as it was", std::fabs(TurnDeg(bOn, c, JoinAfter(r, 4)) - turn1) < 0.5);
}

// The other way round (Sol, #22 round 3): the tilted, automatically curved panel is the one dragged. Its
// drop refits it (EndDrag's FitCurve, 2.0 to 2.6 m for where it was let go) before the swap reads it, so the
// curve it had where its drag began is kept with its pose there (Held::fromCurve), and its turn is measured
// on those: B, taking its place on C, is tilted 30 degrees as it was.
static void refittedDragged() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9, 2.0);
    const P u1 = JoinedTo(Facing(2, 0, 2, 0.8, 1.2, 0.675, 2.0), c, Rel::Above, Point::Centre);
    const P b = Facing(4, 60, 2.6, 0, 1.0, 0.5625, 2.6);
    const std::map<int, Join> joins = {{2, {1, Rel::Above, Point::Centre}}};
    const tiltrow::Plan<M> plan = tiltrow::Make(std::vector<P>{c, u1}, joins, 1, 2, kHead);
    const P t1 = With(u1, tiltrow::Poses(plan, tiltrow::Toward(tiltrow::Side::Above, 30)).at(2));
    const double turn1 = TurnDeg(t1, c, joins.at(2));
    // the drag: begun where t1 is at 2.0 m, moved over B, let go and refitted to 2.6 m
    std::map<int, Held<M>> drags;
    Track(drags, 2, 5, t1.pose, t1.curve);
    Track(drags, 2, 5, b.pose, 2.6);   // (a later move of the same drag: its start kept)
    const Held<M> &held = drags.at(2);
    check("a drag's start keeps its curve then", SamePose(held.from, t1.pose) && std::fabs(held.fromCurve - 2.0) < 1e-9);
    double at[3];
    CentreAt(c, at);
    P go1 = t1, goB = b;   // (each at the curve it's refitted to where it goes)
    go1.pose = held.from, go1.curve = 2.6, goB.curve = 2.0;
    const Swapped<M> r = Swap(std::vector<P>{c, go1, goB}, joins, 2, 4, 1, at, kHead, {{2, held.fromCurve}, {4, b.curve}});
    const P bOn = With(goB, PoseAfter(r, goB));
    check("the tilted one dragged onto B: B on C where it was, joined", JoinAfter(r, 4) == (Join{1, Rel::Above, Point::Centre}) &&
                                                                            edgesnap::Holds(bOn, c, JoinAfter(r, 4), kHead));
    check("...tilted 30 degrees as it was, measured with its curve where its drag began",
          std::fabs(std::fabs(turn1) - 30) < 0.5 && std::fabs(TurnDeg(bOn, c, JoinAfter(r, 4)) - turn1) < 0.5);
}

// A swap past a closed-up hidden panel (Sol, #23 round 3): C - A - D joined, A hidden and D slid onto C's
// right edge. D swapped with L (narrower) left of C: L, now where D was, goes on the hidden A's ghost, on C's
// edge, not left where D was standing.
static void pastHidden() {
    const P c = Facing(1, 0, 2, 0, 1.6, 0.9);
    const P a = JoinedTo(Facing(2, -45, 2, 0, 1.6, 0.9), c, Rel::Right, Point::Centre);
    const P d = JoinedTo(Facing(3, -80, 2, 0, 1.2, 0.675), a, Rel::Right, Point::Centre);
    const P l = JoinedTo(Facing(4, 40, 2, 0, 0.8, 0.45), c, Rel::Left, Point::Centre);
    const std::map<int, Join> joins = {{2, {1, Rel::Right, Point::Centre}}, {3, {2, Rel::Right, Point::Centre}}, {4, {1, Rel::Left, Point::Centre}}};
    // D closed up onto C's edge (as joinslide::HideSlide leaves it)
    const P dc = JoinedTo(d, c, Rel::Right, Point::Centre);
    double at[3] = {c.pose.m[0][3], c.pose.m[1][3], c.pose.m[2][3]};
    const Swapped<M> r = Swap(std::vector<P>{c, dc, l}, joins, 3, 4, 1, at, kHead, {}, std::vector<P>{a});
    const P l2 = With(l, PoseAfter(r, l));
    check("swapped past a hidden panel: the narrower one on C's right edge, through the ghost", r.ok && CornerGap(l2, -0.4, 0, c, 0.8, 0) < 1e-3);
    check("...the hidden one not moved", !r.poses.count(2));
}

int main() {
    pastHidden();
    over();
    arming();
    unjoined();
    inARow();
    centrePanel();
    pcPrimary();
    stackedAndBroken();
    tracked();
    droppedPlaced();
    equalSizes();
    turned();
    revealed();
    tiltedRow();
    refitted();
    refittedDragged();
    face();
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
