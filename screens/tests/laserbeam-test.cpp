// The touch modifiers' tinted beam (screens/laserbeam.h): from the laser's tip to its hit, ending on the
// panel's surface (a curved one's too), facing the eyes, as long as the laser, its segments a fixed length
// in the room, and its texture the colours in turn from the controller.
#include "../laserbeam.h"
#include "../posemath.h"

#include <cmath>
#include <cstdio>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}
static bool near(double a, double b, double tol = 1e-4) { return std::fabs(a - b) < tol; }

struct M {  // as vr::HmdMatrix34_t
    float m[3][4];
};
using laserbeam::Placed;

// The rotation part is orthonormal and right-handed.
static bool rigid(const M &m) {
    double c[3][3];
    for (int j = 0; j < 3; ++j) posemath::Column(m, j, c[j]);
    const double cross[3] = {c[0][1] * c[1][2] - c[0][2] * c[1][1], c[0][2] * c[1][0] - c[0][0] * c[1][2],
                             c[0][0] * c[1][1] - c[0][1] * c[1][0]};
    for (int i = 0; i < 3; ++i)
        if (!near(posemath::Dot3(c[i], c[i]), 1) || !near(posemath::Dot3(c[i], c[(i + 1) % 3]), 0)) return false;
    return near(cross[0], c[2][0]) && near(cross[1], c[2][1]) && near(cross[2], c[2][2]);
}
// The beam's two ends: its centre -+ half its length along y (the tip's end is +y).
static void Ends(const Placed<M> &p, double tipEnd[3], double hitEnd[3]) {
    for (int k = 0; k < 3; ++k) {
        tipEnd[k] = p.pose.m[k][3] + p.pose.m[k][1] * p.length / 2;
        hitEnd[k] = p.pose.m[k][3] - p.pose.m[k][1] * p.length / 2;
    }
}
static bool same(const M &a, const M &b, double tol = 1e-4) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j)
            if (!near(a.m[i][j], b.m[i][j], tol)) return false;
    return true;
}
static bool same3(const double a[3], const double b[3], double tol = 1e-4) {
    return near(a[0], b[0], tol) && near(a[1], b[1], tol) && near(a[2], b[2], tol);
}
// The overlay comes out as long as the beam: kWidth across, the texture's part shown, the texel aspect.
static bool longAsBeam(const Placed<M> &p) {
    return near(laserbeam::Height(laserbeam::kWidth, laserbeam::kTexW, laserbeam::kTexH, p.vMax, p.aspect), p.length, 1e-4 * p.length);
}

