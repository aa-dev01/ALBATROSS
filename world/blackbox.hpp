#pragma once
#include "instruments.hpp"
#include "investigation.hpp"
#include "scene/scene.hpp"

namespace albatross::panel {
struct BlackBox {
    enum Page { Probe, Energy, WingProfile } page = Probe;
    bool active{}, vectors = true;
    void show(Page next) {
        page=next;
        metric=page==WingProfile ? 2 : page==Energy ? 3 : 0;
    }
    unsigned selected{}, available{};
    size_t from = 1;
    int metric{}, zoom{};
    size_t left{};
    bool dragging{}, split{}, inspectB{};
    ImU64 requested{};
    std::unique_ptr<Trial> trial;
    std::string failure;
    void open(Session&, bool automatic);
    void run(Session&);
    void update(const Tape&, size_t count);
    // Return true when the user requests publication of a completed variant.
    bool draw(const Canvas&, Session&, const Scenery&, View&);
};
} // namespace albatross::panel
