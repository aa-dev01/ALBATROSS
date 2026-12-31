#pragma once
#include "world.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace albatross {
struct Entry { Input input; Frame frame; };
struct Tape {
    uint64_t seed;
    std::vector<Entry> rows;
    Drive drive{Drive::piston};
    int frontMetres{};
    bool legacyTernWing{}; // v1 Tern recordings with a requested but ineffective gradient
    void save(const std::filesystem::path& path) const;
    static Tape replay(const std::filesystem::path& path);
};
std::string encode(const Entry& row);
Tape recordTern(unsigned omissions,bool reenable=false);
void recordDemo(Tape& tape, World& world, bool berlin = false, bool oceanDemo = false);
void renderAudio(const Tape& tape, const std::filesystem::path& output,int station=-1);
enum class Film { Flight, Comparison, Prism, Listening, Backtrace, Iron };
void renderFrames(Tape tape, Film film);
void display(Tape tape, const std::filesystem::path& screenshot, bool berlin = false, size_t tick = 1,
             bool inspect = false, bool oceanStart = false, bool prism = false, bool listen = false,bool locate=false,bool bench=false);
} // namespace albatross
