// `park N ... [keep]` (screens/parkkeep.h, #23): the parked record a hidden PC monitor's panel gets. With
// keep, a place ft-screens has this run stays, but the record is always a hidden panel's ghost (Sol, #23
// round 3: one disconnected while shown, then hidden, kept its old shown flags and was no ghost).
#include "../parkkeep.h"

#include <cstdio>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct Rec {   // as vr.cpp's Parked: a place, and the flags that make one a ghost or not
    int pose = 0;
    double metres = 0;
    bool alone = false;
    int pinned = -1;     // -1: none
    bool dashWait = false, dashHasRel = false;
};

int main() {
    const Rec given{2, 1.5, true, -1, false, false};
    check("no keep: the place given", parkkeep::Parked<Rec>(nullptr, given, false, -1).pose == 2);
    const Rec shown{1, 1.2, false, 7, true, true};   // parked when its shown, pinned panel was disconnected
    const Rec r = parkkeep::Parked(&shown, given, true, -1);
    check("keep: the place it had", r.pose == 1 && r.metres == 1.2);
    check("...a hidden panel's ghost whatever its old flags", r.alone && r.pinned == -1 && !r.dashWait && !r.dashHasRel);
    check("keep with none there: the place given", parkkeep::Parked<Rec>(nullptr, given, true, -1).pose == 2);
    check("no keep over one there: the place given", parkkeep::Parked(&shown, given, false, -1).pose == 2);
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
