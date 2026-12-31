#include "session.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace albatross {
Session::Session(Tape source) : tape_(std::move(source)), world_(std::make_unique<World>(tape_.seed,tape_.drive,tape_.frontMetres,tape_.legacyTernWing)),
                                initial_(world_->frame()), replay_(!tape_.rows.empty()) {
    pilot.command.throttle=initial_.applied.throttle;
}

// Match only the fixed, verified input prefix for the two captured runs.
bool Session::hasTernTrace() const {
    if (tape_.drive!=Drive::tern || tape_.rows.size()<206 || tape_.frontMetres) return false;
    for (unsigned i=0;i<206;++i) {
        const auto& input=tape_.rows[i].input;
        const auto& u=input.command;
        if (input.hazards && (i!=200 || input.hazards!=missRight)) return false;
        if (u.pitch!=0 || u.yaw!=0 || u.throttle!=.3 || u.roll!=(i>=200?.12:0.)) return false;
    }
    return true;
}

void Session::seek(size_t at) {
    paused = true;
    if (tape_.rows.empty()) return;
    index_ = std::min(at, tape_.rows.size());
    replay_ = true;
    pilot = index_ ? tape_.rows[index_-1].input : Input{};
    if (!index_) pilot.command.throttle=initial_.applied.throttle;
}

void Session::takeOver() {
    if (!replay_) return;
    auto restored = std::make_unique<World>(tape_.seed,tape_.drive,tape_.frontMetres,tape_.legacyTernWing);
    for (size_t i = 0; i < index_; ++i) {
        const auto& row = tape_.rows[i];
        if (encode({row.input, restored->advance(row.input)}) != encode(row))
            throw std::runtime_error("Replay diverged before branch at tick " + std::to_string(i + 1));
    }
    ghost_ = tape_.rows;
    tape_.rows.resize(index_);
    world_ = std::move(restored);
    pilot.hazards &= ~(missRight|motorEnable);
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
