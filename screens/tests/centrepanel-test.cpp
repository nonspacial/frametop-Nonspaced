// Each panel's centre panel (screens/centrepanel.h, #50): Screen 1 unless ft-layout has said the panel is
// one of a PC's display panels, then that PC's primary monitor's panel; a PC's panels replaced whole by
// each word, its centre kept through a word that couldn't ask the PC and through its panels being made
// again; and the order a swap or a resize's slide goes by.
#include "../centrepanel.h"

#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <utility>
#include <vector>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

using centrepanel::kKeep;
using centrepanel::Table;

// A hidden centre panel's stand-in (#23): the panel joined to it nearest its centre point, as the KDE layout
// makes that one primary while it's hidden; through hidden panels too; none joined, none.
static void standIn() {
    using P = std::array<double, 3>;
    using centrepanel::Link;
    const double at[3] = {0, 1.6, -2};   // the hidden centre panel C's centre point (0)
    // L (1) left of C, 1.3 m off; A (2) right of it, 1.4 m off; D (3) right of A; E (4) right at C's centre
    // point, not joined
    const std::vector<Link> links = {{1, 0}, {2, 0}, {3, 2}};
    std::map<int, P> room = {{1, {-1.3, 1.6, -2}}, {2, {1.4, 1.6, -2}}, {3, {2.6, 1.6, -2}}, {4, {0, 1.6, -2.05}}};
    check("the centre panel hidden: the joined panel nearest its centre point stands in", centrepanel::StandIn(0, links, room, at) == 1);
    check("...not a nearer one that isn't joined", centrepanel::StandIn(0, {{3, 2}}, room, at) == -1);
    room.erase(1);
    check("...L hidden too: A", centrepanel::StandIn(0, links, room, at) == 2);
    room.erase(2);
    check("...A hidden as well: D, joined through it", centrepanel::StandIn(0, links, room, at) == 3);
    // U (7) joined above C, its middle nearer C's than L's is: still L, of C's own row (#23: the
    // KDE layout's stand-in is of the centre row, so it doesn't turn the row above into the centre row)
    const std::map<int, P> withUp = {{1, {-1.3, 1.6, -2}}, {2, {1.4, 1.6, -2}}, {7, {0, 2.4, -2}}};
    check("of its own row first: L, not U above it", centrepanel::StandIn(0, {{1, 0}, {2, 0}, {7, 0, false}}, withUp, at) == 1);
    check("...none in its row: U", centrepanel::StandIn(0, {{7, 0, false}}, withUp, at) == 7);
    // Unequal heights (layout/tests/test_kde_layout.py's test_the_stand_in_is_by_centre_to_centre_distance_as_in_vr,
    // the eye at 0,1.2,0 and the panels 2 m off): L (8) tall, 44 degrees left and 0.45 m lower; R (9) short,
    // 45 degrees right, level. Centre to centre, R is nearer: the KDE layout picks R too.
    const double c0[3] = {0, 1.2, -2};
    const double l44 = 44 * 3.14159265358979 / 180, r45 = 45 * 3.14159265358979 / 180;
    const std::map<int, P> heights = {{8, {-2 * std::sin(l44), 1.2 - 0.45, -2 * std::cos(l44)}}, {9, {2 * std::sin(r45), 1.2, -2 * std::cos(r45)}}};
    check("unequal heights: the nearer centre to centre, as the KDE layout", centrepanel::StandIn(0, {{8, 0}, {0, 9}}, heights, c0) == 9);
    const std::map<int, P> tie = {{5, {1, 1.6, -2}}, {6, {-1, 1.6, -2}}};
    check("as near: the lower id", centrepanel::StandIn(0, {{6, 0}, {0, 5}}, tie, at) == 5);
    Table t;
    t.Tell("a", 101, {100, 101});
    check("a PC's panels are its own: Has", t.Has(100) && !t.Has(0));
    t.Tell("a", 101, {101});
    check("...one removed isn't any more", !t.Has(100) && t.Has(101));
}

