// The touch modifiers' tinted beam (#28; vrbeam.cpp draws it, touchmods.h picks its colours): a thin flat
// strip from the right controller's laser tip to where that laser hits the panel, over SteamVR's own beam,
// turned about its length to face the eyes. Its texture is the colours in segments of kSegment metres,
// from the controller on, kept to the beam's length with texture bounds (a part of the texture from its
// top, as a floating window's crop) so the segments stay put as the beam grows or shrinks. The texture
// changes only with the colours, so a frame's cost is its pose, its bounds and the hit test. The overlay
// rides on the controller (OnDevice), so SteamVR moves it with the controller's predicted pose, as it
// does its own laser. Its length comes from a hit test cast from that same predicted pose (OnLaser);
// only its turn about its length to face the eyes uses the tick's (unpredicted) head pose.
//   M is any type with a float m[3][4] (vr::HmdMatrix34_t in vrbeam.cpp). Header only, no OpenVR, so its
// test runs anywhere (screens/tests/laserbeam-test.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "posemath.h"

namespace laserbeam {

// SteamVR's own beam, at the default dashboard.laserRayWidthScale, is taken to be at most kSteamVrBeam
// across (an assumption, not measured: scripts/update-check.py asks for it to be looked at after a SteamVR
// update). The strip is opaque across all of it and kCoreMargin more each side, so none of SteamVR's
// white or cyan shows at its sides, nor with a beam a little wider than assumed (a SteamVR update, or a
// sweep's prediction a little off).
constexpr double kSteamVrBeam = 0.004;
constexpr double kCoreMargin = 0.0005;   // metres of opaque strip past SteamVR's beam on each side
constexpr double kWidth = 0.006;     // metres across: wider than SteamVR's beam and the margins, so it covers them
constexpr double kSegment = 0.05;    // a chord's colours take turns every this many metres
constexpr double kShortest = 0.01;   // a hit nearer than this to the tip: no beam
constexpr int kTexW = 16;            // texture pixels across...
constexpr int kSegPx = 4;            // ...and along a segment
constexpr double kReach = 10;        // metres of segments in the texture: a longer beam stretches them
constexpr int kTexH = int(kReach / kSegment) * kSegPx;

// A beam's overlay: its pose (y along it toward the tip, so the texture's top is at the controller; z
// out of its face toward the eyes), the texture's part it shows (v from 0 to vMax) and the texel aspect
// that makes kWidth across come out `length` long. ok false: nothing to draw.
template <class M>
struct Placed {
    M pose{};
    double length = 0;
    float vMax = 1, aspect = 1;
    bool ok = false;
};

// The overlay's height for a width, a texture w x h pixels, the part of it shown (vMax) and a texel aspect
// (OpenVR: texel width / height; the part shown sets the shape, as a floating window's crop does).
inline double Height(double width, int w, int h, double vMax, double aspect) { return width * h * vMax / (w * aspect); }

// The beam from the laser's tip to its hit (metres, in the room), facing `eye`.
template <class M>
Placed<M> Place(const double tip[3], const double hit[3], const double eye[3]) {
    Placed<M> p;
    double y[3] = {tip[0] - hit[0], tip[1] - hit[1], tip[2] - hit[2]};
    const double len = std::sqrt(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]);
    if (!(len >= kShortest)) return p;
    for (double &c : y) c /= len;
    const double mid[3] = {(tip[0] + hit[0]) / 2, (tip[1] + hit[1]) / 2, (tip[2] + hit[2]) / 2};
    // z: toward the eye, square to the beam; seen straight down its length, any square one
    double z[3] = {eye[0] - mid[0], eye[1] - mid[1], eye[2] - mid[2]};
    double along = z[0] * y[0] + z[1] * y[1] + z[2] * y[2];
    for (int k = 0; k < 3; ++k) z[k] -= along * y[k];
    double zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (zl < 1e-6) {
        const double a[3] = {std::fabs(y[1]) < 0.9 ? 0.0 : 1.0, std::fabs(y[1]) < 0.9 ? 1.0 : 0.0, 0};
        along = a[0] * y[0] + a[1] * y[1];
        for (int k = 0; k < 3; ++k) z[k] = a[k] - along * y[k];
        zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    }
    for (double &c : z) c /= zl;
    const double x[3] = {y[1] * z[2] - y[2] * z[1], y[2] * z[0] - y[0] * z[2], y[0] * z[1] - y[1] * z[0]};
    for (int k = 0; k < 3; ++k) {
        p.pose.m[k][0] = float(x[k]), p.pose.m[k][1] = float(y[k]), p.pose.m[k][2] = float(z[k]);
        p.pose.m[k][3] = float(mid[k]);
    }
    p.length = len;
    p.vMax = float(std::min(1.0, len / kReach));
    p.aspect = float(kWidth * kTexH * p.vMax / (kTexW * len));
    p.ok = true;
    return p;
}

// The beam's pose relative to `device` (SetOverlayTransformTrackedDeviceRelative), from its pose in the
// room and the device's at the same moment: drawn on the device, SteamVR carries it with the device's
// predicted pose, so it keeps up with SteamVR's laser through a sweep.
template <class M>
M OnDevice(const M &device, const M &pose) {
    return posemath::Mul(posemath::Inverse(device), pose);
}

// The beam on `device` (OnDevice's pose) from one pose of it: its laser from the tip (`tipOffset`, in the
// device's frame, pointing down -z) to `hit`, where that pose's laser meets the panel, facing `eye`. Give
// it the pose predicted for when the frame shows, and the hit cast from that pose (vrbeam.cpp): SteamVR
// draws the beam at that pose, so its end is on the panel even through a sweep.
template <class M>
Placed<M> OnLaser(const M &device, const M &tipOffset, const double hit[3], const double eye[3]) {
    const M l = posemath::Mul(device, tipOffset);
    const double tip[3] = {l.m[0][3], l.m[1][3], l.m[2][3]};
    Placed<M> p = Place<M>(tip, hit, eye);
    if (p.ok) p.pose = OnDevice(device, p.pose);
    return p;
}

// The texture: kTexW x kTexH RGBA, the colours (0xRRGGBB) in turn every kSegPx rows from the top (the
// controller's end), opaque across but its outermost texel each side, which is half see-through so the
// edge isn't a hard step. One colour: all of it that colour.
inline std::vector<uint8_t> Texture(const uint32_t *rgb, unsigned n) {
    std::vector<uint8_t> px(size_t(kTexW) * kTexH * 4, 0);
    if (!n) return px;
    for (int r = 0; r < kTexH; ++r) {
        const uint32_t c = rgb[unsigned(r / kSegPx) % n];
        for (int x = 0; x < kTexW; ++x) {
            uint8_t *q = &px[(size_t(r) * kTexW + x) * 4];
            q[0] = uint8_t(c >> 16), q[1] = uint8_t(c >> 8), q[2] = uint8_t(c), q[3] = x == 0 || x == kTexW - 1 ? 160 : 255;
        }
    }
    return px;
}

}  // namespace laserbeam
