// A panel shown again before it has a picture (screens/slidewait.h, Sol #23 S1): a PC monitor's panel whose
// stream starts again comes back with no picture, so its row opens out once it's up, not before; hidden
// again, or gone, it's forgotten.
#include "../slidewait.h"

#include <cstdio>
#include <map>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

int main() {
    using slidewait::State;
    slidewait::Waiting w;
    std::map<int, State> now = {{101, State::Waiting}, {102, State::Waiting}};
    const auto state = [&](int id) { return now.count(id) ? now[id] : State::Gone; };
    w.Want(101), w.Want(102);
    check("no picture yet: nothing slides", w.Due(state).empty() && w.Waits(101));
    now[101] = State::Ready;
    check("its picture's up: it slides, once", w.Due(state) == std::vector<int>{101} && w.Due(state).empty() && !w.Waits(101));
    now.erase(102);
    check("gone meanwhile (stopped again): forgotten", w.Due(state).empty() && !w.Waits(102));
    w.Want(103), w.Forget(103);
    check("hidden again before its picture: forgotten", !w.Waits(103));
    std::printf("%s\n", failed ? "FAILED" : "all passed");
    return failed != 0;
}