int main() {
    using laserbeam::Place;
    // Straight out in front, the eyes above and behind the controller.
    {
        const double tip[3] = {0.2, 1.0, -0.3}, hit[3] = {0.2, 1.2, -2.3}, eye[3] = {0, 1.6, 0};
        const Placed<M> p = Place<M>(tip, hit, eye);
        double a[3], b[3];
        Ends(p, a, b);
        check("a beam: its length is the laser's, tip to hit", p.ok && near(p.length, std::sqrt(0.04 + 4.0)));
        check("...from the tip to the hit", same3(a, tip) && same3(b, hit));
        check("...a rigid pose", rigid(p.pose));
        // its face (z) is the way to the eyes, square to its length (y): as square-on to them as it turns
        double z[3], y[3], toEye[3];
        posemath::Column(p.pose, 2, z);
        posemath::Column(p.pose, 1, y);
        for (int k = 0; k < 3; ++k) toEye[k] = eye[k] - p.pose.m[k][3];
        const double along = posemath::Dot3(toEye, y);
        double square[3];
        for (int k = 0; k < 3; ++k) square[k] = toEye[k] - along * y[k];
        const double n = std::sqrt(posemath::Dot3(square, square));
        for (double &c : square) c /= n;
        check("...its face toward the eyes, square to its length", same3(z, square) && near(posemath::Dot3(z, y), 0));
        check("...as long as the laser on the headset (width, the texture's part, texel aspect)", longAsBeam(p));
        // its segments are kSegment long in the room: the rows shown, over its length
        const double rowsPerMetre = p.vMax * laserbeam::kTexH / p.length;
        check("...its segments kSegment metres long", near(laserbeam::kSegPx / rowsPerMetre, laserbeam::kSegment));
    }
    // Its face turns to the eyes as they move round it: from the side, the face is that side's.
    {
        const double tip[3] = {0, 1, 0}, hit[3] = {0, 1, -2};
        const double left[3] = {-1, 1, -1}, above[3] = {0, 3, -1};
        const Placed<M> a = Place<M>(tip, hit, left), b = Place<M>(tip, hit, above);
        check("seen from the left, it faces left", a.ok && near(a.pose.m[0][2], -1) && rigid(a.pose));
        check("seen from above, it faces up", b.ok && near(b.pose.m[1][2], 1) && rigid(b.pose));
        check("...and runs toward the tip (+y: the texture's top at the controller)", near(a.pose.m[2][1], 1) && near(b.pose.m[2][1], 1));
    }
    // Seen straight down its length (the eye on its line), it still has a face.
    {
        const double tip[3] = {0, 1, 0}, hit[3] = {0, 1, -2}, eye[3] = {0, 1, 0.5};
        const Placed<M> p = Place<M>(tip, hit, eye);
        check("the eyes on its line: still a rigid pose from tip to hit", p.ok && rigid(p.pose) && near(p.length, 2));
        const double down[3] = {0, 0, 0}, up[3] = {0, 3, 0}, over[3] = {0, 4, 0};
        const Placed<M> v = Place<M>(down, up, over);
        check("...a vertical one too", v.ok && rigid(v.pose) && near(v.length, 3));
    }
    // On the controller: the pose relative to it puts the beam where it was in the room, and as the
    // controller sweeps on (SteamVR's prediction moves it), the beam's start stays on its tip and its
    // length along the tip's laser.
    {
        const M device = posemath::PanelPose<M>(0.25, 1.05, -0.2, -15, 30, 10);
        const M tipOffset = posemath::Mul(posemath::Translation<M>(0, -0.01, -0.05), posemath::PanelPose<M>(0, 0, 0, 0, -40, 0));
        const M l = posemath::Mul(device, tipOffset);
        const double tip[3] = {l.m[0][3], l.m[1][3], l.m[2][3]};
        const double d = 1.7, hit[3] = {tip[0] - l.m[0][2] * d, tip[1] - l.m[1][2] * d, tip[2] - l.m[2][2] * d};
        const double eye[3] = {0, 1.6, 0};
        const Placed<M> p = Place<M>(tip, hit, eye);
        const M rel = laserbeam::OnDevice(device, p.pose);
        check("on the controller: where it was in the room", p.ok && rigid(rel) && same(posemath::Mul(device, rel), p.pose));
        // swept 20 degrees on, and 3 cm along (SteamVR's predicted pose)
        const M moved = posemath::Mul(posemath::Translation<M>(0.03, 0, 0), posemath::Mul(device, posemath::PanelPose<M>(0, 0, 0, 20, 0, 0)));
        const M now = posemath::Mul(moved, rel), l2 = posemath::Mul(moved, tipOffset);
        double start[3], end[3];
        for (int k = 0; k < 3; ++k) {
            start[k] = now.m[k][3] + now.m[k][1] * p.length / 2;
            end[k] = now.m[k][3] - now.m[k][1] * p.length / 2;
        }
        const double tip2[3] = {l2.m[0][3], l2.m[1][3], l2.m[2][3]};
        const double hit2[3] = {tip2[0] - l2.m[0][2] * d, tip2[1] - l2.m[1][2] * d, tip2[2] - l2.m[2][2] * d};
        check("...swept on, it starts at the tip and runs down its laser", same3(start, tip2) && same3(end, hit2));
    }
    // Swept toward a panel that stays put: SteamVR draws the strip at the controller's predicted pose, so
    // its length must be that pose's laser's to the panel, not the tick's (Sol #28 S1: a 1 degree sweep
    // toward a panel 2 m away left it about 5 cm short). OnLaser places it from one pose, the predicted one.
    {
        // a flat panel 2 m ahead, turned 60 degrees: the laser meets it farther as it sweeps
        const M panel = posemath::PanelPose<M>(0, 1.2, -2, 60, 0, 0);
        double n[3], c[3];
        posemath::Column(panel, 2, n);
        for (int k = 0; k < 3; ++k) c[k] = panel.m[k][3];
        auto meet = [&](const M &l, double hit[3]) {   // (ComputeOverlayIntersection, on a plane)
            const double o[3] = {l.m[0][3], l.m[1][3], l.m[2][3]}, d[3] = {-l.m[0][2], -l.m[1][2], -l.m[2][2]};
            const double oc[3] = {c[0] - o[0], c[1] - o[1], c[2] - o[2]};
            const double t = posemath::Dot3(oc, n) / posemath::Dot3(d, n);
            for (int k = 0; k < 3; ++k) hit[k] = o[k] + d[k] * t;
        };
        auto onPanel = [&](const double q[3]) {
            const double cq[3] = {q[0] - c[0], q[1] - c[1], q[2] - c[2]};
            return std::fabs(posemath::Dot3(cq, n));
        };
        const M tipOffset = posemath::Mul(posemath::Translation<M>(0, -0.01, -0.05), posemath::PanelPose<M>(0, 0, 0, 0, -40, 0));
        const M tick = posemath::PanelPose<M>(0.1, 1.0, -0.2, 0, 40, 0);   // (aims level: the tip's -40 down)
        const M predicted = posemath::Mul(tick, posemath::PanelPose<M>(0, 0, 0, 1, 0, 0));   // a 1 degree sweep on
        const double eye[3] = {0, 1.6, 0};
        double hitTick[3], hitNow[3];
        meet(posemath::Mul(tick, tipOffset), hitTick);
        meet(posemath::Mul(predicted, tipOffset), hitNow);
        const Placed<M> p = laserbeam::OnLaser(predicted, tipOffset, hitNow, eye);
        double s[3], e[3];
        Ends(p, s, e);
        double sd[3], ed[3];   // where SteamVR draws them: on the predicted pose
        for (int k = 0; k < 3; ++k) {
            sd[k] = predicted.m[k][0] * s[0] + predicted.m[k][1] * s[1] + predicted.m[k][2] * s[2] + predicted.m[k][3];
            ed[k] = predicted.m[k][0] * e[0] + predicted.m[k][1] * e[1] + predicted.m[k][2] * e[2] + predicted.m[k][3];
        }
        const M lNow = posemath::Mul(predicted, tipOffset);
        const double tipNow[3] = {lNow.m[0][3], lNow.m[1][3], lNow.m[2][3]};
        check("swept toward a still panel: drawn from its tip to the panel, from the predicted pose",
              p.ok && same3(sd, tipNow) && same3(ed, hitNow) && onPanel(ed) < 1e-4);
        // the tick's hit, kept on the predicted pose (the old way), falls short of the panel by centimetres
        const Placed<M> stale = laserbeam::OnLaser(tick, tipOffset, hitTick, eye);
        Ends(stale, s, e);
        for (int k = 0; k < 3; ++k) ed[k] = predicted.m[k][0] * e[0] + predicted.m[k][1] * e[1] + predicted.m[k][2] * e[2] + predicted.m[k][3];
        check("...where the tick's hit, carried by the predicted pose, would miss it by centimetres", onPanel(ed) > 0.01);
    }
    // A hit at the tip: nothing to draw.
    {
        const double tip[3] = {0, 1, 0}, hit[3] = {0, 1, -0.005}, eye[3] = {0, 1.6, 0.2};
        check("a hit within a centimetre of the tip: no beam", !Place<M>(tip, hit, eye).ok);
    }
    // Longer than the texture's segments reach: all of it, stretched, still the laser's length.
    {
        const double tip[3] = {0, 1, 0}, hit[3] = {0, 1, -(laserbeam::kReach + 4)}, eye[3] = {0, 1.6, 0.2};
        const Placed<M> p = Place<M>(tip, hit, eye);
        check("past kReach: the whole texture, as long as the laser", p.ok && p.vMax == 1 && longAsBeam(p));
        const double shortHit[3] = {0, 1, -0.5};
        const Placed<M> s = Place<M>(tip, shortHit, eye);
        check("...a short one shows the texture's top part", s.ok && near(s.vMax, 0.5 / laserbeam::kReach) && longAsBeam(s));
    }
    // A curved panel: the laser hits its cylinder (SteamVR's ComputeOverlayIntersection in vrbeam.cpp),
    // and the beam ends there, on the surface, not on the flat panel's plane.
    {
        const double curve = 1.2;   // radius, metres
        const M panel = posemath::PanelPose<M>(0.3, 1.4, -1.5, 20, -10, 0);
        const double u = 0.45, v = -0.1;   // along the arc from its centre, up
        const double a = u / curve;
        const double q[3] = {curve * std::sin(a), v, curve - curve * std::cos(a)};   // vr.cpp's OnSurface
        double hit[3];
        for (int k = 0; k < 3; ++k) hit[k] = panel.m[k][0] * q[0] + panel.m[k][1] * q[1] + panel.m[k][2] * q[2] + panel.m[k][3];
        const double tip[3] = {0.1, 1.1, -0.2}, eye[3] = {0, 1.6, 0};
        const Placed<M> p = Place<M>(tip, hit, eye);
        double s[3], e[3];
        Ends(p, s, e);
        // the end, back in the panel's frame, on its surface
        const M inv = posemath::Inverse(panel);
        double local[3], on[3];
        for (int k = 0; k < 3; ++k) local[k] = inv.m[k][0] * e[0] + inv.m[k][1] * e[1] + inv.m[k][2] * e[2] + inv.m[k][3];
        posemath::OnPanel(curve, local, on);
        check("a curved panel: the beam ends at the hit", p.ok && same3(e, hit) && same3(s, tip));
        check("...on its surface, where the laser meets it", near(on[2], 0, 1e-4) && near(on[0], u, 1e-4) && near(on[1], v, 1e-4));
        check("...not on the flat plane's (the curve brings that point out)", local[2] > 0.05);
    }
    // The texture: one colour all along; a chord's in turn from the controller, in the order given.
    {
        const uint32_t one[1] = {0xFFE01Au}, two[2] = {0xFFE01Au, 0xFF8214u}, three[3] = {0xFFE01Au, 0x2EE04Bu, 0xFF8214u};
        auto rgbAt = [](const std::vector<uint8_t> &px, int row, int col) {
            const uint8_t *q = &px[(size_t(row) * laserbeam::kTexW + col) * 4];
            return uint32_t(q[0]) << 16 | uint32_t(q[1]) << 8 | q[2];
        };
        const auto a = laserbeam::Texture(one, 1), b = laserbeam::Texture(two, 2), c = laserbeam::Texture(three, 3);
        check("the texture is kTexW x kTexH RGBA", a.size() == size_t(laserbeam::kTexW) * laserbeam::kTexH * 4);
        bool uniform = true;
        for (int r = 0; r < laserbeam::kTexH; ++r)
            for (int x = 0; x < laserbeam::kTexW; ++x) uniform &= rgbAt(a, r, x) == one[0];
        check("one colour: all of it", uniform);
        bool alternate = true;
        for (int r = 0; r < laserbeam::kTexH; ++r) {
            alternate &= rgbAt(b, r, 3) == two[(r / laserbeam::kSegPx) % 2];
            alternate &= rgbAt(c, r, 3) == three[(r / laserbeam::kSegPx) % 3];
        }
        check("a chord: its colours take turns, segment by segment, in the order given", alternate);
        check("...the first at the controller's end (the top row)", rgbAt(b, 0, 3) == two[0] && rgbAt(c, laserbeam::kSegPx, 3) == three[1]);
        // opaque across SteamVR's beam (kSteamVrBeam, assumed) and kCoreMargin more each side, so none of its
        // white or cyan shows beside it, nor beside one a little wider (council round 1); at most its
        // outermost texel each side soft, and that one more than half opaque
        int opaque = 0;
        bool edges = true;
        for (int x = 0; x < laserbeam::kTexW; ++x) {
            const uint8_t a = b[x * 4 + 3];
            opaque += a == 255;
            edges &= a == 255 || ((x == 0 || x == laserbeam::kTexW - 1) && a > 128);
            edges &= a == b[(laserbeam::kTexW - 1 - x) * 4 + 3];
        }
        check("opaque across SteamVR's beam's width and a margin each side",
              opaque * laserbeam::kWidth / laserbeam::kTexW >= laserbeam::kSteamVrBeam + 2 * laserbeam::kCoreMargin - 1e-9);
        check("...soft only in its outermost texel each side, symmetric", edges && opaque >= laserbeam::kTexW - 2);
        check("no colours: clear", laserbeam::Texture(one, 0)[3] == 0);
    }
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
