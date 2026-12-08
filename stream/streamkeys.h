// Typing on a streamed host (ft-stream's "key" and "peerkey" from ft-screens): Moonlight wants Windows
// virtual-key codes and the modifiers held. Header-only and free of moonlight-common-c (ft-stream passes
// moonlight-embedded's key table and LiSendKeyboardEvent in), so stream/test/streamkeys-test.cpp checks
// it on the PC:
//   g++ -std=c++17 -Wall -Wextra -Werror -Istream -o /tmp/streamkeys-test stream/test/streamkeys-test.cpp && /tmp/streamkeys-test
#pragma once

#include <linux/input-event-codes.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ftstream::streamkeys {

// Limelight's MODIFIER_* (ft-stream.cpp checks they match).
constexpr char kShift = 0x01, kCtrl = 0x02, kAlt = 0x04, kMeta = 0x08;

// A Linux key's virtual-key code (0: none). moonlight-embedded's table (src/input/keyboard.h at the
// pinned f32e415) ends at KEY_COMPOSE, so F13 to F24 come here: VK_F13..VK_F24. Only one F24 ever
// gets here (Keys::Send drops the rest): the guard the touch modifiers press before a lone Alt's release
// (screens/touchmods.h, marked "touch"), a key between Alt's press and release the host must see, or it
// takes a bare Alt tap and the app opens its menu bar.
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
    // Meta first; Meta's release alone sends the tap. Any other F24 goes nowhere, as before VK_F24 was
    // mapped (Win held, then Left: Meta went, nothing waits, and the relay's guard F24 reached the host as
    // Win+F24 and darkened its desktop again), but a touch's (`touch`: "key 194 1 touch", a touch Alt's
    // guard), which goes as VK_F24, before anything of a held-back Meta's: the Meta still waits (it never
    // reached the host, so ft-screens counts it as nothing held there and sends the guard: touchmods.h's
    // ft_holds_went; taken as the relay's guard, it was swallowed and a bare Alt went).
    std::set<unsigned> metaWaiting, metaTaken;

    void Send(unsigned code, bool down, bool touch = false) {
        if (code == KEY_F24 && touch) return Put(code, down);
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
        if (code == KEY_F24 && !touch) return;   // (typed, a peer's or the relay's guard)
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
        // each bit while either side's key is down: a touch's Left Shift let go with the keyboard's Right
        // Shift held leaves Shift on
        auto either = [&](unsigned left, unsigned right) { return held.count(left) || held.count(right); };
        modifiers = char((either(KEY_LEFTSHIFT, KEY_RIGHTSHIFT) ? kShift : 0) | (either(KEY_LEFTCTRL, KEY_RIGHTCTRL) ? kCtrl : 0) |
                         (either(KEY_LEFTALT, KEY_RIGHTALT) ? kAlt : 0) | (either(KEY_LEFTMETA, KEY_RIGHTMETA) ? kMeta : 0));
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

// A key word from ft-screens: "key CODE 1|0" (typing), or "key CODE 1|0 touch" (a touch modifier's key, or
// its lone Alt's F24 guard: screens/remote.h's ft_remote_touch_key). ParsePeerKey reads "peerkey CODE 1|0", someone
// of a Together room's, and "peerkey 194 1|0 touch", the guard their touch's lone Alt gets (screens/peerinput.h). Typing's press is the shared
// clipboard's moment, sending the desktop's clipboard to the host (sharedclip.h); a touch's isn't (Clips):
// the touch follows the right laser wherever typing goes, and its key there mustn't hand that host the
// clipboard while typing is elsewhere.
struct KeyWord {
    unsigned code = 0;
    bool down = false;
    bool touch = false;
    bool Clips() const { return down && !touch; }
};
inline bool ParseKey(const std::string &msg, KeyWord *k) {
    unsigned code;
    int down, end = 0;
    if (std::sscanf(msg.c_str(), "key %u %d%n", &code, &down, &end) != 2) return false;
    k->code = code, k->down = down != 0, k->touch = msg.compare(size_t(end), std::string::npos, " touch") == 0;
    return true;
}
inline bool ParsePeerKey(const std::string &msg, KeyWord *k) {
    return msg.rfind("peerkey ", 0) == 0 && ParseKey(msg.substr(4), k);
}

// "blur" or "blur keep 42 56": typing left, and the keys to keep (a touch modifier's the right laser still
// holds there). False for any other word.
inline bool ParseBlur(const std::string &msg, std::set<unsigned> *keep) {
    keep->clear();
    if (msg == "blur") return true;
    if (msg.rfind("blur keep", 0) != 0) return false;
    for (size_t at = 9; at < msg.size();) {
        char *end = nullptr;
        const unsigned long code = std::strtoul(msg.c_str() + at, &end, 10);
        if (end == msg.c_str() + at) break;
        if (code <= KEY_MAX) keep->insert(unsigned(code));
        at = size_t(end - msg.c_str());
    }
    return true;
}

// KWin Window Stream's host (utrack's kwin-window-stream, window_host.py) knows "key C 1|0", "button B 1|0",
// "move", "scroll" and "blur", and its blur lets go of every key and mouse button it holds for this panel.
// It knows neither the touch's mark nor "blur keep", and a word it doesn't know ends the connection. So
// ft-stream (kwin-window.h) passes ft-screens' words on through this: a touch's "key C V touch" as
// "key C V", and "blur keep 42 56" as what its blur does but for those keys: each key it sent down and
// not up, and each button, comes up. (Its clipboard and sound are untouched by a blur.)
struct Forwarded {
    std::set<unsigned> keys, buttons;   // sent down, not up yet

    // The host's words for ft-screens' `msg` (input or a blur), in order.
    std::vector<std::string> Words(const std::string &msg) {
        KeyWord k;
        std::set<unsigned> keep;
        unsigned code;
        int down;
        if (ParseKey(msg, &k)) {
            if (k.down) keys.insert(k.code);
            else keys.erase(k.code);
            return {"key " + std::to_string(k.code) + (k.down ? " 1" : " 0")};
        }
        if (std::sscanf(msg.c_str(), "button %u %d", &code, &down) == 2) {
            if (down) buttons.insert(code);
            else buttons.erase(code);
            return {msg};
        }
        if (msg == "blur") {
            keys.clear(), buttons.clear();
            return {msg};
        }
        if (ParseBlur(msg, &keep)) {
            std::vector<std::string> out;
            for (auto it = keys.begin(); it != keys.end();)
                if (keep.count(*it)) ++it;
                else out.push_back("key " + std::to_string(*it) + " 0"), it = keys.erase(it);
            for (const unsigned b : buttons) out.push_back("button " + std::to_string(b) + " 0");
            buttons.clear();
            return out;
        }
        return {msg};
    }
};

}  // namespace ftstream::streamkeys
