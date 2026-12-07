// Edge snapping in VR (#20, as decided on #6; GLOSSARY.md: joined, snap point, centre panel). A panel
// moved by hand whose edge comes within 5 cm of another panel's facing edge snaps to it corner to corner,
// at the nearest snap point: side by side, the neighbour's top edge, centre or bottom edge; stacked, its
// left edge, centre or right edge, the same snap points as the KDE layout (layout/kde_layout.py). The
// moved panel hinges on the shared edge line to face the user; the neighbour stays where it is. Panels
// snapped this way are joined.
//   The magnet needs no state: Find is given the pose the hand puts the panel at (the drag's grip offset
// untouched, vr.cpp's UpdateDrag) and returns the snapped pose while that raw pose's edge is within
// kReach of the neighbour's; once the hand has pulled it further, it lets go. Only the hand's moves call
// it (laser drag, hand pinch, the 3D mouse, Meta+A's carry): resets, spins, profiles and presets place
// panels directly.
//   Curved panels snap at their real corners (vr.cpp's OnSurface; Surface here): an edge's ends, and
// across the top or bottom, the chord through its corners. Bars gives where the snap-point glow's
// short bars lie on each panel, and KdeSpot the snap point the KDE layout rule takes for one panel above
// or below its neighbours (kde_layout.py's target and over_snap), for the glow on the panel under it.
//   M is any type with a float m[3][4] (vr::HmdMatrix34_t in vredgesnap.cpp). Header only, no OpenVR, so
// its test runs anywhere (screens/tests/edgesnap-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "posemath.h"

namespace edgesnap {

constexpr double kReach = 0.05;        // metres: the edges this near snap, and the hand pulls this far to let go
constexpr double kAligned = 0.5;       // the edges' directions within 60 degrees of each other
constexpr double kDeadZone = 1.0 / 8;  // kde_layout.py's DEAD_ZONE

// Where the moved panel is beside its neighbour, and at which of the neighbour's snap points.
enum class Rel { None, Left, Right, Above, Below };
enum class Point { None, Top, Centre, Bottom, Left, Right };

inline const char *Name(Rel r) {
    switch (r) {
    case Rel::Left: return "left";
    case Rel::Right: return "right";
    case Rel::Above: return "above";
    case Rel::Below: return "below";
    case Rel::None: break;
    }
    return "none";
}
inline const char *Name(Point p) {
    switch (p) {
    case Point::Top: return "top";
    case Point::Centre: return "centre";
    case Point::Bottom: return "bottom";
    case Point::Left: return "left";
    case Point::Right: return "right";
    case Point::None: break;
    }
    return "none";
}
inline bool Stacked(Rel r) { return r == Rel::Above || r == Rel::Below; }
// The snap points a relation has: side by side top, centre, bottom; stacked left, centre, right.
inline bool Fits(Rel r, Point p) {
    if (r == Rel::None || p == Point::None) return false;
    return Stacked(r) ? p == Point::Left || p == Point::Centre || p == Point::Right
                      : p == Point::Top || p == Point::Centre || p == Point::Bottom;
}
inline bool Parse(const char *s, Rel *out) {
    for (Rel r : {Rel::Left, Rel::Right, Rel::Above, Rel::Below})
        if (!std::strcmp(s, Name(r))) return *out = r, true;
    return false;
}
inline bool Parse(const char *s, Point *out) {
    for (Point p : {Point::Top, Point::Centre, Point::Bottom, Point::Left, Point::Right})
        if (!std::strcmp(s, Name(p))) return *out = p, true;
    return false;
}

// The ways a panel is moved, and which of them snap (decision 3 on #6): the hand's own moves. A two-hand
// turn and Move All Windows don't (they turn the panel about itself, or carry the whole set), nor does
// what places panels without a hand (a reset, the lazy susan's spin, a profile, a preset, a command).
enum class Move { LaserDrag, HandPinch, Mouse3D, MetaCarry, TwoHandTurn, TwoHandStretch, MoveAll, Reset, Spin, Profile, Preset, Command };
inline bool Snaps(Move m) { return m == Move::LaserDrag || m == Move::HandPinch || m == Move::Mouse3D || m == Move::MetaCarry; }
// Hand input's carry of a panel (handinput::Carry): one hand's move is a pinch; both hands on it are a
// stretch, which turns it too, and doesn't snap.
inline Move HandCarry(bool bothHands) { return bothHands ? Move::TwoHandStretch : Move::HandPinch; }

// One panel joined to another: it sits `rel` of panel `to` at `to`'s snap point `point`. Each panel has
// at most one (the one it was let go snapped to); a row of joined panels is a chain of them.
struct Join {
    int to = -1;
    Rel rel = Rel::None;
    Point point = Point::None;
    bool on() const { return to >= 0 && Fits(rel, point); }
    bool operator==(const Join &o) const { return to == o.to && rel == o.rel && point == o.point; }
};

// A panel as the snap sees it: its pose (its centre; x right, y up, z out of its front), its size in
// metres and its curve's radius (0: flat).
template <class M>
struct Panel {
    int id = -1;
    M pose{};
    double width = 1, height = 1, curve = 0;
};

// A point on a panel's surface in its own frame, u along it from the centre (along the arc when curved),
// v up: vr.cpp's OnSurface's place. OpenVR curves a panel into a cylinder toward its front, its axis at
// (0, *, curve).
inline void Surface(double curve, double u, double v, double out[3]) {
    if (curve <= 0) {
        out[0] = u, out[1] = v, out[2] = 0;
        return;
    }
    const double a = u / curve;
    out[0] = curve * std::sin(a), out[1] = v, out[2] = curve - curve * std::cos(a);
}

template <class M>
void ToWorld(const M &m, const double p[3], double out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = m.m[i][0] * p[0] + m.m[i][1] * p[1] + m.m[i][2] * p[2] + m.m[i][3];
}
template <class M>
void ToLocal(const M &m, const double p[3], double out[3]) {
    const double d[3] = {p[0] - m.m[0][3], p[1] - m.m[1][3], p[2] - m.m[2][3]};
    for (int j = 0; j < 3; ++j) out[j] = m.m[0][j] * d[0] + m.m[1][j] * d[1] + m.m[2][j] * d[2];
}
// A point of the panel's surface in the room.
template <class M>
void At(const Panel<M> &p, double u, double v, double out[3]) {
    double q[3];
    Surface(p.curve, u, v, q);
    ToWorld(p.pose, q, out);
}
// A point in the room on panel p's surface: {u along it, v up, d out of its front} (posemath::OnPanel).
template <class M>
void OnIt(const Panel<M> &p, const double world[3], double out[3]) {
    double q[3];
    ToLocal(p.pose, world, q);
    posemath::OnPanel(p.curve, q, out);
}

inline double Len(const double a[3]) { return std::sqrt(posemath::Dot3(a, a)); }
inline void Cross(const double a[3], const double b[3], double out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1], out[1] = a[2] * b[0] - a[0] * b[2], out[2] = a[0] * b[1] - a[1] * b[0];
}

