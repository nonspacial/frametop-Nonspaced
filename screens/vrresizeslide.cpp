// Resizing a joined panel slides its neighbours (#22, as decided on #6 point 7; joinslide.h has the rule):
// its joined group is placed again from the centre panel outward, so its neighbours slide away from the
// centre panel to stay joined, the resized panel goes back on its own join (facing you again), and rows
// above and below ride along where their own row has room, or stay with their joins judged.
//   A user's resize of a panel counts: a laser's corner or edge (vr.cpp's UpdateDrag; both panels of a
// grab between two, vrresizeboth.cpp), a hand's pinch at a corner or tab (the hand carry's Resize), the
// fists' stretch (EndFarStretch), and the wheel on a PC window's panel's corner (ScaleWindowPanel). Not a
// two-hand stretch (a move: its drop judges its joins, SnapDropped), `width` (ft-layout placing a layout
// or profile), a tile's (the tiles place their own), "grab that" or a throw's width, nor a panel sized by
// what it shows.
//   Nothing slides while the resize goes on: the laser's point on the panel sets its size, and a panel
// moving under it feeds back (DEE-336). Let go (ResizeLetGo), the slide runs on the next tick; the wheel's
// once it has rested a moment (ResizeWheeled). Only a size that changed slides: a press and let-go of the
// handle, or a wheel back where it began, moves nothing (Sol, #22). A panel whose only joined neighbour is
// hidden slides nothing, but that join is left to judge once it's shown (JudgeLater). A size that settles later (a floating window's answer, a PC
// window's picture at its new size, a desktop screen's stretch given up) is watched until then, and slides
// again if it changed. ft-layout hears the changed joins once a tick (KeepJoins), and the KDE layout follows
// (ArrangeDesktopSoon). The centre panel is Screen 1 for now, as a swap's (CentrePanelAt, vrjoins.cpp, until #19).

#include "vrpanel.h"
#include "joinslide.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace ftvr {

namespace {
using SnapPanel = edgesnap::Panel<Mat>;

constexpr int64_t kQuietMs = 300;       // the wheel, or a size settling: no change this long, it slides
constexpr int64_t kTailMs = 1500;       // after a slide, its size watched this long (a floating window's answer)
constexpr int64_t kWatchMs = 35000;     // ...and never past this (a PC window's picture: up to 30 s)
constexpr double kChanged = 0.001;      // metres: a size this far from the one its group was placed at changed

struct Size {
    double w = 0, h = 0;
};
bool Differs(const Size &a, const Size &b) { return std::fabs(a.w - b.w) > kChanged || std::fabs(a.h - b.h) > kChanged; }
Size SizeOf(const Screen &s) { return {s.metres, s.heightMetres()}; }

struct Watch {
    Size placed;              // the size its group was placed at (the resize's start, or the last slide)
    Size seen;                // its size when last looked at
    int64_t dueMs = -1;       // slide at, if the size differs from `placed` (-1: not due)
    int64_t lastMs = 0, startMs = 0;
};
std::map<int, Watch> g_watch;
std::map<int, Size> g_began;   // a resize under way: its panel's size when it started

// Shown, and joined to any panel (one a hand has too: both of a grab between two are let go together; or
// a hidden one: nothing slides then, but the join is left to judge when it's shown: Sol, #22).
bool JoinedShown(int index) {
    const std::vector<SnapPanel> shown = SnapOthers(-1);
    if (!joinslide::IndexOf(shown).count(index)) return false;
    for (const auto &[owner, j] : JoinsNow())
        if (owner == index || j.to == index) return true;
    return false;
}

// Panel `index`'s group placed again: the panels moved, their joins set; the changed ones added to `changed`.
void Slide(int index, std::vector<int> *changed, bool *desktop) {
    const auto it = g_screens.find(index);
    double eye[3], centreAt[3];
    if (it == g_screens.end() || it->second.drag != Drag::None || !HeadPoint(eye)) return;
    const int centre = CentrePanelAt(eye, centreAt);
    const auto r = joinslide::Resized(FreePanels(-1), JoinsNow(), index, centre, centreAt, eye);
    if (!r.ok) return;
    for (int i : r.changed) {
        const auto o = g_screens.find(i);
        if (o == g_screens.end()) continue;
        const auto j = r.joins.find(i);
        o->second.join = j == r.joins.end() ? edgesnap::Join{} : j->second;
        if (!o->second.join.on()) std::printf("screen %d: not joined (screen %d resized%s)\n", i + 1, index + 1,
                                              joinslide::Has(r.stayed, i) ? ": no room in its row to ride along" : "");
        changed->push_back(i);
    }
    for (const auto &[i, pose] : r.poses) {
        Screen &o = g_screens.at(i);
        SetAbsolute(o, pose);
        PlaceChrome(o);
        if (i == index) std::printf("screen %d: resized, back on its join\n", i + 1);
        else std::printf("screen %d: slid to stay joined (screen %d resized)\n", i + 1, index + 1);
        *desktop = *desktop || o.Desktop();
    }
    for (int i : r.stayed) std::printf("screen %d: stays: no room in its row to ride along\n", i + 1);
    if (!r.poses.empty() || !r.changed.empty()) *desktop = *desktop || it->second.Desktop();
    JudgeLater(r.deferred);
    std::fflush(stdout);
}
}  // namespace

