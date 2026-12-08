// The wearer's own hand on a panel someone else shares (docs/together.md, "Control and
// moving"). ft-screens tells the program that shows the panel what the pointer and the keyboard
// do on it, in the words it tells a remote display's (screens/remote.c):
//
//   move X Y        the pointer, in the picture's pixels
//   button CODE D   a mouse button (a Linux BTN_* code) down or up, where the pointer last was
//   scroll DX DY    the wheel, in notches to the right and down
//   key CODE D      a key, while the panel has the typing ("key CODE D touch": a touch modifier's,
//                   screens/touchmods.h, which goes as a `touch` act: the panel's owner gives its lone Alt
//                   an F24 guard (screens/peerinput.h); the guard ft-screens sends here, "key 194 D touch",
//                   goes nowhere, as F24 isn't a key someone else may type there)
//   blur            typing went elsewhere
//   blur keep CODE...  the same, but those keys stay down (a touch modifier's: the right laser is
//                   still on the panel, and ft-screens lets go of them itself)
//   leave           the pointer left the panel
//
// Here they become what ft-together's local socket takes (together/README.md): a pointer
// datagram for everyone in the room to see (proto/pointwire.h), and a line `control act ...`
// for the panel's owner (proto/control.h). Whether the wearer was given the panel isn't asked
// here: ft-together knows, and says no to an act for a panel that wasn't.
//
// What is kept here is what keeps the two ends in step:
//  - Moves go out sixty times a second at most. The last one waits and is sent by Tick, or
//    before the button or scroll that happens where it points.
//  - A pointer that rests on the panel is said again each second, so that whoever draws it can
//    tell one that rests from one whose program went; when it leaves, that is said once.
//  - A button or key goes down once and comes up only if it went down here. Keys come up when
//    typing goes elsewhere, buttons when the pointer leaves, and everything at the end.
//
// The rules only: no sockets and no clock here. Header only.
#pragma once

#include "../proto/control.h"
#include "../proto/pointwire.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace local {

class PanelHand {
public:
    static constexpr double kMoveS = 1.0 / 60;   // between two moves sent
    static constexpr double kStillS = 1.0;       // a resting pointer is said again this often
    static constexpr size_t kMostKeys = 8;       // keys held at once: its owner takes no more from one person (room/desk.h)

    using Out = std::vector<std::string>;        // datagrams for ft-together's local socket, in order

    explicit PanelHand(uint8_t panel) : panel_(panel) {}

    // The picture's size in the pixels ft-screens counts in. Until it is known nothing is sent.
    void Size(int width, int height) { width_ = width, height_ = height; }

    // One of ft-screens' words at `now` (seconds). False when it says nothing of the hand.
    bool Word(const std::string &msg, double now, Out &out) {
        double x = 0, y = 0;
        unsigned code = 0;
        int down = 0;
        if (std::sscanf(msg.c_str(), "move %lf %lf", &x, &y) == 2) Move(x, y, now, out);
        else if (std::sscanf(msg.c_str(), "button %u %d", &code, &down) == 2) Button(code, down != 0, now, out);
        else if (std::sscanf(msg.c_str(), "scroll %lf %lf", &x, &y) == 2) Scroll(x, y, now, out);
        else if (int end = 0; std::sscanf(msg.c_str(), "key %u %d%n", &code, &down, &end) == 2)
            Key(code, down != 0, msg.compare(size_t(end), std::string::npos, " touch") == 0, out);
        else if (msg == "blur") Blur(out);
        else if (msg.rfind("blur keep", 0) == 0) Blur(out, Keep(msg));
        else if (msg == "leave") Leave(now, out);
        else return false;
        return true;
    }

    // Often: sends a move that waited, and says a resting pointer again.
    void Tick(double now, Out &out) {
        if (waits_ && now - moved_ >= kMoveS) Flush(now, out);
        else if (on_ && !waits_ && now - pointed_ >= kStillS) Point(now, out);
    }

    // Seconds until Tick has something to send; negative when it never will as things are.
    double Wait(double now) const {
        if (waits_) return std::max(0.0, kMoveS - (now - moved_));
        return on_ ? std::max(0.0, kStillS - (now - pointed_)) : -1;
    }

    // The program ends, or the panel goes: nothing stays down, and the pointer points at nothing.
    void End(double now, Out &out) {
        Blur(out);
        Leave(now, out);
    }

    bool on() const { return on_; }

private:
    // Pixel `v` of `size` as 0 to 65535 across the picture. (Not a number: 0.)
    static uint16_t Far(double v, int size) {
        v = v * 65536.0 / size;
        return !(v > 0) ? 0 : v >= proto::kActFar ? uint16_t(proto::kActFar) : uint16_t(v);
    }
    // Notches as 120ths, within what an act may say.
    static int Notches(double d) {
        if (!std::isfinite(d)) return 0;
        return int(std::lround(std::clamp(d * 120, -double(proto::kMostScroll), double(proto::kMostScroll))));
    }