// The point of the moved panel (in its own frame) that meets the neighbour's snap point, and the
// neighbour's snap point (u, v on its surface; across the top or bottom, the chord through its corners:
// `chord` its share of the way from the left corner to the right). Side by side: the moved panel's
// edge facing the neighbour, at its top corner, the edge's middle or its bottom corner. Stacked: its
// edge facing the neighbour, at its left corner, the chord's middle or its right corner.
template <class M>
void MovedPoint(const Panel<M> &p, Rel rel, Point point, double out[3]) {
    const double w = p.width / 2, h = p.height / 2;
    if (!Stacked(rel)) {
        const double u = rel == Rel::Right ? -w : w;
        return Surface(p.curve, u, point == Point::Top ? h : point == Point::Bottom ? -h : 0, out);
    }
    const double v = rel == Rel::Above ? -h : h;
    double l[3], r[3];
    Surface(p.curve, -w, v, l), Surface(p.curve, w, v, r);
    const double t = point == Point::Left ? 0 : point == Point::Right ? 1 : 0.5;
    for (int i = 0; i < 3; ++i) out[i] = l[i] + t * (r[i] - l[i]);
}
template <class M>
void NeighbourPoint(const Panel<M> &n, Rel rel, Point point, double out[3]) {
    const double w = n.width / 2, h = n.height / 2;
    if (!Stacked(rel)) {
        const double u = rel == Rel::Right ? w : -w;
        return At(n, u, point == Point::Top ? h : point == Point::Bottom ? -h : 0, out);
    }
    const double v = rel == Rel::Above ? h : -h;
    double l[3], r[3];
    At(n, -w, v, l), At(n, w, v, r);
    const double t = point == Point::Left ? 0 : point == Point::Right ? 1 : 0.5;
    for (int i = 0; i < 3; ++i) out[i] = l[i] + t * (r[i] - l[i]);
}
// The shared edge's direction in the room: side by side, the neighbour's up (its side edges are
// straight, curved or not); stacked, along the chord of its top or bottom edge, left to right.
template <class M>
void EdgeAxis(const Panel<M> &n, Rel rel, double out[3]) {
    if (!Stacked(rel)) {
        posemath::Column(n.pose, 1, out);
    } else {
        double l[3], r[3];
        const double v = rel == Rel::Above ? n.height / 2 : -n.height / 2;
        At(n, -n.width / 2, v, l), At(n, n.width / 2, v, r);
        for (int i = 0; i < 3; ++i) out[i] = r[i] - l[i];
    }
    const double k = Len(out) + 1e-12;
    for (int i = 0; i < 3; ++i) out[i] /= k;
}

