#include "session.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace albatross {
Session::Session(Tape source) : tape_(std::move(source)), world_(std::make_unique<World>(tape_.seed,tape_.drive,tape_.frontMetres)),
                                initial_(world_->frame()), replay_(!tape_.rows.empty()) {}

void Session::seek(size_t at) {
    paused = true;
    if (tape_.rows.empty()) return;
    index_ = std::min(at, tape_.rows.size());
    replay_ = true;
    pilot = index_ ? tape_.rows[index_-1].input : Input{};
}

void Session::takeOver() {
    if (!replay_) return;
    auto restored = std::make_unique<World>(tape_.seed,tape_.drive,tape_.frontMetres);
    for (size_t i = 0; i < index_; ++i) {
        const auto& row = tape_.rows[i];
        if (encode({row.input, restored->advance(row.input)}) != encode(row))
            throw std::runtime_error("Replay diverged before branch at tick " + std::to_string(i + 1));
    }
    ghost_ = tape_.rows;
    tape_.rows.resize(index_);
    world_ = std::move(restored);
    replay_ = false;
    paused = true;
}

void Session::toggle() {
    if (replay_ && paused && index_ == tape_.rows.size()) seek(0);
    paused = !paused;
}

void Session::step() {
    if (replay_) {
        if (index_ < tape_.rows.size()) pilot = tape_.rows[index_++].input;
        if (index_ == tape_.rows.size()) paused = true;
        return;
    }
    tape_.rows.push_back({pilot, world_->advance(pilot)});
    ++index_;
    // No landing or damage claims for the airborne bench. Retain the last frame.
    if (frame().clearance_m < 1.) seek(index_);
}
} // namespace albatross