int main() {
    standIn();
    // ft-screens' indices: Screen 1 is 0, a desktop screen 1; PC A's display panels 100 (DP-2), 101
    // (HDMI-A-1, the primary) and 102 (a virtual monitor); PC B's 110 and 111 (its primary).
    Table t;
    check("told nothing: every panel goes by Screen 1, none known", t.Of(0) == 0 && t.Of(101) == 0 && !t.Known(101));
    check("told: a change", t.Tell("a", 101, {100, 101, 102}));
    check("...told the same again: none", !t.Tell("a", 101, {100, 101, 102}));
    check("a PC's display panels go by its primary monitor's panel", t.Of(100) == 101 && t.Of(101) == 101 && t.Of(102) == 101 &&
                                                                          t.Known(100));
    check("...the Frame's desktop still by Screen 1", t.Of(0) == 0 && t.Of(1) == 0);
    t.Tell("b", 111, {110, 111});
    check("two PCs, each by its own", t.Of(102) == 101 && t.Of(110) == 111);

    const std::set<int> room = {0, 1, 100, 101, 102, 110, 111};
    const auto in = [&](int id) { return room.count(id) > 0; };
    const centrepanel::Centres pcOrder = t.For(102, in);
    check("a PC's panel: its PC's centre first, then Screen 1, then the other PC's",
          pcOrder.own == 101 && pcOrder.others == std::vector<int>({0, 111}));
    const centrepanel::Centres deskOrder = t.For(1, in);
    check("a desktop screen: Screen 1 first, then each PC's once", deskOrder.own == 0 && deskOrder.others == std::vector<int>({101, 111}));

    // A route change stops the primary's panel and makes it again at its number;
    // nothing but ft-layout's next word changes a PC's centre, so its panels still go by it after
    const centrepanel::Centres stopped = t.For(102, [&](int id) { return id != 101 && in(id); });
    check("its centre panel stopped: none of its own meanwhile, the rest still", stopped.own == -1 &&
                                                                                    stopped.others == std::vector<int>({0, 111}));
    check("...made again at its number: its PC's panels go by it again, untold", t.For(102, in).own == 101 && t.Of(100) == 101);

    // A word replaces the PC's panels: one left out (a display panel set to another app) goes by
    // Screen 1, and isn't the PC's any more
    check("a panel left out of its PC's word: changed", t.Tell("a", 101, {100, 101}));
    check("...it goes by Screen 1, unknown", t.Of(102) == 0 && !t.Known(102));
    check("...the rest as they were, the other PC untouched", t.Of(100) == 101 && t.Of(110) == 111);
    t.Tell("a", 101, {});
    check("no panels left: none of the PC's", t.Of(100) == 0 && t.Of(101) == 0 && t.For(1, in).others == std::vector<int>({111}));

    // A word that couldn't ask the PC (asleep) keeps the centre it had, or leaves it unknown
    Table u;
    u.Tell("a", kKeep, {100, 101, 102});
    check("the PC not answering, never told its centre: its panels by Screen 1, unknown (asked when one goes live)",
          u.Of(100) == 0 && !u.Known(100) && !u.Known(102));
    u.Tell("a", 101, {100, 101, 102});
    u.Tell("a", kKeep, {100, 101, 102});
    check("...told before, its panels the same: kept", u.Of(100) == 101 && u.Known(100));
    u.Tell("a", kKeep, {100, 101});
    check("...its panels changed unasked: the panel left out dropped, the centre unknown (asked again)",
          u.Of(102) == 0 && !u.Known(102) && !u.Known(100) && u.Of(100) == 0);
    u.Tell("a", -1, {100, 101});
    check("its primary with no panel here: Screen 1, known", u.Of(100) == 0 && u.Known(100));

    // The PC asleep, its primary's panel set to another app: `keep` leaves it out, and
    // the centre with it: unknown, so the PC's next stream going live asks again
    Table v;
    v.Tell("a", 101, {100, 101, 102});
    check("the centre panel left out with keep: changed", v.Tell("a", kKeep, {100, 102}));
    check("...its centre unknown, Screen 1 meanwhile", !v.Known(100) && !v.Known(102) && v.Of(100) == 0 && v.Of(101) == 0);
    check("...not anyone's centre", v.For(1, [](int) { return true; }).others.empty());
    v.Tell("a", 101, {100, 101, 102});
    v.Tell("b", 111, {111, 101});
    check("the centre panel taken by another PC's word: the old PC's centre unknown", !v.Known(100) && v.Of(100) == 0 && v.Of(101) == 111);

    // The primary's panel gone (none), the rest disconnected, then all connected again
    // with the PC asleep: the `none` it had isn't kept, so the streams going live ask the PC again
    Table w;
    w.Tell("a", 101, {100, 101});
    w.Tell("a", -1, {100});        // the primary's panel disconnected: no primary monitor's panel here
    w.Tell("a", kKeep, {});        // the rest disconnected
    w.Tell("a", kKeep, {100, 101});   // all back, the PC asleep
    check("...all back unasked: the PC's centre unknown, not Screen 1's none", !w.Known(100) && !w.Known(101));
    w.Tell("a", 101, {100, 101});
    check("...the PC asked again when one goes live: its primary's panel", w.Of(100) == 101 && w.Known(100));

    t.Tell("b", 111, {111, 102});
    t.Tell("a", 101, {100, 101});
    check("a panel another PC's word took isn't dropped by its old PC's", t.Of(102) == 111);

    // ft-screens' `centre` word, its screen numbers made indices
    int c = 0;
    std::vector<int> ms;
    check("centre a 102 101 102 103: index 101, its panels 100 to 102", centrepanel::FromWord(102, "101 102 103", &c, &ms) && c == 101 &&
                                                                            ms == std::vector<int>({100, 101, 102}));
    check("centre a none 111 112: Screen 1 (-1)", centrepanel::FromWord(0, "111 112", &c, &ms) && c == -1 && ms == std::vector<int>({110, 111}));
    check("centre a keep 101: kept", centrepanel::FromWord(kKeep, "101", &c, &ms) && c == kKeep && ms == std::vector<int>({100}));
    check("centre a keep: no panels", centrepanel::FromWord(kKeep, "", &c, &ms) && c == kKeep && ms.empty());
    check("a centre panel not among its PC's panels: refused", !centrepanel::FromWord(105, "101 102", &c, &ms) &&
                                                                   !centrepanel::FromWord(105, "", &c, &ms));
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
