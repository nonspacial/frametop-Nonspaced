// Each panel's centre panel (screens/centrepanel.h, #50): Screen 1 unless ft-layout has said the panel is
// a PC's, then that PC's primary monitor's panel; forgotten with the panel; and the order a swap or a
// resize's slide goes by.
#include "../centrepanel.h"

#include <cstdio>
#include <set>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

using centrepanel::Table;

int main() {
    // ft-screens' indices: Screen 1 is 0, a desktop screen 1; a PC's display panels 100 (DP-2), 101
    // (HDMI-A-1, the primary) and 102 (a virtual monitor); another PC's 110 and 111 (its primary).
    Table t;
    check("told nothing: every panel goes by Screen 1", t.Of(0) == 0 && t.Of(1) == 0 && t.Of(101) == 0);
    check("told: a change", t.Tell(101, {100, 101, 102}));
    check("...told the same again: none", !t.Tell(101, {100, 101, 102}) && !t.Tell(-1, {5}));
    check("a PC's display panels go by its primary monitor's panel", t.Of(100) == 101 && t.Of(101) == 101 && t.Of(102) == 101);
    check("...the Frame's desktop still by Screen 1", t.Of(0) == 0 && t.Of(1) == 0);
    t.Tell(111, {110, 111});
    check("two PCs, each by its own", t.Of(102) == 101 && t.Of(110) == 111);

    const std::set<int> room = {0, 1, 100, 101, 102, 110, 111};
    const auto in = [&](int id) { return room.count(id) > 0; };
    const centrepanel::Centres pcOrder = t.For(102, in);
    check("a PC's panel: its PC's centre first, then Screen 1, then the other PC's",
          pcOrder.own == 101 && pcOrder.others == std::vector<int>({0, 111}));
    const centrepanel::Centres deskOrder = t.For(1, in);
    check("a desktop screen: Screen 1 first, then each PC's once", deskOrder.own == 0 && deskOrder.others == std::vector<int>({101, 111}));
    const centrepanel::Centres gone = t.For(102, [&](int id) { return id != 101 && in(id); });
    check("its centre panel not in the room: none of its own, the rest still", gone.own == -1 && gone.others == std::vector<int>({0, 111}));

    t.Tell(-1, {110, 111});
    check("a PC with no primary monitor's panel here: back to Screen 1", t.Of(110) == 0 && t.Of(111) == 0 && t.Of(102) == 101);
    t.Tell(100, {100, 101, 102});
    check("its primary changed: told again, the new one", t.Of(101) == 100 && t.Of(102) == 100);

    t.Forget(102);
    check("a panel gone forgets its PC", t.Of(102) == 0 && t.Of(101) == 100);
    t.Forget(100);
    check("the centre panel gone: its PC's panels go by Screen 1 until told again", t.Of(101) == 0 && t.For(101, in).own == 0 &&
                                                                                       t.For(101, in).others.empty());

    // ft-screens' `centre` word, its screen numbers made indices
    int c = 0;
    std::vector<int> ms;
    check("centre 102 101 102 103: index 101, its panels 100 to 102", centrepanel::FromWord(102, "101 102 103", &c, &ms) && c == 101 &&
                                                                          ms == std::vector<int>({100, 101, 102}));
    check("centre none 111 112: Screen 1 (-1)", centrepanel::FromWord(0, "111 112", &c, &ms) && c == -1 && ms == std::vector<int>({110, 111}));
    check("a centre panel not among its PC's panels: refused", !centrepanel::FromWord(105, "101 102", &c, &ms));
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
