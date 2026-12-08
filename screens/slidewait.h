// A panel shown again (`reveal N slide`, #23) before it has a picture: a PC monitor's panel whose stream
// was stopped while it was hidden comes back with its stream only queued, and a row opens out only round
// a panel that's up (Sol, #23 S1). So the show waits here until the panel's picture is up, then slides;
// hidden again, or gone (its stream stopped again), it's forgotten. Header only, no OpenVR, so its test
// runs anywhere (screens/tests/slidewait-test.cpp); vrhideslide.cpp keeps one.
#pragma once

#include <algorithm>
#include <vector>

namespace slidewait {

// Where a waiting panel is: not there any more (or hidden again), still without its picture, or up.
enum class State { Gone, Waiting, Ready };

class Waiting {
public:
    void Want(int id) {
        if (!Waits(id)) ids_.push_back(id);
    }
    void Forget(int id) { ids_.erase(std::remove(ids_.begin(), ids_.end(), id), ids_.end()); }
    bool Waits(int id) const { return std::find(ids_.begin(), ids_.end(), id) != ids_.end(); }
    // The panels to slide now, by `state(id)`, each once; the gone ones forgotten.
    template <class StateOf>
    std::vector<int> Due(StateOf state) {
        std::vector<int> due, still;
        for (int id : ids_) {
            const State s = state(id);
            if (s == State::Ready) due.push_back(id);
            else if (s == State::Waiting) still.push_back(id);
        }
        ids_.swap(still);
        return due;
    }

private:
    std::vector<int> ids_;
};

}  // namespace slidewait
