// Whether ft-stream tells the host "Disconnect Monitor" as it exits (#15). To Frametop's Vibepollo that
// says this client's panel went on purpose: it releases the client's monitor and, for its last client,
// puts the PC's desk layout back now instead of after a lost stream's 15 s grace. So it's said only when
// the panel goes, never when the stream starts over: a resize or new settings ("quit") or a move to a
// direct address (a reroute) relaunches at once, and the new launch reclaims the monitor the PC kept.
// Header-only, no sockets here.
#pragma once

#include <string>

namespace ftstream::hostrelease {

// ft-screens' last word to the stream: none, "quit" (it starts over), "quit end" (its panel goes: the
// headset off, disconnected, put away, removed, the desktop stopping).
enum class Quit { kNone, kRestart, kEnd };

inline Quit QuitWord(const std::string &msg) {
    return msg == "quit end" ? Quit::kEnd : msg == "quit" ? Quit::kRestart : Quit::kNone;
}

// A later word over an earlier one, "quit end" over "quit" (both can be queued before the exit reads them).
inline Quit Later(Quit was, Quit now) {
    return now == Quit::kNone || (was == Quit::kEnd && now == Quit::kRestart) ? was : now;
}

struct Exit {
    bool remoteMonitor = false;  // a virtual monitor's stream (Remote Monitor)
    bool display = false;        // one of the host's own monitors (display:ID)
    Quit quit = Quit::kNone;
    bool viewerGone = false;     // ft-screens closed its end without a word: nothing starts this again
    bool hostEnded = false;      // the host ended the stream (ft-screens starts it again)
    bool rerouted = false;       // ended itself to start again through a direct address
};

inline bool SaysDisconnect(const Exit &e) {
    if (e.rerouted || e.quit == Quit::kRestart) return false;
    // A Remote Monitor: its panel going, or ft-screens gone (its final exit). Lost, or ended by the host,
    // it's started again, and the PC keeps its monitor through the grace for that.
    if (e.remoteMonitor) return e.quit == Quit::kEnd || (e.quit == Quit::kNone && e.viewerGone);
    // A real monitor's panel stopped on purpose (the host ended it: it knows already).
    if (e.display) return e.quit == Quit::kEnd && !e.hostEnded;
    return false;
}

}  // namespace ftstream::hostrelease
