// Typing on a streamed host (ft-stream's "key" and "peerkey" from ft-screens): Moonlight wants Windows
// virtual-key codes and the modifiers held. Header-only and free of moonlight-common-c (ft-stream passes
// moonlight-embedded's key table and LiSendKeyboardEvent in), so stream/test/streamkeys-test.cpp checks
// it on the PC:
//   g++ -std=c++17 -Wall -Wextra -Werror -Istream -o /tmp/streamkeys-test stream/test/streamkeys-test.cpp && /tmp/streamkeys-test
#pragma once

#include <linux/input-event-codes.h>

#include <cstddef>
#include <functional>
#include <set>
#include <utility>

namespace ftstream::streamkeys {

// Limelight's MODIFIER_* (ft-stream.cpp checks they match).
constexpr char kShift = 0x01, kCtrl = 0x02, kAlt = 0x04, kMeta = 0x08;

// A Linux key's virtual-key code (0: none). moonlight-embedded's table (src/input/keyboard.h at the
// pinned f32e415) ends at KEY_COMPOSE, so F13 to F24 come here: VK_F13..VK_F24. F24 is the guard the
// touch modifiers press before a lone Alt's release (screens/touchmods.h), and without it the host got
// a bare Alt tap.
inline unsigned Vk(unsigned code, const short *table, size_t n) {
    if (code >= KEY_F13 && code <= KEY_F24) return 0x7C + (code - KEY_F13);
    return code < n ? unsigned(table[code]) : 0;
}

struct Keys {
    using PutFn = std::function<void(unsigned vk, bool down, char modifiers)>;
    Keys(PutFn put, const short *table, size_t n) : put(std::move(put)), table(table), n(n) {}

    PutFn put;  // LiSendKeyboardEvent
    const short *table;
    size_t n;
    char modifiers = 0;
    std::set<unsigned> held;
    // Meta held back (a Win press waits for the next key) and Metas whose combination was Frametop's:
    // the input relay passes Meta's press on at once, and when it then makes a key combination of
    // Frametop's own (Meta+A: carry_toggle), it keeps the key and sends F24 before Meta's release, so
    // the desktop doesn't take it for a Meta tap. Here F24 after a held-back Meta drops the three (user,
    // 2026-11-01: "the key combo is reaching vibepollo remote desktops": dropped F24 left a Win tap,
    // which opened Start; sent as VK_F24, Win+F24 darkened the host's desktop). Any other key sends
    // Meta first; Meta's release alone sends the tap. F24 with no Meta waiting (a touch Alt's guard)
    // goes as VK_F24.
    std::set<unsigned> metaWaiting, metaTaken;

    void Send(unsigned code, bool down) {
        const bool meta = code == KEY_LEFTMETA || code == KEY_RIGHTMETA;
        if (meta && down) return void(metaWaiting.insert(code));
        if (meta && !down) {
            if (metaTaken.erase(code)) return;
            if (metaWaiting.erase(code)) Put(code, true);   // (alone: a tap)
            return Put(code, false);
        }
        if (code == KEY_F24 && (!metaWaiting.empty() || !metaTaken.empty())) {
            metaTaken.insert(metaWaiting.begin(), metaWaiting.end());
            metaWaiting.clear();
            return;
        }
        if (down)
            for (const unsigned m : metaWaiting) Put(m, true);
        if (down) metaWaiting.clear();
        Put(code, down);
    }

    void Put(unsigned code, bool down) {
        const unsigned vk = Vk(code, table, n);
        if (!vk) return;
        if (down) held.insert(code);
        else if (!held.erase(code)) return;  // never went down here
        char m = 0;
        switch (code) {
            case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: m = kShift; break;
            case KEY_LEFTALT: case KEY_RIGHTALT: m = kAlt; break;
            case KEY_LEFTCTRL: case KEY_RIGHTCTRL: m = kCtrl; break;
            case KEY_LEFTMETA: case KEY_RIGHTMETA: m = kMeta; break;
        }
        if (m) modifiers = down ? char(modifiers | m) : char(modifiers & ~m);
        put(vk, down, modifiers);
    }

    // Typing left this display ("blur"): every key held here comes up, but those in keep, which a touch
    // modifier holds here while the right laser stays on it (ft-screens lets go of them itself).
    void Blur(const std::set<unsigned> &keep) {
        metaWaiting.clear(), metaTaken.clear();
        for (auto it = held.begin(); it != held.end();) {
            const unsigned code = *it++;
            if (!keep.count(code)) Put(code, false);
        }
    }
};

}  // namespace ftstream::streamkeys