// The moved panel snapped: its point `e` (its own frame) at the neighbour's snap point `snapAt`, its edge along `axis` (its up,
// side by side; its right, stacked), turned about that line to face the head from its centre, as far as
// a turn about it can. With the edge's line fixed, facing the head is (head - centre) square to the
// moved panel's axis across the edge, which has one answer on its own side of the line.
template <class M>
M Hinged(const double snapAt[3], const double axis[3], bool stacked, const double e[3], const double head[3], const double fallback[3]) {
    double h[3];
    for (int i = 0; i < 3; ++i) h[i] = head[i] - snapAt[i];
    const double along = posemath::Dot3(h, axis);
    for (int i = 0; i < 3; ++i) h[i] -= along * axis[i];
    double m = Len(h);
    if (m < 1e-6) {   // the head on the edge's line: face the way the neighbour does
        const double f = posemath::Dot3(fallback, axis);
        for (int i = 0; i < 3; ++i) h[i] = fallback[i] - f * axis[i];
        m = Len(h) + 1e-12;
        for (double &v : h) v /= m;
        m = 1e9;
    } else {
        for (double &v : h) v /= m;
    }
    // side by side: x = c h + s (axis x h), y = axis, z = x x axis; stacked: x = axis,
    // y = c h + s (h x axis), z = axis x y. Either way the front's share toward the head is s >= 0.
    const double across = stacked ? e[1] : e[0];
    const double c = std::clamp(-across / m, -1.0, 1.0), s = std::sqrt(std::max(0.0, 1 - c * c));
    double b[3], x[3], y[3], z[3];
    if (!stacked) {
        Cross(axis, h, b);
        for (int i = 0; i < 3; ++i) x[i] = c * h[i] + s * b[i], y[i] = axis[i];
        Cross(x, y, z);
    } else {
        Cross(h, axis, b);
        for (int i = 0; i < 3; ++i) x[i] = axis[i], y[i] = c * h[i] + s * b[i];
        Cross(x, y, z);
    }
    M out{};
    for (int i = 0; i < 3; ++i) {
        out.m[i][0] = float(x[i]), out.m[i][1] = float(y[i]), out.m[i][2] = float(z[i]);
        out.m[i][3] = float(snapAt[i] - (e[0] * x[i] + e[1] * y[i] + e[2] * z[i]));
    }
    return out;
}

