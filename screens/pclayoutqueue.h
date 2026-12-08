// The sends of a PC's KDE layout ft-screens asks for (`ft-layout remote pc-layout N...`, #19), each for the
// PCs of the panels it names: one of a PC's display panels landing after a move, and one's stream going live
// (a PC monitor's, display:ID or a virtual monitor: its PC awake now, its outputs at their live sizes). The
// live one covers a PC that slept through the headset-on sends and whose stream came up on a retry, and a
// stream back at another resolution, neither of which any other send follows. Panels asked for close
// together go in one send: a move's half a second after the last, a live one's a second (the panels of a PC
// waking connect together). Header only, no OpenVR, so its test runs anywhere
// (screens/tests/pclayoutqueue-test.cpp).
#pragma once

#include <algorithm>
#include <set>
#include <vector>

namespace pclayoutqueue {

constexpr long kMoveTicks = 45;   // about half a second at ft-screens' 90 Hz
constexpr long kLiveTicks = 90;   // about a second

class Queue {
public:
    // Panel `screen` (its screen number) landed after a move at `tick`.
    void Moved(int screen, long tick) {
        panels_.insert(screen);
        at_ = tick + kMoveTicks;
    }
    // Panel `screen`'s stream went live at `tick`: never sooner than a move already waiting would go.
    void Live(int screen, long tick) {
        panels_.insert(screen);
        at_ = std::max(at_, tick + kLiveTicks);
    }
    // The panels whose PCs get their layout now (in order, each once), or none yet.
    std::vector<int> Due(long tick) {
        if (at_ < 0 || tick < at_) return {};
        at_ = -1;
        std::vector<int> out(panels_.begin(), panels_.end());
        panels_.clear();
        return out;
    }

private:
    long at_ = -1;   // the tick it goes at, -1: nothing waits
    std::set<int> panels_;
};

}  // namespace pclayoutqueue
