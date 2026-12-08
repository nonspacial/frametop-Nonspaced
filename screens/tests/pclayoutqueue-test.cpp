// The sends of a PC's KDE layout ft-screens asks for (screens/pclayoutqueue.h, #19): a move's and a stream
// going live's, panels close together in one send.
#include "../pclayoutqueue.h"

#include <cstdio>
#include <vector>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

using V = std::vector<int>;

int main() {
    using pclayoutqueue::Queue;
    {
        // A PC asleep through the headset-on sends wakes: its two panels' streams come up on a retry, a few
        // frames apart. One send, for both, once the second has been live a moment.
        Queue q;
        q.Live(101, 1000);
        q.Live(102, 1030);
        check("nothing before the second's moment", q.Due(1119).empty());
        check("both in one send", q.Due(1120) == (V {101, 102}));
        check("once", q.Due(5000).empty());
    }
    {
        // A stream back at another resolution, alone: its PC's layout goes with its live size.
        Queue q;
        q.Live(103, 0);
        check("a stream gone live asks for its PC's layout", q.Due(pclayoutqueue::kLiveTicks) == (V {103}));
    }
    {
        // A move still settles in half a second; a stream going live meanwhile joins its send, later.
        Queue q;
        q.Moved(104, 0);
        check("a move: half a second", q.Due(pclayoutqueue::kMoveTicks) == (V {104}));
        q.Moved(104, 100);
        q.Live(101, 110);
        check("not at the move's moment", q.Due(100 + pclayoutqueue::kMoveTicks).empty());
        check("both, at the live one's", q.Due(110 + pclayoutqueue::kLiveTicks) == (V {101, 104}));
        q.Live(101, 300);
        q.Moved(102, 310);
        check("a move after a live one: at the move's, with both", q.Due(310 + pclayoutqueue::kMoveTicks) == (V {101, 102}));
    }
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed != 0;
}