// One way the moved panel could snap to one neighbour: how far its edge is from the neighbour's, or a
// negative number when it can't (not facing that edge, not beside it, not along it). off[]: how far each
// of that edge's snap points is from lining up (side by side top, centre, bottom; stacked left, centre,
// right), along the edge.
template <class M>
double Measure(const Panel<M> &moved, const Panel<M> &n, Rel rel, double off[3]) {
    const double w = moved.width / 2, h = moved.height / 2, W = n.width / 2, H = n.height / 2;
    double mine[3], theirs[3];   // the moved panel's axis along the edge, and the neighbour's
    EdgeAxis(n, rel, theirs);
    posemath::Column(moved.pose, Stacked(rel) ? 0 : 1, mine);
    if (posemath::Dot3(mine, theirs) < kAligned) return -1;
    // the moved panel's centre on the neighbour's far side of that edge
    double c[3], cw[3] = {moved.pose.m[0][3], moved.pose.m[1][3], moved.pose.m[2][3]};
    OnIt(n, cw, c);
    if ((rel == Rel::Right && c[0] <= W) || (rel == Rel::Left && c[0] >= -W) || (rel == Rel::Above && c[1] <= H) ||
        (rel == Rel::Below && c[1] >= -H))
        return -1;
    // its edge's ends and middle, on the neighbour's surface
    double a[3], b[3], mid[3], wa[3], wb[3], wm[3];
    if (!Stacked(rel)) {
        const double u = rel == Rel::Right ? -w : w;
        At(moved, u, -h, wa), At(moved, u, h, wb), At(moved, u, 0, wm);
    } else {
        const double v = rel == Rel::Above ? -h : h;
        At(moved, -w, v, wa), At(moved, w, v, wb), At(moved, 0, v, wm);
    }
    OnIt(n, wa, a), OnIt(n, wb, b), OnIt(n, wm, mid);
    if (!Stacked(rel)) {
        if (std::min(b[1], H) - std::max(a[1], -H) <= 0) return -1;   // not along it
        off[0] = std::fabs(b[1] - H), off[1] = std::fabs(mid[1]), off[2] = std::fabs(a[1] + H);
        return std::hypot(mid[0] - (rel == Rel::Right ? W : -W), mid[2]);
    }
    if (std::min(b[0], W) - std::max(a[0], -W) <= 0) return -1;
    off[0] = std::fabs(a[0] + W), off[1] = std::fabs((a[0] + b[0]) / 2), off[2] = std::fabs(b[0] - W);
    return std::hypot(mid[1] - (rel == Rel::Above ? H : -H), mid[2]);
}
inline Point PointOf(Rel rel, int k) {
    return Stacked(rel) ? (k == 0 ? Point::Left : k == 1 ? Point::Centre : Point::Right)
                        : (k == 0 ? Point::Top : k == 1 ? Point::Centre : Point::Bottom);
}
inline int IndexOf(Point p) { return p == Point::Top || p == Point::Left ? 0 : p == Point::Centre ? 1 : 2; }
// The nearest snap point; a tie goes centre, then top or left (kde_layout.py's BESIDE and OVER).
inline Point Nearest(Rel rel, const double off[3]) {
    return PointOf(rel, off[1] <= off[0] && off[1] <= off[2] ? 1 : off[0] <= off[2] ? 0 : 2);
}
template <class M>
double Gap(const Panel<M> &moved, const Panel<M> &n, Rel rel, Point *point) {
    double off[3];
    const double gap = Measure(moved, n, rel, off);
    if (gap >= 0) *point = Nearest(rel, off);
    return gap;
}

// The pose the moved panel takes joined to n by `j` (j.to is n's): its point at n's snap point, hinged
// on the shared edge to face the head. Placing a joined panel again after its neighbour or its own curve
// changed (a later ticket's slides; the curve fitted on a drop) is this too.
template <class M>
M Place(const Panel<M> &moved, const Panel<M> &n, const Join &j, const double head[3]) {
    double snapAt[3], axis[3], e[3], front[3];
    NeighbourPoint(n, j.rel, j.point, snapAt);
    EdgeAxis(n, j.rel, axis);
    MovedPoint(moved, j.rel, j.point, e);
    posemath::Column(n.pose, 2, front);
    return Hinged<M>(snapAt, axis, Stacked(j.rel), e, head, front);
}

// Whether a's join `j` to n still holds where they are: its edge within `touch` of n's, its snap point
// lined up within it (a neighbour moved off it by hand, or a reset that moved one: the join is gone).
constexpr double kTouch = 0.01;
template <class M>
bool Holds(const Panel<M> &a, const Panel<M> &n, const Join &j, double touch = kTouch) {
    double off[3];
    if (!j.on() || j.to != n.id) return false;
    const double gap = Measure(a, n, j.rel, off);
    return gap >= 0 && gap <= touch && off[IndexOf(j.point)] <= touch;
}

// A snap: the join, and the pose the moved panel takes.
template <class M>
struct Snap {
    Join join;
    M pose{};
    double gap = 0;
};

