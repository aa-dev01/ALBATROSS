#pragma once
#include "iron.hpp"
#include "instruments.hpp"
#include "scene/scene.hpp"

namespace albatross::panel {
struct IronPanel {
    explicit IronPanel(const Tape& tape):rack(tape) {}
    iron::Rack rack;
    int selected{},field{},span{};
    View view=home();
    static View home() {return {.azimuth=148,.elevation=27,.distance=1};}
    void keys(Session&);
    bool draw(const Canvas&,Session&,const Scenery&);
    void select(int id) { selected=id; field=0; }
private:
    void inject(Session&,bool here);
    void instruments(const Canvas&,Rect,Session&);
    void model(const Canvas&,Rect,Session&,const Scenery&);
    void chart(const Canvas&,Rect,Session&);
};
} // namespace albatross::panel
