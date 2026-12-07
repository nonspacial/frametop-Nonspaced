// stream/streamkeys.h, offline: the keys a streamed host gets, as Windows virtual-key codes with the
// modifiers held, in order: a held-back Meta and its F24, a touch Alt's F24 guard, and a blur that keeps
// the keys a touch modifier holds there.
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
    constexpr unsigned VK_F13 = 0x7C, VK_F23 = 0x86, VK_F24 = 0x87, VK_ALT = 0xA4, VK_WIN = 0x5B;

    // Past the table's end: F13 to F24, Windows' VK_F13..VK_F24; nothing else.
    assert(Vk(KEY_F13, table, KEY_COMPOSE + 1) == VK_F13 && Vk(KEY_F23, table, KEY_COMPOSE + 1) == VK_F23);
    assert(Vk(KEY_F24, table, KEY_COMPOSE + 1) == VK_F24);
    assert(Vk(KEY_F24 + 1, table, KEY_COMPOSE + 1) == 0 && Vk(KEY_A, table, KEY_COMPOSE + 1) == 0x41);

    // A touched Alt let go alone: its F24 guard reaches the host before Alt's release (a bare Alt tap
    // would open the app's menu bar there).
    Keys k = make();
    k.Send(KEY_LEFTALT, true);
    k.Send(KEY_F24, true);
    k.Send(KEY_F24, false);
    k.Send(KEY_LEFTALT, false);
    assert((sent == std::vector<Sent>{{VK_ALT, true, kAlt}, {VK_F24, true, kAlt}, {VK_F24, false, kAlt}, {VK_ALT, false, 0}}));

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
    std::puts("ok");
    return 0;
}