// The moved panel at its raw pose (where the hand has it), snapped to the nearest edge of `others`
// within `reach`: *out, true. None near: false, and the panel goes where the hand has it. Of two as near,
// the lower id.
template <class M>
bool Find(const Panel<M> &moved, const std::vector<Panel<M>> &others, const double head[3], Snap<M> *out, double reach = kReach) {
    bool found = false;
    for (const Panel<M> &n : others) {
        if (n.id == moved.id) continue;
        for (Rel rel : {Rel::Right, Rel::Left, Rel::Above, Rel::Below}) {
            Point point = Point::None;
            const double gap = Gap(moved, n, rel, &point);
            if (gap < 0 || gap > reach) continue;
            if (found && (gap > out->gap || (gap == out->gap && n.id >= out->join.to))) continue;
            out->join = {n.id, rel, point};
            out->pose = Place(moved, n, out->join, head);
            out->gap = gap;
            found = true;
        }
    }
    return found;
}

// ---------------------------------------------------------------- the glow

// A short bar of the glow on one panel's surface: its middle (u, v), lying along the edge (vertical: up
// and down), `length` long, just inside the edge.
struct Bar {
    double u = 0, v = 0, length = 0;
    bool vertical = false;
};
// How long the glow's bars are on an edge this long: short, a quarter of it at most.
inline double BarLength(double edge) { return std::clamp(edge / 4, 0.04, 0.15); }

// The bar on a panel (`width` x `height`) at its snap point `point` of the edge facing the other panel.
// `side`: which edge, as the other panel sits from it (Right: its right edge; Above: its top edge).
// `inset`: how far in from the edge the bar's middle is.
inline Bar EdgeBar(Rel side, Point point, double width, double height, double inset) {
    Bar b;
    const double w = width / 2, h = height / 2;
    if (!Stacked(side)) {
        b.vertical = true, b.length = BarLength(height);
        b.u = side == Rel::Right ? w - inset : -w + inset;
        b.v = point == Point::Top ? h - b.length / 2 : point == Point::Bottom ? -h + b.length / 2 : 0;
    } else {
        b.length = BarLength(width);
        b.v = side == Rel::Above ? h - inset : -h + inset;
        b.u = point == Point::Left ? -w + b.length / 2 : point == Point::Right ? w - b.length / 2 : 0;
    }
    return b;
}
inline Rel Opposite(Rel r) {
    return r == Rel::Left ? Rel::Right : r == Rel::Right ? Rel::Left : r == Rel::Above ? Rel::Below : r == Rel::Below ? Rel::Above : Rel::None;
}
// Both bars of a snap: [0] on the moved panel, [1] on the neighbour, each at the snap point on the edge
// they share. (The moved panel's bar is at the same snap point as the neighbour's: its top corner meets
// the neighbour's top corner, and so on.)
inline void Bars(const Join &j, double movedW, double movedH, double toW, double toH, double inset, Bar out[2]) {
    out[0] = EdgeBar(Opposite(j.rel), j.point, movedW, movedH, inset);
    out[1] = EdgeBar(j.rel, j.point, toW, toH, inset);
}

// The bar's picture: `w` x `h` RGBA (straight alpha), `rgb` (0xRRGGBB) over its length, its ends and
// sides soft.
inline std::vector<uint8_t> BarTexture(int w, int h, uint32_t rgb) {
    std::vector<uint8_t> px(size_t(std::max(0, w)) * size_t(std::max(0, h)) * 4, 0);
    const double r = h / 2.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            // distance from the bar's spine (a line r in from each end), in units of r
            const double cx = std::clamp(x + 0.5, r, w - r), dx = x + 0.5 - cx, dy = y + 0.5 - r;
            const double d = std::sqrt(dx * dx + dy * dy) / r;
            if (d >= 1) continue;
            uint8_t *p = &px[(size_t(y) * size_t(w) + size_t(x)) * 4];
            p[0] = uint8_t(rgb >> 16), p[1] = uint8_t(rgb >> 8), p[2] = uint8_t(rgb);
            p[3] = uint8_t(std::clamp(1 - d * d, 0.0, 1.0) * 255 + 0.5);
        }
    return px;
}
constexpr uint32_t kCyan = 0x00e5ff;   // SNAP_GLOW_COLOR's default: not white, which is the resize edge's

// ---------------------------------------------------------------- the KDE layout's snap point

