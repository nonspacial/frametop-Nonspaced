// Each panel's centre panel (GLOSSARY.md: centre panel): the panel its layout is centred on, which a joined
// group's re-placing goes out from (a swap, a resize's slide: joinslide.h). A PC's display panel's is the
// panel of that PC's primary monitor, as ft-layout tells it once the PC has said which monitor is primary
// (`centre`, ft_pclayout.centre_panel, #50); every other panel's (the Frame's desktop screens, a floating
// window, a PC's window panel, the panels of a PC with no primary monitor's panel here) is Screen 1.
// Header only, no OpenVR, so its test runs anywhere (screens/tests/centrepanel-test.cpp).
#pragma once

#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

namespace centrepanel {

constexpr int kScreen1 = 0;   // Screen 1's index: the Frame's desktop's centre panel, and the default

// The centre panels a re-placing from one panel goes by (joinslide.h's Outward): `own`, that panel's (-1:
// none, or not in the room), then `others`, the other layouts' in the room, each once. A joined group's
// root is the first of them it holds. One id converts to it: one layout's centre panel alone.
struct Centres {
    int own = -1;
    std::vector<int> others;
    Centres(int id = -1) : own(id) {}   // (implicit)
    Centres(int id, std::vector<int> rest) : own(id), others(std::move(rest)) {}
    // id's place in the order (-1: not a centre panel)
    int Rank(int id) const {
        if (id < 0) return -1;
        if (id == own) return 0;
        for (size_t k = 0; k < others.size(); ++k)
            if (others[k] == id) return int(k) + 1;
        return -1;
    }
};

class Table {
public:
    // A PC's display panels `members` (ft-screens' indices) are centred on `centre`, one of them (-1: the
    // PC has no primary monitor's panel here, so Screen 1). True: that changed any panel's.
    bool Tell(int centre, const std::vector<int> &members) {
        bool changed = false;
        for (int m : members) {
            const auto it = of_.find(m);
            const int was = it == of_.end() ? -1 : it->second;
            if (was == centre) continue;
            changed = true;
            if (centre >= 0) of_[m] = centre;
            else of_.erase(m);
        }
        return changed;
    }
    // Panel `index` gone: neither a PC's panel nor anyone's centre now, so a panel made again at that index
    // (another PC's, say) inherits nothing; the panels it was the centre of go by Screen 1 until ft-layout
    // tells them again.
    void Forget(int index) {
        of_.erase(index);
        for (auto it = of_.begin(); it != of_.end();) it = it->second == index ? of_.erase(it) : std::next(it);
    }
    // Panel `index`'s centre panel.
    int Of(int index) const {
        const auto it = of_.find(index);
        return it == of_.end() ? kScreen1 : it->second;
    }
    // What a re-placing from panel `index` goes by, of the panels `in(id)` says are in the room: its own
    // centre panel, then Screen 1 and every PC's (a group that holds its own goes from it; one joined across
    // two layouts without it, from the other's).
    template <class In>
    Centres For(int index, In in) const {
        Centres out;
        const int own = Of(index);
        if (in(own)) out.own = own;
        const auto add = [&](int c) {
            if (c == own || !in(c)) return;
            for (int o : out.others)
                if (o == c) return;
            out.others.push_back(c);
        };
        add(kScreen1);
        for (const auto &[m, c] : of_) add(c);
        return out;
    }

private:
    std::map<int, int> of_;   // a PC's display panel -> its PC's centre panel
};

// ft-screens' `centre C M...` (vrcmd.h checked M are screen numbers from 1): C (0: none) and M as indices,
// in *centre (-1: Screen 1) and *members. False: the centre panel isn't one of its PC's panels.
inline bool FromWord(int c, const char *numbers, int *centre, std::vector<int> *members) {
    members->clear();
    for (const char *q = numbers;;) {
        char *end = nullptr;
        const long m = std::strtol(q, &end, 10);
        if (end == q) break;
        members->push_back(int(m) - 1), q = end;
    }
    *centre = c > 0 ? c - 1 : -1;
    if (*centre < 0) return !members->empty();
    for (int m : *members)
        if (m == *centre) return true;
    return false;
}

}  // namespace centrepanel
