// The parked record `park N X Y Z YAW PITCH ROLL METRES HEIGHT CURVE [keep]` leaves for a PC monitor's
// panel hidden with its monitor put away (#23): the place ft-layout gives, or with keep and a record there
// already (this run's), that one's place. Either way the record is a hidden panel's ghost: hidden on its
// own, not pinned, not waiting for the dashboard, whatever flags the old record had (Sol, #23 round 3: a
// panel disconnected while shown and pinned, then hidden, kept those and was no ghost). Header only, so its
// test runs anywhere (screens/tests/parkkeep-test.cpp); vr.cpp's ParkHidden uses it.
#pragma once

namespace parkkeep {

// P has members alone, pinned, dashWait and dashHasRel; `none` is pinned's "not pinned".
template <class P, class Pin>
P Parked(const P *had, const P &given, bool keep, Pin none) {
    if (!keep || !had) return given;
    P out = *had;
    out.alone = true, out.pinned = none, out.dashWait = false, out.dashHasRel = false;
    return out;
}

}  // namespace parkkeep
