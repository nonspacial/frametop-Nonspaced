// What edge snapping's joins share between a swap (vrpanelswap.cpp) and a resize's slide
// (vrresizeslide.cpp): where the head is, the panels they go by, each panel's centre panel (centrepanel.h:
// a PC's display panel's is its PC's primary monitor's, as ft-layout tells it, #50), and the joins either
// left to judge because one end was hidden (joinslide.h's Placed::deferred), judged once both are shown.

#include "vrpanel.h"
#include "joinslide.h"

#include <array>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>

namespace ftvr {

namespace {
// Joins a swap re-pointed, or a resize's slide moved one end of, with the other end hidden: judged once
// both are shown (JudgeDeferred, each tick while there are any).
std::map<int, edgesnap::Join> g_deferred;
// Each PC's display panels' centre panel, as ft-layout tells it (`centre`); every other panel's is Screen 1.
centrepanel::Table g_centres;
}  // namespace

bool HeadPoint(double out[3]) {
    Mat head;
    if (!DevicePose(vr::k_unTrackedDeviceIndex_Hmd, &head)) return false;
    for (int k = 0; k < 3; ++k) out[k] = head.m[k][3];
    return true;
}

std::vector<edgesnap::Panel<Mat>> FreePanels(int index) {
    std::vector<edgesnap::Panel<Mat>> out;
    for (const edgesnap::Panel<Mat> &p : SnapOthers(index)) {
        const auto it = g_screens.find(p.id);
        if (it != g_screens.end() && it->second.drag == Drag::None) out.push_back(p);
    }
    return out;
}

// Panel index's centre panel, hidden or not: a PC's display panel's, its PC's primary monitor's panel
// (ft-layout's `centre`, from the PC's GET /api/frametop/monitors); any other's (or a PC's with no primary
// monitor's panel here), Screen 1, as the Frame desktop's KDE layout has it (ft_layout's screen_1). Then the
// other layouts' centre panels, for a group joined across two (centrepanel::Table::For).
//   A centre panel hidden on its own (#23) is stood in for, with standIn, by the panel of its own layout
// joined to it nearest its centre point, one joined beside it first (centrepanel::StandIn), as the KDE
// layout makes that one primary while it's hidden: a tilt's centre row, a swap's or a resize's root. Its
// centre point in out stays the hidden one's. A hide or a show's slide (vrhideslide.cpp) goes by the hidden
// one itself, its centre point fixed.
centrepanel::Centres CentrePanelsFor(int index, const double eye[3], double out[3], bool standIn) {
    for (int k = 0; k < 3; ++k) out[k] = eye[k];
    // (a PC monitor's panel put away while it's hidden is still its PC's centre panel, where it was parked)
    std::map<int, edgesnap::Join> joins = JoinsNow();
    std::map<int, Mat> away;
    for (const auto &p : PutAwayPanels(&joins)) away[p.id] = p.pose;
    centrepanel::Centres o = g_centres.For(index, [&](int id) { return g_screens.count(id) > 0 || away.count(id) > 0; });
    const auto poseOf = [&](int id, Mat *p) {
        const auto s = g_screens.find(id);
        if (s != g_screens.end()) return ScreenPose(s->second, p);
        const auto k = away.find(id);
        return k != away.end() && (*p = k->second, true);
    };
    const auto hidden = [&](int id) {
        const auto s = g_screens.find(id);
        return s != g_screens.end() ? s->second.alone : away.count(id) > 0;
    };
    Mat cp;
    if (poseOf(o.own, &cp))
        for (int k = 0; k < 3; ++k) out[k] = cp.m[k][3];
    if (!standIn) return o;
    const std::vector<edgesnap::Panel<Mat>> room = SnapOthers(-1);
    const auto standingIn = [&](int c) {
        Mat p;
        if (!hidden(c) || !poseOf(c, &p)) return c;
        // of its own layout only, as its KDE layout has them (Sol, #23 round 2): the Frame's desktop screens
        // for Screen 1, its PC's display panels for a PC's
        const auto mine = [&](int id) {
            if (c != centrepanel::kScreen1) return g_centres.Has(id) && g_centres.Of(id) == c;
            const auto s = g_screens.find(id);
            return s != g_screens.end() && s->second.Desktop();
        };
        std::vector<centrepanel::Link> links;
        for (const auto &[owner, j] : joins)
            if (mine(owner) && mine(j.to)) links.push_back({owner, j.to, !edgesnap::Stacked(j.rel)});
        std::map<int, std::array<double, 3>> near;
        for (const auto &q : room)
            if (mine(q.id)) near[q.id] = {q.pose.m[0][3], q.pose.m[1][3], q.pose.m[2][3]};
        const double at[3] = {p.m[0][3], p.m[1][3], p.m[2][3]};
        const int by = centrepanel::StandIn(c, links, near, at);
        return by >= 0 ? by : c;
    };
    centrepanel::Centres stood(standingIn(o.own));
    for (int id : o.others) {
        const int by = standingIn(id);
        if (by != stood.own && !joinslide::Has(stood.others, by)) stood.others.push_back(by);
    }
    return stood;
}

// Every panel hidden on its own that a joined row closes over (#23): in the room (not pinned, a tile, glued
// to another, waiting for the dashboard or held by a hand), where it was last shown, and the PC monitors'
// panels put away while hidden (PutAwayPanels), whose joins are added to *joins. A hide's slide, a resize's
// and a swap all go by them (joinslide::WithGhosts).
std::vector<edgesnap::Panel<Mat>> GhostPanels(std::map<int, edgesnap::Join> *joins) {
    std::vector<edgesnap::Panel<Mat>> out;
    for (auto &[i, s] : g_screens) {
        Mat p;
        if (s.alone && !s.floating && s.pinned == kNone && !s.dashWait && s.glueTo < 0 && !TileAnchored(i) && s.drag == Drag::None &&
            ScreenPose(s, &p))
            out.push_back(SnapPanelAt(i, s, p));
    }
    for (const auto &p : PutAwayPanels(joins)) out.push_back(p);
    return out;
}

bool TakeJoin(int i, const edgesnap::Join &j) {
    const auto it = g_screens.find(i);
    if (it == g_screens.end()) return SetParkedJoin(i, j);
    it->second.join = j.on() ? j : edgesnap::Join{};
    return true;
}

// The remote panels put away while hidden (ft_hostmonitors.put_away: their streams stopped, so ft-screens
// keeps only where they were, ParkedHidden), as a joined row's ghosts, their joins added to *joins: only those
// still their PC's display panels (one removed since is no ghost: Sol, #23 round 2).
std::vector<edgesnap::Panel<Mat>> PutAwayPanels(std::map<int, edgesnap::Join> *joins) {
    std::map<int, edgesnap::Join> all;
    std::vector<edgesnap::Panel<Mat>> out;
    for (const auto &p : ParkedHidden(&all))
        if (g_centres.Has(p.id)) {
            out.push_back(p);
            const auto j = all.find(p.id);
            if (joins && j != all.end()) (*joins)[p.id] = j->second;
        }
    return out;
}

void TellCentre(const std::string &host, int centre, const std::vector<int> &members) {
    if (!g_centres.Tell(host, centre, members)) return;
    if (centre >= 0) std::printf("%s: screen %d its centre panel (its primary monitor's)\n", host.c_str(), centre + 1);
    else if (centre == -1) std::printf("%s: no primary monitor's panel here: its panels go by Screen 1\n", host.c_str());
    else std::printf("%s: its display panels told, its centre panel not asked\n", host.c_str());
    std::fflush(stdout);
}

// A PC's display panel's stream gone live (remote.c): its PC's centre panel asked again if no one has said
// it yet (the PC asleep when its layout went: Sol, #50 round 1).
void CentreLive(int index) {
    if (g_centres.Known(index)) return;
    RunLayout(std::vector<std::string>{"remote", "pc-centre", std::to_string(index + 1)});
}

void JudgeLater(const std::map<int, edgesnap::Join> &deferred) {
    for (const auto &[i, j] : deferred) g_deferred[i] = j;
}

// A panel shown again: the joins left to judge with it, judged now by the drop's rule (Holds), the ones
// that don't hold broken and told to ft-layout once (Sol, #21 round 2).
void JudgeDeferred() {
    double eye[3];
    if (g_deferred.empty() || !HeadPoint(eye)) return;   // (no head pose: judged once there is one, as edgesnap::Holds needs it)
    const std::vector<int> broken = joinslide::Judge(FreePanels(-1), JoinsNow(), g_deferred, eye);
    bool desktop = false;
    for (int i : broken) {
        Screen &s = g_screens.at(i);
        s.join = {};
        desktop = desktop || s.Desktop();
        if (!s.Desktop()) ArrangeAfterMove(s);   // (a PC's display panel: its PC's KDE layout follows the join, #19)
        std::printf("screen %d: shown again off where its join was: not joined\n", i + 1);
    }
    if (broken.empty()) return;
    std::fflush(stdout), KeepJoins(broken);
    // the arrangement after the swap or the slide may have run while this panel was hidden: KDE follows the
    // broken join now, not at the next move (Sol, #21 round 3)
    if (desktop) ArrangeDesktopSoon();
}

}  // namespace ftvr
