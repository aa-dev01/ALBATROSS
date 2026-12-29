#pragma once
#include "prism.hpp"
#include "instruments.hpp"
#include "scene/scene.hpp"

namespace albatross::panel {
struct PrismPanel {
    explicit PrismPanel(const Tape& tape): sweep(tape) {}
    Prism sweep;
    int selected=8;
    bool trails=true, expand{}, clean{}, jump{}, solo{};
    View view=home();
    static View home() { return {-108,34,1,false}; }
    const Tape& chosen(const Session& f) const { return sweep.tape(f.tape(),selected); }
    void update(Session&,size_t);
    void draw(const Canvas&,Session&,const Scenery&);
private:
    std::array<Exposure,Prism::count> group{};
    void chart(const Canvas&,Rect,Session&);
    void list(const Canvas&,Rect,Session&);
};
}
