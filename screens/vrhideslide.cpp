// Hiding a joined panel closes its row up, and showing it again opens the row back out (#23, as decided on
// #5 point 9; joinslide.h's HideSlide has the rule). `conceal N slide` and `reveal N slide`, the user's own
// hide and show (ft-layout hide and show, Frametop Settings), run it once the panel is hidden or shown
// (vrcommand.cpp); a profile's or desktopless mode's conceal and reveal slide nothing, as they place the
// panels themselves. A panel shown before its picture is up (a PC monitor's, its stream queued again)
// opens its row once it is (slidewait.h, UpdateHiddenSlides: Sol, #23 S1).
//   Every panel hidden on its own is a ghost of no width where it was last shown: the panels past it slide
// in toward the centre panel (CentrePanelsFor, vrjoins.cpp: a PC's display panel's is its PC's primary
// monitor's panel, else Screen 1), and the centre panel hidden, both sides close in by half its width, its
// centre point staying. Rows above and below ride along where their row has room. A panel standing on the
// hidden one stays where it is, its join kept for when it's back. Nothing moves the hidden panel itself, so
// shown again it comes back where it was and its row opens back out round it. A PC monitor's panel put away
// while it's hidden (its stream stopped, ft_hostmonitors.put_away) is a ghost where ft-screens parked it.
//   ft-layout hears the changed joins once (KeepJoins), and the KDE layout follows at once, whether or not
// anything slid: the Frame's desktop (ArrangeDesktopSoon), or the PC of a display panel (ArrangeAfterMove:
// `ft-layout remote pc-layout`), which turns that panel's monitor off or on (ft_pclayout).

#include "vrpanel.h"
#include "joinslide.h"
#include "slidewait.h"

#include <cstdio>
#include <map>
#include <vector>

namespace ftvr {

using SnapPanel = edgesnap::Panel<Mat>;

namespace {
// Panels shown again before their picture was up (a PC monitor's, its stream queued again): their rows
// open out once it is (UpdateHiddenSlides, Sol #23 S1).
slidewait::Waiting g_waiting;
bool Up(const Screen &s) { return s.visible && s.drag == Drag::None; }
}  // namespace

void SlideHidden(int index, bool shown) {
    g_waiting.Forget(index);
    const auto it = g_screens.find(index);
    if (it == g_screens.end()) return;
    Screen &x = it->second;
    if (shown && !x.alone && !Up(x) && !x.shown) {   // (no picture yet: when it's up, Sol #23 S1)
        g_waiting.Want(index);
        std::printf("screen %d: shown again, its row opens out once its picture is up\n", index + 1);
        std::fflush(stdout);
        return;
    }
    bool desktop = x.Desktop();
    double eye[3], centreAt[3];
    if (HeadPoint(eye)) {
        const centrepanel::Centres centres = CentrePanelsFor(index, eye, centreAt, false);   // (a hidden centre panel itself)
        std::map<int, edgesnap::Join> joins = JoinsNow();
        const std::vector<SnapPanel> hidden = GhostPanels(&joins);   // (with any PC monitor's put away)
        const auto r = joinslide::HideSlide(FreePanels(-1), hidden, joins, index, shown, centres, centreAt, eye);
        std::vector<int> changed;
        for (int i : r.changed) {
            const auto j = r.joins.find(i);
            const edgesnap::Join now = j == r.joins.end() ? edgesnap::Join{} : j->second;
            if (!TakeJoin(i, now)) continue;
            if (!now.on()) std::printf("screen %d: not joined (screen %d %s%s)\n", i + 1, index + 1, shown ? "shown" : "hidden",
                                                  joinslide::Has(r.stayed, i) ? ": no room in its row to ride along" : "");
            changed.push_back(i);
        }
        for (const auto &[i, pose] : r.poses) {
            Screen &o = g_screens.at(i);
            SetAbsolute(o, pose);
            PlaceChrome(o);
            if (i != index) std::printf("screen %d: slid %s (screen %d %s)\n", i + 1, shown ? "back out" : "in", index + 1, shown ? "shown" : "hidden");
            desktop = desktop || o.Desktop();
            if (!o.Desktop()) ArrangeAfterMove(o);   // (a PC's display panel: its PC's KDE layout follows, #19)
        }
        for (int i : r.stayed) std::printf("screen %d: stays: no room in its row to ride along\n", i + 1);
        if (!changed.empty()) KeepJoins(changed);   // (ft-layout hears once)
    }
    std::fflush(stdout);
    // KDE follows the panel hidden or shown, slid or not: the Frame's desktop leaves its output out, a PC
    // turns its monitor off (and on again)
    if (!x.Desktop()) ArrangeAfterMove(x);
    if (desktop) ArrangeDesktopSoon();
}

void UpdateHiddenSlides() {
    for (int i : g_waiting.Due([](int id) {
             const auto it = g_screens.find(id);
             if (it == g_screens.end() || it->second.alone) return slidewait::State::Gone;
             return Up(it->second) ? slidewait::State::Ready : slidewait::State::Waiting;
         }))
        SlideHidden(i, true);
}

}  // namespace ftvr