// A panel on kde_layout.py's flattened wall: left and right in degrees round the eye (growing to the
// right, 0 at yaw `origin`), bottom and top heights in metres.
struct Wall {
    double l = 0, r = 0, b = 0, t = 0;
    double midX() const { return (l + r) / 2; }
    double midY() const { return (b + t) / 2; }
};
inline double Wrap(double deg) { return deg - 360 * std::floor((deg + 180) / 360); }
inline double YawDeg(const double v[3]) { return std::atan2(-v[0], -v[2]) * 180 / M_PI; }   // layout_geometry.yaw_pitch
template <class M>
Wall WallOf(const Panel<M> &p, const double eye[3], double origin) {
    auto across = [&](const double pt[3]) {
        const double d[3] = {pt[0] - eye[0], pt[1] - eye[1], pt[2] - eye[2]};
        return -Wrap(YawDeg(d) - origin);
    };
    const double c[3] = {p.pose.m[0][3], p.pose.m[1][3], p.pose.m[2][3]};
    const double mid = across(c);
    Wall w{1e9, -1e9, 1e9, -1e9};
    for (double u : {-p.width / 2, p.width / 2})
        for (double v : {-p.height / 2, p.height / 2}) {
            double q[3];
            At(p, u, v, q);
            const double x = mid + Wrap(across(q) - mid);
            w.l = std::min(w.l, x), w.r = std::max(w.r, x), w.b = std::min(w.b, q[1]), w.t = std::max(w.t, q[1]);
        }
    return w;
}
inline bool SameRow(const Wall &a, const Wall &b) {
    return std::min(a.t, b.t) - std::max(a.b, b.b) >= kDeadZone * std::min(a.t - a.b, b.t - b.b);
}
inline double OverlapX(const Wall &a, const Wall &b) { return std::min(a.r, b.r) - std::max(a.l, b.l); }
inline bool Counts(const Wall &a, const Wall &b) { return OverlapX(a, b) >= kDeadZone * std::min(a.r - a.l, b.r - b.l); }

