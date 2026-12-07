// stream/streamkeys.h, offline: the keys a streamed host gets, as Windows virtual-key codes with the
// modifiers held, in order: a held-back Meta and its F24, a touch Alt's F24 guard, a blur that keeps
// the keys a touch modifier holds there, and each modifier bit held while either side's key is; which
// key words are typing's (the shared clipboard's moment) and which a touch's; and KWin Window Stream's
// words for ft-screens' (Forwarded).
//   g++ -std=c++17 -Wall -Wextra -Werror -Istream -o /tmp/streamkeys-test stream/test/streamkeys-test.cpp && /tmp/streamkeys-test
#undef NDEBUG
#include "streamkeys.h"

#include <linux/input-event-codes.h>

#include <cassert>
#include <cstdio>
#include <vector>

using namespace ftstream::streamkeys;

namespace {
// A table like moonlight-embedded's (src/input/keyboard.h): Linux codes up to KEY_COMPOSE only.
short table[KEY_COMPOSE + 1];

struct Sent {
    unsigned vk;
    bool down;
    char mods;
    bool operator==(const Sent &o) const { return vk == o.vk && down == o.down && mods == o.mods; }
};
std::vector<Sent> sent;

Keys make() {
    sent.clear();
    return Keys{[](unsigned vk, bool down, char mods) { sent.push_back({vk, down, mods}); }, table, KEY_COMPOSE + 1};
}
}  // namespace

