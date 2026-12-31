#pragma once
#include "recording.hpp"

namespace albatross {
// UI-independent playback transport. Playback has no path to change the past.
// Taking control reconstructs internal JSBSim state from the original inputs.
class Session {
    Tape tape_;
    std::vector<Entry> ghost_;
    std::unique_ptr<World> world_;
    Frame initial_;
    size_t index_{};
    bool replay_{};
public:
    bool paused{true};
    Input pilot{};
    explicit Session(Tape source);
    const Frame& frame() const { return index_ ? tape_.rows[index_-1].frame : initial_; }
    const Tape& tape() const { return tape_; }
    const std::vector<Entry>& ghost() const { return ghost_; }
    bool replaying() const { return replay_; }
    size_t index() const { return index_; }
    bool hasTernTrace() const;
    void seek(size_t at);
    void takeOver();
    void toggle();
    void step();
};
} // namespace albatross
