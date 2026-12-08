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
// (ArrangeDesktopSoon). The centre panel is a swap's: a PC's display panel's its PC's primary monitor's panel,
// else Screen 1 (CentrePanelsFor, vrjoins.cpp, #50).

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
Size SizeOf(const SnapPanel &p) { return {p.width, p.height}; }
// The panel as a slide measures its turn from facing on (its pose and size: joinslide::Resized's `before`);
// no pose (pinned, say): its size only, and pose unset.
SnapPanel Now(int index, const Screen &s, bool *posed = nullptr) {
    Mat p{};
    const bool ok = ScreenPose(s, &p);
    if (posed) *posed = ok;
    return SnapPanelAt(index, s, p);
}

struct Watch {
    SnapPanel placed;         // as its group was placed (the resize's start, or the last slide)
    bool posed = false;       // ...with a pose
    Size seen;                // its size when last looked at
    int64_t dueMs = -1;       // slide at, if the size differs from `placed`'s (-1: not due)
    int64_t lastMs = 0, startMs = 0;
};
std::map<int, Watch> g_watch;
struct Began {
    SnapPanel was;
    bool posed = false;
};
std::map<int, Began> g_began;   // a resize under way: its panel as it was when it started

// Shown, and joined to any panel (one a hand has too: both of a grab between two are let go together; or
// a hidden one: nothing slides then, but the join is left to judge when it's shown: Sol, #22).
bool JoinedShown(int index) {
    const std::vector<SnapPanel> shown = SnapOthers(-1);
    if (!joinslide::IndexOf(shown).count(index)) return false;
    for (const auto &[owner, j] : JoinsNow())
        if (owner == index || j.to == index) return true;
    return false;
}

// The resized panels' groups placed again in one go (both of a grab between two together, each measured
// as it was before: Sol, #22 round 2): the panels moved, their joins set; the changed ones added to `changed`.
void Slide(const std::vector<int> &movers, const std::map<int, SnapPanel> &before, std::vector<int> *changed, bool *desktop) {
    double eye[3], centreAt[3];
    if (movers.empty() || !HeadPoint(eye)) return;
    const int index = movers.front();   // (for the log; both of a grab between two go by its centre panel)
    const centrepanel::Centres centres = CentrePanelsFor(index, eye, centreAt);
    std::map<int, edgesnap::Join> joins = JoinsNow();
    const std::vector<SnapPanel> hidden = GhostPanels(&joins);   // (a row closed over a hidden panel: #23)
    const auto r = joinslide::Resized(FreePanels(-1), joins, movers, centres, centreAt, eye, before, hidden);   // (turns from facing kept: a tilted row stays tilted)
    if (!r.ok) return;
    for (int i : r.changed) {
        const auto j = r.joins.find(i);
        const edgesnap::Join now = j == r.joins.end() ? edgesnap::Join{} : j->second;
        if (!TakeJoin(i, now)) continue;   // (a panel put away while hidden: where it's parked, Sol #23 S10)
        if (!now.on()) std::printf("screen %d: not joined (screen %d resized%s)\n", i + 1, index + 1,
                                              joinslide::Has(r.stayed, i) ? ": no room in its row to ride along" : "");
        changed->push_back(i);
    }
    for (const auto &[i, pose] : r.poses) {
        Screen &o = g_screens.at(i);
        SetAbsolute(o, pose);
        PlaceChrome(o);
        if (joinslide::Has(movers, i)) std::printf("screen %d: resized, back on its join\n", i + 1);
        else std::printf("screen %d: slid to stay joined (screen %d resized)\n", i + 1, index + 1);
        *desktop = *desktop || o.Desktop();
        if (!o.Desktop()) ArrangeAfterMove(o);   // (a PC's display panel: its PC's KDE layout follows, #19)
    }
    for (int i : r.stayed) std::printf("screen %d: stays: no room in its row to ride along\n", i + 1);
    if (!r.poses.empty() || !r.changed.empty())
        for (int i : movers) {
            *desktop = *desktop || g_screens.at(i).Desktop();
            if (!g_screens.at(i).Desktop()) ArrangeAfterMove(g_screens.at(i));
        }
    JudgeLater(r.deferred);
    std::fflush(stdout);
}
}  // namespace

void ResizeBegan(const Screen &s, int index) {
    Began b;
    b.was = Now(index, s, &b.posed);
    g_began[index] = b;
}

bool ResizeLetGo(Screen &s, int index) {
    const auto b = g_began.find(index);
    const bool began = b != g_began.end();
    const Began from = began ? b->second : Began{};
    if (began) g_began.erase(b);
    // joined: never turned to face the head on its own (FaceAfterResize would pull it off its join: Sol, #22
    // round 2); pressed and let go without a change of size, nothing slides either (it would only turn to
    // face the head again, and its neighbours with it, wherever the head has gone since)
    if (!JoinedShown(index)) return false;
    if (!began || !Differs(SizeOf(s), SizeOf(from.was))) return true;
    const int64_t now = NowMs();
    g_watch[index] = {from.was, from.posed, SizeOf(s), now, now, now};   // (the next tick: its drag's over everywhere then)
    return true;
}

void ResizeWheeled(Screen &s, int index) {
    const auto it = g_watch.find(index);
    if (it == g_watch.end() && !JoinedShown(index)) return;
    const int64_t now = NowMs();
    Watch w;   // (as it was before this step)
    if (it == g_watch.end()) w.placed = Now(index, s, &w.posed);
    else w.placed = it->second.placed, w.posed = it->second.posed;
    w.seen = SizeOf(s), w.dueMs = now + kQuietMs, w.lastMs = w.startMs = now;
    g_watch[index] = w;
}

void UpdateResizeSlide() {
    if (g_watch.empty()) return;
    const int64_t now = NowMs();
    std::vector<int> changed, due;
    std::map<int, SnapPanel> before;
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
            if (Differs(size, SizeOf(w.placed))) {   // (back as it was: nothing)
                due.push_back(it->first);
                if (w.posed) before[it->first] = w.placed;
            }
        }
        const bool settling = s.stretchW > 0 || w.dueMs >= 0 || now - w.lastMs < kTailMs;
        it = settling && now - w.startMs < kWatchMs ? std::next(it) : g_watch.erase(it);
    }
    // the ones due this tick in one placing (both of a grab between two are let go, and so due, together)
    Slide(due, before, &changed, &desktop);
    for (int i : due) {   // (a later size measures its turn on where this left it)
        const auto w = g_watch.find(i);
        if (w != g_watch.end()) w->second.placed = Now(i, g_screens.at(i), &w->second.posed);
    }
    if (!changed.empty()) KeepJoins(changed);   // (ft-layout hears once)
    if (desktop) ArrangeDesktopSoon();
}

}  // namespace ftvr
