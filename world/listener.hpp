#pragma once
#include "acoustics.hpp"
#include "locator.hpp"
#include "instruments.hpp"
#include "scene/scene.hpp"

namespace albatross::panel {
struct Listener {
    explicit Listener(const Tape& tape): post(tape,true,true) {}
    ListeningPost post;
    int selected=1;
    float zoom=1;
    bool spectrum=true, blind=false, clean=false;
    size_t guess{};
    size_t arrival() const;
    void start(Session&);
    void mark(Session&);
    void draw(const Canvas&,Session&,const Scenery&,bool audible);
    bool locating{},revealed{},skew{},ignoreWind{},running{},closeup{};
    void locate(Session&);
    void refit();
    void reverse();
    void goToFix(Session&);
    locator::Fix fix{};
    double offset{},duration{};
private:
    locator::Marks marks{},observed{};
    std::array<std::array<float,152>,5> snippets{};
    void locationPanel(const Canvas&,Session&,unsigned aerial);
    void map(const Canvas&,Rect,const Session&,unsigned aerial);
    static constexpr int bins=56;
    std::array<std::vector<std::array<Color,bins>>,3> images;
    void analyse();
    void chart(const Canvas&,Rect,Session&);
    void array(const Canvas&,Rect,Session&,unsigned aerial);
};
} // namespace albatross::panel