void ResizeBegan(const Screen &s, int index) { g_began[index] = SizeOf(s); }

bool ResizeLetGo(Screen &s, int index) {
    const auto b = g_began.find(index);
    if (b == g_began.end()) return false;
    const Size from = b->second;
    g_began.erase(b);
    // pressed and let go without a change of size: nothing (it would only turn to face the head again, and
    // its neighbours with it, wherever the head has gone since: Sol, #22)
    if (!Differs(SizeOf(s), from) || !JoinedShown(index)) return false;
    const int64_t now = NowMs();
    g_watch[index] = {from, SizeOf(s), now, now, now};   // (the next tick: its drag's over everywhere then)
    return true;
}

void ResizeWheeled(Screen &s, int index) {
    const auto it = g_watch.find(index);
    if (it == g_watch.end() && !JoinedShown(index)) return;
    const int64_t now = NowMs();
    const Size placed = it == g_watch.end() ? SizeOf(s) : it->second.placed;   // (before this step)
    g_watch[index] = {placed, SizeOf(s), now + kQuietMs, now, now};
}

void UpdateResizeSlide() {
    if (g_watch.empty()) return;
    const int64_t now = NowMs();
    std::vector<int> changed;
    bool desktop = false;
    for (auto it = g_watch.begin(); it != g_watch.end();) {
        const auto sit = g_screens.find(it->first);
        if (sit == g_screens.end() || sit->second.drag != Drag::None || FarStretching(sit->second)) {   // gone, or a hand has it again
            it = g_watch.erase(it);
            continue;
        }
        Screen &s = sit->second;
        Watch &w = it->second;
        const Size size = SizeOf(s);
        if (Differs(size, w.seen)) w.seen = size, w.dueMs = now + kQuietMs;   // settling: once it rests
        if (w.dueMs >= 0 && now >= w.dueMs) {
            w.dueMs = -1, w.lastMs = now;
            if (Differs(size, w.placed)) w.placed = size, Slide(it->first, &changed, &desktop);   // (back as it was: nothing)
        }
        const bool settling = s.stretchW > 0 || w.dueMs >= 0 || now - w.lastMs < kTailMs;
        it = settling && now - w.startMs < kWatchMs ? std::next(it) : g_watch.erase(it);
    }
    if (!changed.empty()) KeepJoins(changed);   // (ft-layout hears once)
    if (desktop) ArrangeDesktopSoon();
}

}  // namespace ftvr
