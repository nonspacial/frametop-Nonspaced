// When ft-stream's exit tells the host "Disconnect Monitor" (stream/hostrelease.h): only when the panel
// goes, never for a stream that starts over (#15, council round 4).
#include "hostrelease.h"

#include <cstdio>

using namespace ftstream::hostrelease;

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static Exit monitor(Quit q) {
    Exit e;
    e.remoteMonitor = true;
    e.quit = q;
    return e;
}

int main() {
    check("a virtual monitor's panel going: told", SaysDisconnect(monitor(Quit::kEnd)));
    check("a virtual monitor's stream starting over (a resize, new settings): not told", !SaysDisconnect(monitor(Quit::kRestart)));
    Exit reroute = monitor(Quit::kNone);
    reroute.rerouted = true;
    check("...nor one moving to a direct address", !SaysDisconnect(reroute));
    reroute.viewerGone = true;
    check("...even once ft-screens has let go of it", !SaysDisconnect(reroute));
    Exit lost = monitor(Quit::kNone);
    check("lost, ft-screens still there: not told (it starts it again)", !SaysDisconnect(lost));
    lost.hostEnded = true;
    check("ended by the host: not told", !SaysDisconnect(lost));
    Exit gone = monitor(Quit::kNone);
    gone.viewerGone = true;
    check("ft-screens gone without a word (its final exit): told", SaysDisconnect(gone));
    Exit restart_gone = monitor(Quit::kRestart);
    restart_gone.viewerGone = true;
    check("\"quit\", then its socket closed: a restart, not told", !SaysDisconnect(restart_gone));

    Exit display;
    display.display = true;
    display.quit = Quit::kEnd;
    check("a real monitor's panel going: told", SaysDisconnect(display));
    display.hostEnded = true;
    check("...not when the host ended it", !SaysDisconnect(display));
    display.hostEnded = false;
    display.quit = Quit::kRestart;
    check("a real monitor's stream starting over: not told", !SaysDisconnect(display));
    display.quit = Quit::kNone;
    display.viewerGone = true;
    check("a real monitor's, ft-screens gone: not told (the grace)", !SaysDisconnect(display));
    Exit other;
    other.quit = Quit::kEnd;
    check("an app's stream: never told", !SaysDisconnect(other));

    check("words", QuitWord("quit end") == Quit::kEnd && QuitWord("quit") == Quit::kRestart && QuitWord("quitx") == Quit::kNone);
    check("\"quit end\" over \"quit\", either order", Later(Quit::kRestart, Quit::kEnd) == Quit::kEnd && Later(Quit::kEnd, Quit::kRestart) == Quit::kEnd &&
                                                        Later(Quit::kEnd, Quit::kNone) == Quit::kEnd && Later(Quit::kNone, Quit::kRestart) == Quit::kRestart);
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