    void Act(Out &out, const char *what, int a, int b) const {
        out.push_back("control act " + std::to_string(panel_) + " " + what + " " + std::to_string(a) + " " + std::to_string(b));
    }
    void Point(double now, Out &out) {
        proto::Point p;
        p.panel = on_ ? panel_ : proto::kNoPanel;
        p.x = x_, p.y = y_;
        p.flags = buttons_ ? proto::kPointPressed : 0;
        const std::vector<uint8_t> bytes = proto::Pack(p);
        out.emplace_back(bytes.begin(), bytes.end());
        pointed_ = now;
    }
    void Flush(double now, Out &out) {
        if (!waits_) return;
        waits_ = false, moved_ = now;
        Act(out, "move", x_, y_);
        Point(now, out);
    }

    void Move(double x, double y, double now, Out &out) {
        if (width_ <= 0 || height_ <= 0) return;
        x_ = Far(x, width_), y_ = Far(y, height_);
        on_ = waits_ = true;
        if (now - moved_ >= kMoveS) Flush(now, out);
    }
    void Button(unsigned code, bool down, double now, Out &out) {
        const int b = code == BTN_LEFT ? proto::kLeft : code == BTN_RIGHT ? proto::kRight : code == BTN_MIDDLE ? proto::kMiddle : 0;
        const uint8_t bit = uint8_t(1 << b);
        if (!b || down == bool(buttons_ & bit) || (down && !on_)) return;
        Flush(now, out);
        buttons_ = down ? buttons_ | bit : buttons_ & uint8_t(~bit);
        Act(out, "button", b, down);
        Point(now, out);
    }
    void Scroll(double dx, double dy, double now, Out &out) {
        const int right = Notches(dx), down = Notches(dy);
        if (!on_ || (!right && !down)) return;
        Flush(now, out);
        Act(out, "scroll", right, down);
    }
    // A touch modifier's key (`touch`) goes as a touch act, and comes up as the kind it went down as; its lone
    // Alt's F24 guard goes nowhere (its owner makes its own).
    static bool TouchKey(unsigned code) {
        return std::find(std::begin(proto::kTouchKeys), std::end(proto::kTouchKeys), int32_t(code)) != std::end(proto::kTouchKeys);
    }
    void Key(unsigned code, bool down, bool touch, Out &out) {
        if (code < 1 || code > unsigned(proto::kMostKey) || (touch && code == KEY_F24)) return;
        const auto at = std::find_if(keys_.begin(), keys_.end(), [code](const Held &k) { return k.code == code; });
        if (down ? at != keys_.end() || keys_.size() >= kMostKeys : at == keys_.end()) return;
        if (down) keys_.push_back({code, touch && TouchKey(code)});
        const bool asTouch = down ? keys_.back().touch : at->touch;
        if (!down) keys_.erase(at);
        Act(out, asTouch ? "touch" : "key", int(code), down);
    }
    // "blur keep 42 56"'s keys.
    static std::vector<unsigned> Keep(const std::string &msg) {
        std::vector<unsigned> keep;
        for (size_t at = 9; at < msg.size();) {
            char *end = nullptr;
            const unsigned long code = std::strtoul(msg.c_str() + at, &end, 10);
            if (end == msg.c_str() + at) break;
            keep.push_back(unsigned(code));
            at = size_t(end - msg.c_str());
        }
        return keep;
    }
    // Every key held comes up, the last pressed first, but those in keep.
    void Blur(Out &out, const std::vector<unsigned> &keep = {}) {
        std::vector<Held> kept;
        for (; !keys_.empty(); keys_.pop_back()) {
            if (std::find(keep.begin(), keep.end(), keys_.back().code) != keep.end()) kept.insert(kept.begin(), keys_.back());
            else Act(out, keys_.back().touch ? "touch" : "key", int(keys_.back().code), 0);
        }
        keys_ = kept;
    }
    void Leave(double now, Out &out) {
        if (!on_ && !buttons_) return;
        for (int b = proto::kMiddle; b >= proto::kLeft; --b)
            if (buttons_ & (1 << b)) Act(out, "button", b, 0);
        buttons_ = 0, on_ = waits_ = false;
        Point(now, out);
    }

    uint8_t panel_;
    int width_ = 0, height_ = 0;
    uint16_t x_ = 0, y_ = 0;          // where the pointer is, across and down the picture
    bool on_ = false;                 // it is on the panel
    bool waits_ = false;              // ...and where it is hasn't been sent yet
    double moved_ = -1e9, pointed_ = -1e9;   // when a move, and a pointer datagram, last went
    uint8_t buttons_ = 0;             // the buttons held, a bit each (1 << kLeft ...)
    struct Held {
        unsigned code;
        bool touch;                   // a touch modifier's: it went as a touch act
    };
    std::vector<Held> keys_;          // the keys held, in the order they went down
};

}  // namespace local
