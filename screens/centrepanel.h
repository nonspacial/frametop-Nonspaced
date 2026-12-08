// Each panel's centre panel (GLOSSARY.md: centre panel): the panel its layout is centred on, which a joined
// group's re-placing goes out from (a swap, a resize's slide: joinslide.h). A PC's display panel's is the
// panel of that PC's primary monitor, as ft-layout tells it once the PC has said which monitor is primary
// (`centre`, ft_pclayout.centre_panel, #50); every other panel's (the Frame's desktop screens, a floating
// window, a PC's window or app panel, the panels of a PC with no primary monitor's panel here) is Screen 1.
//   Each word names its PC and replaces that PC's panels whole: one left out (set to another app, removed)
// isn't the PC's any more, and a centre panel that isn't leaves its PC's centre unknown. A word that
// couldn't ask the PC (asleep) keeps the centre it had while its panels are the same, else leaves it
// unknown, and an unknown one is told again when one of its panels goes live (its PC's layout sent then,
// pclayoutqueue.h, tells it). Nothing else changes them: a panel stopped and made again at its number (a route change,
// new settings) is still its PC's, with the same centre (#50).
// Header only, no OpenVR, so its test runs anywhere (screens/tests/centrepanel-test.cpp).
#pragma once

#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace centrepanel {

constexpr int kScreen1 = 0;   // Screen 1's index: the Frame's desktop's centre panel, and the default
constexpr int kKeep = -2;     // a word's centre when ft-layout couldn't ask the PC: as it was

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
    // PC `host`'s display panels are `members` (ft-screens' indices), replacing those it had (but one another
    // PC has taken since), centred on `centre`, one of them (-1: no primary monitor's panel here, so Screen
    // 1; kKeep: the centre it had, unknown if never told, or if its panels changed: a centre, none
    // included, holds only for the panels the PC was asked with). True: that changed any panel's.
    bool Tell(const std::string &host, int centre, const std::vector<int> &members) {
        bool mine = false;   // this PC's panels changed
        for (auto it = pc_.begin(); it != pc_.end();) {
            const bool keep = it->second != host || Has(members, it->first);
            mine = mine || !keep;
            it = keep ? std::next(it) : pc_.erase(it);
        }
        for (int m : members) {
            auto [it, made] = pc_.insert({m, host});
            mine = mine || made || it->second != host;
            it->second = host;
        }
        bool changed = mine;
        // its panels changed with the PC not asked (asleep): the centre it had may not hold (its primary's
        // panel back after a `none`, say), so unknown: asked again when one goes live (#50)
        if (centre == kKeep && mine) centre_.erase(host);
        if (centre != kKeep) {
            const auto c = centre_.find(host);
            changed = changed || c == centre_.end() || c->second != centre;
            centre_[host] = centre;
        }
        // a centre panel no longer its PC's (left out with keep: set to another app while the PC slept; or
        // another PC's now): that PC's centre unknown, asked again when one of its panels goes live
        // (#50)
        for (auto it = centre_.begin(); it != centre_.end();) {
            const auto p = it->second >= 0 ? pc_.find(it->second) : pc_.end();
            const bool gone = it->second >= 0 && (p == pc_.end() || p->second != it->first);
            changed = changed || gone;
            it = gone ? centre_.erase(it) : std::next(it);
        }
        return changed;
    }
    // Panel `index`'s centre panel.
    int Of(int index) const {
        const int c = PcCentre(index);
        return c >= 0 ? c : kScreen1;
    }
    // Whether panel `index` is one of a PC's display panels, as ft-layout last told it (Tell): a panel removed
    // or set to another app since isn't.
    bool Has(int index) const { return pc_.count(index) > 0; }
    // Whether panel `index` is a PC's display panel whose centre that PC has said (false: Screen 1, unasked).
    bool Known(int index) const {
        const auto p = pc_.find(index);
        return p != pc_.end() && centre_.count(p->second);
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
            if (c < 0 || c == own || !in(c) || Has(out.others, c)) return;
            out.others.push_back(c);
        };
        add(kScreen1);
        for (const auto &[m, host] : pc_) add(PcCentre(m));
        return out;
    }

private:
    static bool Has(const std::vector<int> &v, int x) {
        for (int y : v)
            if (y == x) return true;
        return false;
    }
    // index's PC's centre panel (-1: not a PC's panel, its centre unknown, or none here)
    int PcCentre(int index) const {
        const auto p = pc_.find(index);
        if (p == pc_.end()) return -1;
        const auto c = centre_.find(p->second);
        return c == centre_.end() ? -1 : c->second;
    }
    std::map<int, std::string> pc_;        // a PC's display panel -> its PC
    std::map<std::string, int> centre_;    // a PC -> its centre panel (-1: Screen 1)
};

// One join for StandIn: its two panels, and whether it's side by side (not above or below).
struct Link {
    int a = -1, b = -1;
    bool beside = true;
};

// The panels joined to panel `c` through `links` (either way round; only those side by side with
// `besideOnly`), through others too: c itself first.
inline std::vector<int> Reached(int c, const std::vector<Link> &links, bool besideOnly) {
    std::vector<int> reached = {c};
    for (size_t k = 0; k < reached.size(); ++k)
        for (const Link &l : links) {
            if (besideOnly && !l.beside) continue;
            const int other = l.a == reached[k] ? l.b : l.b == reached[k] ? l.a : -1;
            bool seen = other < 0;
            for (int r : reached) seen = seen || r == other;
            if (!seen) reached.push_back(other);
        }
    return reached;
}

// The panel standing in for centre panel `c` while it's hidden on its own (#23, as decided on #5 point 9: the
// joined panel nearest the centre point becomes the centre, as the KDE layout makes it primary, until the
// centre panel is shown again): of the panels in `room` (id -> its centre; the caller gives c's own layout's)
// joined to c through `links` (through hidden panels too), the one nearest c's centre point `at` (the
// distance between their centres in the room: kde_layout.py's arrange measures the same, so both pick the
// same one whatever their heights), then the lower id; of its own row first (joined side by side), as the
// KDE layout takes it, then through any join. -1: none joined in the room.
inline int StandIn(int c, const std::vector<Link> &links, const std::map<int, std::array<double, 3>> &room, const double at[3]) {
    for (const bool besideOnly : {true, false}) {
        int best = -1;
        double bestD = 0;
        for (int id : Reached(c, links, besideOnly)) {
            const auto p = room.find(id);
            if (id == c || p == room.end()) continue;
            const double d = std::hypot(p->second[0] - at[0], p->second[1] - at[1], p->second[2] - at[2]);
            if (best < 0 || d < bestD - 1e-9 || (d <= bestD + 1e-9 && id < best)) best = id, bestD = d;
        }
        if (best >= 0) return best;
    }
    return -1;
}

// ft-screens' `centre HOST C M...` (vrcmd.h checked M are screen numbers from 1): C (0: none, kKeep: keep)
// and M as indices, in *centre (-1: Screen 1, kKeep) and *members. False: the centre panel isn't one of its
// PC's panels.
inline bool FromWord(int c, const char *numbers, int *centre, std::vector<int> *members) {
    members->clear();
    for (const char *q = numbers;;) {
        char *end = nullptr;
        const long m = std::strtol(q, &end, 10);
        if (end == q) break;
        members->push_back(int(m) - 1), q = end;
    }
    *centre = c == kKeep ? kKeep : c > 0 ? c - 1 : -1;
    if (*centre < 0) return true;
    for (int m : *members)
        if (m == *centre) return true;
    return false;
}

}  // namespace centrepanel
