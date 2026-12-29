#include "prism_panel.hpp"
#include <algorithm>

namespace albatross::panel {
namespace {
constexpr Color palette[]{rgb(0x55aaff),rgb(0x4fe7fa),rgb(0x50e7af),rgb(0xbde879),
                          rgb(0xffbb39),rgb(0xff8664),rgb(0xff6694),rgb(0xe697ff),rgb(0xb196ff)};
std::string memberName(int i) {
    return i==Prism::centre ? "Reference" : std::format("{:+} m",Prism::offset(i));
}
}
void PrismPanel::update(Session& f,size_t steps) {
    sweep.advance(f.tape(),steps);
    if (!sweep.running() && jump) {
        f.seek(sweep.widestTick());
        jump=false;
    }
}
void PrismPanel::chart(const Canvas& c,Rect r,Session& f) {
    c.card(r);
    const auto& src=f.tape();
    const auto n=src.rows.size();
    c.icon(Icon::chart,r.x+29,r.y+27,20,orange);
    c.title(r.x+51,r.y+27,"Separation",18);
    c.line(r.x+188,r.y+27,r.x+208,r.y+27,cyan,2.4);
    c.num(r.x+218,r.y+27,"TO REFERENCE",14,label);
    for (int i=0;i<3;++i) c.line(r.x+351+i*10,r.y+27,r.x+357+i*10,r.y+27,ink,1.5);
    c.num(r.x+388,r.y+27,"SPREAD   /   m",14,label);
    const auto peak=sweep.widestTick();
    auto title=std::format("Widest   {:.2f} m   /   {}",sweep.spread(peak),stamp(peak));
    if (button(c,{r.right()-322,r.y+9,307,36},"Widest",Icon::step,title.c_str(),Style::filled,
               true,"K    Largest pairwise gap while all nine are present")) f.seek(peak);
    const float left=r.x+54, right=r.right()-25, bottom=r.bottom()-26,top=r.y+61;
    double ceiling=std::max(5.,std::ceil(sweep.maxSpread()/10)*10);
    auto x=[&](size_t t){return left+(right-left)*t/n;};
    auto y=[&](double v){return float(bottom-(bottom-top)*v/ceiling);};
    for (int i=0;i<4;++i) {
        double value=i*ceiling/3;
        c.num(left-10,y(value),std::format("{:.0f}",value),13,label,1);
        c.line(left,y(value),right,y(value),edge);
    }
    for (int i=0;i<=6;++i) {
        auto t=n*i/6;
        c.num(x(t),bottom+13,std::format("{:.1f}s",t*dt),13,muted,.5f);
        c.line(x(t),top,x(t),bottom,edge);
    }
    auto gap=[&](int i,size_t t) {
        return Prism::distance(sweep.sample(src,i,t)->truth,src.rows[t-1].frame.truth);
    };
    auto plot=[&](int i,bool highlight) {
        auto limit=sweep.tape(src,i).rows.size();
        auto stride=std::max<size_t>(1,n/1000);
        const auto color=palette[i];
        float px=x(1),py=y(gap(i,1));
        for (size_t t=1;t<limit;) {
            t=std::min(t+stride,limit);
            float nx=x(t),ny=y(gap(i,t));
            c.line(px,py,nx,ny,highlight?color:rgb(0,148)|(color&0xffffff),highlight?2.8f:1.55f);
            px=nx; py=ny;
        }
        if (f.index() && f.index()<=limit) {
            float cx=x(f.index()),cy=y(gap(i,f.index()));
            c.dot(cx,cy,highlight?6:4,background);
            c.dot(cx,cy,highlight?4.5:2.5,color);
        }
    };
    for (float px=left;px<right;px+=10) {
        float end=std::min(px+6,right);
        auto level=[&](float a){return y(sweep.spread(std::min(n,size_t(std::lround((a-left)*n/(right-left))))));};
        c.line(px,level(px),end,level(end),label,1.6f);
    }
    c.line(x(f.index()),top-5,x(f.index()),bottom+3,ink);
    c.ring(x(f.index()),y(sweep.spread(f.index())),4,ink);
    for (int i=0;i<Prism::count;++i) if (i!=selected) plot(i,false);
    plot(selected,true);
    Rect area{left,top-5,right-left,bottom-top+10};
    auto hit=target(c,area,"Scrub distances");
    if (hit.holding || hit.over) {
        auto t=size_t(std::lround(n*std::clamp((ImGui::GetMousePos().x/c.k-left)/(right-left),0.f,1.f)));
        if (hit.holding) f.seek(t);
        ImGui::SetTooltip("%s    /    %.2f m spread",stamp(t).c_str(),sweep.spread(t));
    }
    hit.focus(c,area);
}
void PrismPanel::list(const Canvas& c,Rect r,Session& f) {
    c.card(r);
    const auto& src=f.tape();
    const auto t=f.index();
    float left=r.x+19,right=r.right()-19;
    c.icon(Icon::wind,left+10,r.y+29,20,orange);
    c.title(left+31,r.y+29,"Gust front",19);
    c.num(right,r.y+29,"6 m STEPS",14,muted,1);
    c.line(left,r.y+55,right,r.y+55,edge);
    c.num(left,r.y+79,"SHIFT",14,muted);
    c.num(right-96,r.y+79,"BANK",14,muted,1);
    c.num(right,r.y+79,"GAP",14,muted,1);
    float h=(r.h-323)/9;
    for (int i=0;i<Prism::count;++i) {
        Rect row{r.x+10,r.y+96+i*h,r.w-20,h-3};
        ImGui::PushID(i);
        auto hit=target(c,row,"Select path",true,"Select this gust position. Gap is distance to the reference.");
        if (hit.click) selected=i;
        if (i==selected || hit.over) c.box(row,hit.over?hover:soft,6);
        if (i==selected) c.box({row.x,row.y+7,3,row.h-14},palette[i],1);
        c.dot(left+11,row.cy(),5,palette[i]);
        c.num(left+27,row.cy(),memberName(i),16,i==selected?ink:label);
        auto* a=t?sweep.sample(src,i,t):&f.frame();
        if (a) {
            c.num(right-96,row.cy(),std::format("{:+.1f}°",a->truth.roll_rad/rad),16,label,1);
            c.num(right,row.cy(),std::format("{:.1f} m",Prism::distance(f.frame().truth,a->truth)),
                  16,i==selected?palette[i]:ink,1);
        } else c.num(right,row.cy(),"ENDED",14,amber,1);
        hit.focus(c,row);
        ImGui::PopID();
    }
    float y=r.bottom()-211;
    c.line(left,y,right,y,edge);
    c.num(left,y+26,"SELECTED",14,muted);
    c.num(right,y+26,memberName(selected),17,palette[selected],1);
    const auto* a=t?sweep.sample(src,selected,t):&f.frame();
    c.text(left,y+59,"Clearance",16,label);
    c.num(right,y+59,a?std::format("{:.2f} m",a->clearance_m):"Ended",17,ink,1);
    auto diff=sweep.first(selected);
    auto jumpTo=[&](float v,const char* name,size_t tick,const char* absent="Same") {
        c.text(left,y+v,name,16,label);
        if (button(c,{right-147,y+v-16,147,32},name,tick?Icon::rewind:Icon::none,
                   tick?stamp(tick).c_str():absent,Style::filled,tick!=0)) f.seek(tick);
    };
    jumpTo(97,"First motion Δ",diff.motion);
    jumpTo(135,"First packet Δ",diff.packet);
    jumpTo(173,"First 1 m gap",sweep.metre(selected),"Never");
}
void PrismPanel::draw(const Canvas& c,Session& f,const Scenery& scene) {
    if (sweep.running()) {
        c.title(c.w/2,c.h/2-48,"Replaying the gust crossing",24,ink,.5f);
        c.box({c.w/2-180,c.h/2,360,4},raised,2);
        c.box({c.w/2-180,c.h/2,360*sweep.completed()/8.f,4},orange,2);
        c.num(c.w/2,c.h/2+40,std::format("{} / 8 alternatives     Esc to cancel",sweep.completed()),16,label,.5);
        return;
    }
    if (!expand) {
        list(c,{c.w-362,84,344,c.h-218},f);
        chart(c,{18,c.h-327,c.w-396,193},f);
    }
    const Rect r=expand?Rect{0,0,c.w,c.h}:Rect{18,84,c.w-396,c.h-427};
    const auto& io=ImGui::GetIO();
    Rect area{r.x,r.y+56,r.w,r.h-110};
    auto hit=target(c,area,"Prism orbit",true,"Click an aircraft to select it. Drag to orbit. Scroll to zoom.");
    if (hit.holding && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        view.azimuth=std::remainder(view.azimuth-io.MouseDelta.x*.28f/c.k,360.f);
        view.elevation=std::clamp(view.elevation+io.MouseDelta.y*.19f/c.k,-55.f,88.f);
    }
    if (hit.over && io.MouseWheel)
        view.distance=std::clamp(view.distance*std::pow(.91f,io.MouseWheel),.3f,4.f);
    const auto& src=f.tape();
    auto tick=f.index();
    int visible=0;
    for (int i=0;i<Prism::count;++i) {
        auto& m=group[i];
        m.frame=tick?sweep.sample(src,i,tick):&f.frame();
        m.trail.clear();
        if (!m.frame) continue;
        ++visible;
        m.selected=i==selected;
        for (int k=0;k<3;++k) m.tint[k]=((palette[i]>>(8*k))&255)/255.f;
        if (trails && tick) {
            const auto& rows=sweep.tape(src,i).rows;
            for (size_t j=tick>5*hz?tick-5*hz:1;j<tick;j+=8) m.trail.push_back(&rows[j-1].frame.truth);
            m.trail.push_back(&rows[tick-1].frame.truth);
        }
    }
    float kx=c.k*io.DisplayFramebufferScale.x,ky=c.k*io.DisplayFramebufferScale.y;
    const bool isolated=solo && group[selected].frame;
    std::span<Exposure> exposure=group;
    if (isolated) exposure=exposure.subspan(selected,1);
    scene.flyby(isolated?*group[selected].frame:f.frame(),nullptr,view,std::round(r.x*kx),std::round((c.h-r.bottom())*ky),
                std::round(r.w*kx),std::round(r.h*ky),nullptr,exposure);
    c.clip(r);
    float nearest=30;
    int pick=-1;
    for (int i=0;i<Prism::count;++i) {
        auto& m=group[i];
        if (isolated || !m.frame || m.depth<=.1f) continue;
        float x=r.x+r.w*m.point.x,y=r.y+r.h*m.point.y;
        float d=std::hypot(io.MousePos.x/c.k-x,io.MousePos.y/c.k-y);
        if (d<nearest) { pick=i; nearest=d; }
        if (clean || !tick) continue;
        if (i==selected) {
            c.ring(x,y,21,background,3);
            c.ring(x,y,21,palette[i],1.6f);
            c.line(x,y-21,x,y-37,palette[i],1.6f);
            c.box({x-48,y-62,96,26},glass,6);
            c.num(x,y-49,memberName(i),15,ink,.5);
        } else if (sweep.spread(tick)>4) {
            c.dot(x,y,4,background);
            c.dot(x,y,3,palette[i]);
        }
    }
    if (pick>=0 && hit.over && !clean) {
        ImGui::SetTooltip("%s  /  %.2f m gap",memberName(pick).c_str(),
                          Prism::distance(group[pick].frame->truth,f.frame().truth));
        if (hit.click && io.MouseDragMaxDistanceSqr[0]<io.MouseDragThreshold*io.MouseDragThreshold) selected=pick;
    }
    if (!clean) {
        c.gradient({r.x,r.y,r.w,91},rgb(0x070b12,210),0);
        c.gradient({r.x,r.bottom()-82,r.w,82},0,rgb(0x070b12,216));
        c.icon(Icon::branch,r.x+28,r.y+28,21,orange);
        c.title(r.x+47,r.y+28,"Prism",21);
        c.num(r.x+135,r.y+28,std::format("{}   /   {}",isolated?"SOLO  "+memberName(selected):
              std::format("{} FLIGHTS",visible),stamp(tick)),16,ink);
        c.num(r.x+21,r.bottom()-29,"SPREAD",15,label);
        c.num(r.x+98,r.bottom()-29,std::format("{:.2f} m",sweep.spread(tick)),23,ink);
        if (sweep.spread(tick)>=.01) {
            const auto pair=sweep.pair(tick);
            for (int j=0;j<2;++j) {
                const int i=pair[j];
                const Rect chip{r.x+225+j*118.f,r.bottom()-45,110,32};
                ImGui::PushID(i);
                auto endpoint=target(c,chip,"Spread endpoint",true,"Select one end of the widest pair");
                if (endpoint.click) selected=i;
                c.box(chip,endpoint.over?hover:glass,6);
                c.dot(chip.x+13,chip.cy(),4,palette[i]);
                c.num(chip.x+24,chip.cy(),memberName(i),15,ink);
                endpoint.focus(c,chip);
                ImGui::PopID();
            }
        }
        c.num(r.right()-20,r.bottom()-29,isolated?"DRAG TO ORBIT    /    X TO REJOIN":
              "DRAG TO ORBIT    /    CLICK TO SELECT",14,ink,1);
        if (button(c,{r.right()-346,r.y+12,112,36},"Isolate",Icon::plane,isolated?"All flights":"Solo",
                   Style::glass,group[selected].frame,"X    Inspect the selected flight alone")) solo=!solo;
        if (button(c,{r.right()-226,r.y+12,116,36},"Trails",Icon::drift,trails?"Trails on":"Trails off",
                   Style::glass,true,"G    Past five seconds")) trails=!trails;
        if (button(c,{r.right()-103,r.y+12,38,36},"Reset Prism",Icon::reset,"",Style::glass)) view=home();
        if (button(c,{r.right()-58,r.y+12,38,36},"Full Prism",expand?Icon::minimize:Icon::maximize,"",Style::glass))
            expand=!expand;
    }
    c.unclip();
    hit.focus(c,area);
}
}