int main() {
    table[KEY_A] = 0x41, table[KEY_LEFTALT] = 0xA4, table[KEY_LEFTSHIFT] = 0xA0, table[KEY_LEFTMETA] = 0x5B;
    table[KEY_RIGHTSHIFT] = 0xA1, table[KEY_LEFTCTRL] = 0xA2, table[KEY_RIGHTCTRL] = 0xA3, table[KEY_LEFT] = 0x25;
    constexpr unsigned VK_LEFT = 0x25, VK_F13 = 0x7C, VK_F23 = 0x86, VK_F24 = 0x87, VK_ALT = 0xA4, VK_WIN = 0x5B;

    // Past the table's end: F13 to F24, Windows' VK_F13..VK_F24; nothing else.
    assert(Vk(KEY_F13, table, KEY_COMPOSE + 1) == VK_F13 && Vk(KEY_F23, table, KEY_COMPOSE + 1) == VK_F23);
    assert(Vk(KEY_F24, table, KEY_COMPOSE + 1) == VK_F24);
    assert(Vk(KEY_F24 + 1, table, KEY_COMPOSE + 1) == 0 && Vk(KEY_A, table, KEY_COMPOSE + 1) == 0x41);

    // A touched Alt let go alone: its F24 guard reaches the host before Alt's release (a bare Alt tap
    // would open the app's menu bar there).
    Keys k = make();
    k.Send(KEY_LEFTALT, true, true);
    k.Send(KEY_F24, true, true);
    k.Send(KEY_F24, false, true);
    k.Send(KEY_LEFTALT, false, true);
    assert((sent == std::vector<Sent>{{VK_ALT, true, kAlt}, {VK_F24, true, kAlt}, {VK_F24, false, kAlt}, {VK_ALT, false, 0}}));

    // Win held, then Left: Meta goes with Left, nothing waits, and the relay's guard F24 before Meta's
    // release ("key 194 1 guard", typed, not a touch's) goes nowhere: as Win+F24 it darkened the host's
    // desktop (2026-11-01). A typed F24, or someone else's, goes nowhere either; Meta's release goes.
    k = make();
    k.Send(KEY_LEFTMETA, true);
    k.Send(KEY_LEFT, true);
    k.Send(KEY_LEFT, false);
    k.Send(KEY_F24, true);
    k.Send(KEY_F24, false);
    k.Send(KEY_LEFTMETA, false);
    assert((sent == std::vector<Sent>{{VK_WIN, true, kMeta}, {VK_LEFT, true, kMeta}, {VK_LEFT, false, kMeta}, {VK_WIN, false, 0}}));
    k = make();
    k.Send(KEY_F24, true);
    k.Send(KEY_F24, false);
    assert(sent.empty());

    // A held-back Meta whose combination was Frametop's: F24 drops it, nothing reaches the host (Win+F24
    // darkened its desktop); Meta alone is a tap.
    k = make();
    k.Send(KEY_LEFTMETA, true);
    k.Send(KEY_F24, true);
    k.Send(KEY_F24, false);
    k.Send(KEY_LEFTMETA, false);
    assert(sent.empty());
    k.Send(KEY_LEFTMETA, true);
    k.Send(KEY_LEFTMETA, false);
    assert((sent == std::vector<Sent>{{VK_WIN, true, kMeta}, {VK_WIN, false, 0}}));

    // Opus F3 (council round 6): X touched (the touch's Alt down), then a keyboard's Win held. Win waits here, so
    // the host has Alt alone, and ft-screens sends the touch Alt's F24 guard as X is lifted: it reaches the host
    // as VK_F24 with Alt alone (it was taken for the relay's guard of a held-back Meta and dropped, and a bare Alt
    // went). The Win still waits: alone, its release is a tap.
    k = make();
    k.Send(KEY_LEFTALT, true, true);
    k.Send(KEY_LEFTMETA, true);
    k.Send(KEY_F24, true, true);
    k.Send(KEY_F24, false, true);
    k.Send(KEY_LEFTALT, false, true);
    assert((sent == std::vector<Sent>{{VK_ALT, true, kAlt}, {VK_F24, true, kAlt}, {VK_F24, false, kAlt}, {VK_ALT, false, 0}}));
    k.Send(KEY_LEFTMETA, false);
    assert((sent.size() == 6 && sent[4] == Sent{VK_WIN, true, kMeta} && sent[5] == Sent{VK_WIN, false, 0}));
    // ...and someone of a Together room's touch Alt guard (screens/peerinput.h) is marked the same
    KeyWord pk;
    assert(ParsePeerKey("peerkey 194 1 touch", &pk) && pk.code == KEY_F24 && pk.down && pk.touch);
    assert(ParsePeerKey("peerkey 56 0", &pk) && pk.code == 56 && !pk.down && !pk.touch && !ParsePeerKey("key 56 0", &pk));

    // A blur lets go of every key but those a touch modifier holds there: typing leaving the display
    // doesn't drop the Shift a thumb rests on while the laser stays (no bare Alt-up either).
    k = make();
    k.Send(KEY_LEFTSHIFT, true);
    k.Send(KEY_A, true);
    k.Send(KEY_LEFTALT, true);
    sent.clear();
    k.Blur({KEY_LEFTSHIFT, KEY_LEFTALT});
    assert((sent == std::vector<Sent>{{0x41, false, kShift | kAlt}}));
    k.Blur({});
    assert(sent.size() == 3);   // (then they go too, with a blur that keeps nothing)

    // The keyboard's Right Shift held, a touch's Left Shift down and up: Shift
    // stays on for the next letter (the bit is either side's), through a blur that keeps the touch's too.
    k = make();
    k.Send(KEY_RIGHTSHIFT, true);
    k.Send(KEY_LEFTSHIFT, true);
    k.Send(KEY_LEFTSHIFT, false);
    k.Send(KEY_A, true);
    assert((sent.back() == Sent{0x41, true, kShift}));   // (with the bit cleared by Left Shift's release: 0)
    k.Send(KEY_A, false);
    k.Send(KEY_LEFTSHIFT, true);
    k.Blur({KEY_LEFTSHIFT});   // (typing left: the keyboard's Right Shift comes up, the touch's stays)
    assert((sent.back() == Sent{0xA1, false, kShift}));
    k.Send(KEY_LEFTCTRL, true);
    k.Send(KEY_RIGHTCTRL, true);
    k.Send(KEY_RIGHTCTRL, false);
    assert((sent.back() == Sent{0xA3, false, char(kShift | kCtrl)}));
    k.Send(KEY_LEFTCTRL, false);
    k.Send(KEY_LEFTSHIFT, false);
    assert((sent.back() == Sent{0xA0, false, 0}));

    // A touch's key word is marked, and isn't the shared clipboard's moment
    // (ft-stream sends the desktop's clipboard to the host on typing's press only)
    KeyWord w;
    assert(ParseKey("key 42 1", &w) && w.code == 42 && w.down && !w.touch && w.Clips());
    assert(ParseKey("key 42 1 touch", &w) && w.code == 42 && w.down && w.touch && !w.Clips());
    assert(ParseKey("key 194 0 touch", &w) && !w.down && w.touch && !w.Clips());
    assert(ParseKey("key 42 0", &w) && !w.Clips());
    assert(!ParseKey("peerkey 42 1", &w) && !ParseKey("keys release", &w) && !ParseKey("blur", &w));
    std::set<unsigned> keep;
    assert(ParseBlur("blur", &keep) && keep.empty());
    assert(ParseBlur("blur keep 42 56", &keep) && (keep == std::set<unsigned>{42, 56}));
    assert(!ParseBlur("blurred", &keep) && !ParseBlur("focus", &keep));

    // KWin Window Stream's host knows plain words alone (one it doesn't know ends
    // the connection), and its blur lets go of every key and mouse button: a touch's key goes plain, and
    // "blur keep" is that blur's releases but the kept keys'
    Forwarded f;
    using Words = std::vector<std::string>;
    assert((f.Words("key 42 1 touch") == Words{"key 42 1"}));
    assert((f.Words("key 30 1") == Words{"key 30 1"}));
    assert((f.Words("button 272 1") == Words{"button 272 1"}));
    assert((f.Words("move 10.0 20.0") == Words{"move 10.0 20.0"}));
    assert((f.Words("blur keep 42") == Words{"key 30 0", "button 272 0"}));
    assert((f.Words("blur keep 42") == Words{}));   // (once)
    assert((f.Words("key 42 0 touch") == Words{"key 42 0"}));
    f.Words("key 56 1");
    assert((f.Words("blur") == Words{"blur"}) && f.keys.empty());
    std::puts("ok");
    return 0;
}