// The snap point the KDE layout rule takes for the moved panel above or below the others of its KDE layout
// (`layout`: the shown panels of the same desktop, not it), centred on the panel `centre` (shown, in
// `layout`, or hidden: then the shown one nearest its centre point is, kde_layout.py's arrange): the panel it
// goes on (`to`), above or below it (`rel`), at its left edge, centre or right edge (kde_layout.py's
// target and over_snap; `given`, the moved panel's edge snap, is taken when it's on that panel). False
// for a panel in the centre row (it goes beside, at the edge snap's point) or with nothing to go on.
// This is the rule for one panel: where several rows claim the same place (kde_layout.py's CLAIMS), the
// layout may still move it.
template <class M>
bool KdeSpot(const Panel<M> &moved, const std::vector<Panel<M>> &layout, const Panel<M> &centrePanel, const double eye[3], const Join &given,
             Join *out) {
    const double cc[3] = {centrePanel.pose.m[0][3] - eye[0], centrePanel.pose.m[1][3] - eye[1], centrePanel.pose.m[2][3] - eye[2]};
    const double origin = YawDeg(cc);   // (the centre panel's, hidden or not)
    struct Item { int id; Wall w; };
    std::vector<Item> all;
    for (const Panel<M> &p : layout)
        if (p.id != moved.id && p.id != centrePanel.id) all.push_back({p.id, WallOf(p, eye, origin)});
    const Item me{moved.id, WallOf(moved, eye, origin)};
    all.push_back(me);
    bool shown = moved.id == centrePanel.id;
    for (const Panel<M> &p : layout) shown |= p.id == centrePanel.id;
    if (shown && moved.id != centrePanel.id) all.push_back({centrePanel.id, WallOf(centrePanel, eye, origin)});
    // the centre: the centre panel, or with it hidden the shown one nearest its centre point (in its row, if any)
    int centre = centrePanel.id;
    if (!shown) {
        const Wall cw = WallOf(centrePanel, eye, origin);
        bool anyInRow = false;
        for (const Item &q : all) anyInRow |= SameRow(q.w, cw);
        const Item *best = nullptr;
        for (const Item &q : all) {
            if (anyInRow && !SameRow(q.w, cw)) continue;
            const double k[3] = {std::fabs(q.w.midX() - cw.midX()), std::fabs(q.w.midY() - cw.midY()), double(q.id)};
            if (!best || k[0] < std::fabs(best->w.midX() - cw.midX()) ||
                (k[0] == std::fabs(best->w.midX() - cw.midX()) &&
                 (k[1] < std::fabs(best->w.midY() - cw.midY()) || (k[1] == std::fabs(best->w.midY() - cw.midY()) && q.id < best->id))))
                best = &q;
        }
        if (!best) return false;
        centre = best->id;
    }
    if (moved.id == centre) return false;
    // the centre row (kde_layout.py's row_of)
    std::vector<Item> row;
    for (const Item &i : all)
        if (i.id == centre) row.push_back(i);
    for (;;) {
        const Item *best = nullptr;
        double key[3] = {0, 0, 0};
        for (const Item &q : all) {
            bool in = false, joins = false, stacked = false;
            for (const Item &p : row) {
                in |= p.id == q.id;
                joins |= SameRow(q.w, p.w);
                stacked |= Counts(q.w, p.w) && !SameRow(q.w, p.w);
            }
            if (in || !joins || stacked) continue;
            const double k[3] = {std::fabs(q.w.midY() - row[0].w.midY()), std::fabs(q.w.midX() - row[0].w.midX()), double(q.id)};
            if (!best || std::lexicographical_compare(k, k + 3, key, key + 3)) best = &q, std::copy(k, k + 3, key);
        }
        if (!best) break;
        row.push_back(*best);
    }
    for (const Item &p : row)
        if (p.id == moved.id) return false;   // beside, in the centre row
    auto nearestIn = [&](const Wall &w) {
        const Item *n = &row[0];
        for (const Item &q : row) {
            const double a = -OverlapX(w, q.w), b = -OverlapX(w, n->w);
            if (a < b || (a == b && std::fabs(q.w.midX()) < std::fabs(n->w.midX()))) n = &q;
        }
        return n;
    };
    const bool up = me.w.midY() > nearestIn(me.w)->w.midY();
    // what it could stand on: the centre row, and the panels on its side stacked toward it
    std::vector<Item> under;
    for (const Item &q : all) {
        if (q.id == moved.id || SameRow(q.w, me.w)) continue;
        bool inRow = false;
        for (const Item &p : row) inRow |= p.id == q.id;
        const bool sameSide = up ? q.w.midY() > nearestIn(q.w)->w.midY() : q.w.midY() < nearestIn(q.w)->w.midY();
        const bool nearer = up ? q.w.midY() < me.w.midY() : q.w.midY() > me.w.midY();
        if (inRow || (sameSide && nearer)) under.push_back(q);
    }
    if (under.empty()) return false;
    // the row nearest it that it overlaps across; overlapping none, the centre row (past its end)
    const Item *n0 = nullptr;
    for (const Item &q : under)
        if (Counts(me.w, q.w) && (!n0 || (up ? q.w.t > n0->w.t : q.w.b < n0->w.b))) n0 = &q;
    std::vector<Item> base;
    for (const Item &q : n0 ? under : row)
        if (!n0 || SameRow(q.w, n0->w)) base.push_back(q);
    // target: the one it overlaps more; none, the nearest across
    const Item *t = nullptr;
    bool anyCounts = false;
    for (const Item &q : base) anyCounts |= Counts(me.w, q.w);
    for (const Item &q : base) {
        if (anyCounts && !Counts(me.w, q.w)) continue;
        if (!t) { t = &q; continue; }
        const double a = -OverlapX(me.w, q.w), b = -OverlapX(me.w, t->w);
        if (a < b || (a == b && (std::fabs(q.w.midX()) < std::fabs(t->w.midX()) ||
                                 (std::fabs(q.w.midX()) == std::fabs(t->w.midX()) && q.id < t->id))))
            t = &q;
    }
    out->to = t->id;
    out->rel = up ? Rel::Above : Rel::Below;
    if (given.to == t->id && given.rel == out->rel && Fits(given.rel, given.point)) return out->point = given.point, true;
    // over_snap
    if (!Counts(me.w, t->w)) return out->point = me.w.midX() > t->w.midX() ? Point::Right : Point::Left, true;
    const Item *other = nullptr;
    for (const Item &q : base)
        if (q.id != t->id && Counts(me.w, q.w) && (!other || OverlapX(me.w, q.w) > OverlapX(me.w, other->w))) other = &q;
    if (other) return out->point = other->w.midX() > t->w.midX() ? Point::Right : Point::Left, true;   // into their shared corner
    const double off[3] = {std::fabs(me.w.l - t->w.l), std::fabs(me.w.midX() - t->w.midX()), std::fabs(me.w.r - t->w.r)};
    out->point = off[1] <= off[0] && off[1] <= off[2] ? Point::Centre : off[0] <= off[2] ? Point::Left : Point::Right;
    return true;
}

}  // namespace edgesnap
