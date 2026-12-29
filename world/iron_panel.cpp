#include "iron_panel.hpp"
#include <algorithm>
#include <limits>

namespace albatross::panel {
namespace {
using namespace iron;
constexpr Icon symbols[]{Icon::wind,Icon::horizon,Icon::drift,Icon::wave,Icon::pin,Icon::stick,Icon::board,Icon::sliders};
constexpr std::array<float,3> anchors[]{{-3.85f,1.50f,.64f},{.4f,-.5f,.06f},{0,0,.1f},
    {0,.05f,0},{0,-1.19f,1.42f},{3.59f,-.49f,.93f},{0,-.7f,-.32f},{0,1.72f,.06f}};
constexpr Color band=rgb(0xff8745,24),axisLine=rgb(0x9caec6,35);
bool supported(int d,const Session& f) {return d<Pack || f.tape().drive!=Drive::piston;}
std::string value(double x) {return std::format("{:.2f}",x);}
}
void IronPanel::inject(Session& f,bool here) {
    if (!supported(selected,f)) return;
    f.paused=true;
    if (here) {
        rack.begin[selected]=std::max(size_t(1),f.index());
        rack.mask|=1u<<selected;
    } else rack.mask^=1u<<selected;
    rack.rebuild(f.tape());
}
void IronPanel::keys(Session& f) {
    auto press=[](ImGuiKey key){return ImGui::IsKeyPressed(key,false);};
    for (int i=0;i<Count;++i) if (press(ImGuiKey(ImGuiKey_1+i))) select(i);
    if (press(ImGuiKey_UpArrow)) select((selected+Count-1)%Count);
    if (press(ImGuiKey_DownArrow)) select((selected+1)%Count);
    if (press(ImGuiKey_RightArrow)) field=(field+1)%3;
    if (press(ImGuiKey_LeftArrow)) field=(field+2)%3;
    if (press(ImGuiKey_D)) inject(f,false);
    if (press(ImGuiKey_X)) inject(f,true);
    if (press(ImGuiKey_R)) view=home();
    if (press(ImGuiKey_Z)) span=(span+1)%3;
    if (press(ImGuiKey_J)) f.seek(rack.begin[selected]);
    if (press(ImGuiKey_K)) f.seek(rack.begin[selected]+Rack::length/2);
    auto& r=rack.rows[f.index()][selected];
    if (press(ImGuiKey_G) && r.available) f.seek(r.origin);
    if (press(ImGuiKey_Space)) f.toggle();
    if (press(ImGuiKey_Period) && f.index()<f.tape().rows.size()) f.seek(f.index()+1);
    if (press(ImGuiKey_Comma) && f.index()) f.seek(f.index()-1);
}
void IronPanel::instruments(const Canvas& c,Rect r,Session& f) {
    c.card(r);
    float a=r.x+18,b=r.right()-18;
    c.title(a,r.y+29,"Instrument rack",20);
    c.num(b,r.y+29,"1 – 8",14,muted,1);
    float height=(r.h-121)/int(Count);
    for (int i=0;i<Count;++i) {
        const auto& d=devices[i];
        const auto& sample=rack.rows[f.index()][i];
        Rect row{r.x+8,r.y+56+i*height,r.w-16,height-3};
        const bool present=supported(i,f),active=rack.active(i,f.index()),armed=rack.mask&(1u<<i);
        auto hit=target(c,row,d.name,true,d.effect);
        if (hit.click) select(i);
        bool chosen=i==selected;
        if (chosen || hit.over) c.box(row,chosen?raised:hover,7);
        if (chosen) c.box({row.x,row.y+7,3,row.h-14},orange,2);
        float y=row.cy();
        c.icon(symbols[i],a+17,y,20,!present?muted:active?amber:chosen?ink:label);
        c.title(a+40,y-11,d.name,17,present?ink:muted);
        bool coupled=i==Motor && sample.value!=sample.reference && !active;
        c.text(a+40,y+12,!present?"Electric only":active?d.fault:coupled?"Battery effect":armed?"Scheduled":"Baseline",14,
               active || coupled?amber:armed?cyan:muted);
        c.num(b-5,y-11,!present?"—":!sample.valid && sample.fault?"No fix":!sample.available?"Warmup":
              value(sample.value[0])+" "+d.units[0],15,!sample.valid?muted:active?amber:ink,1);
        c.num(b-5,y+12,std::format("{} Hz",hz/d.period),13,muted,1);
        hit.focus(c,row);
    }
    float y=r.bottom()-31;
    if (button(c,{a,y-18,164,36},"Clear injections",Icon::close,"All off",Style::outlined,rack.mask!=0,
               "Remove every bench fault, preserving their start times")) {
        f.paused=true; rack.mask=0; rack.rebuild(f.tape());
    }
    if (button(c,{b-164,y-18,164,36},"Restore bench",Icon::reset,"Restore",Style::filled,true,
               "Reset fault schedule, scope and camera")) {
        f.paused=true; rack=Rack(f.tape()); select(Pitot); span=0; view=home();
    }
}
void IronPanel::model(const Canvas& c,Rect r,Session& f,const Scenery& scene) {
    auto& io=ImGui::GetIO();
    Rect area{r.x,r.y+54,r.w,r.h-134};
    auto hit=target(c,area,"Rig orbit",true,"Drag to orbit   /   Wheel to zoom   /   R to reset");
    if (hit.holding && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        view.azimuth=std::remainder(view.azimuth-io.MouseDelta.x*.33f/c.k,360.f);
        view.elevation=std::clamp(view.elevation+io.MouseDelta.y*.24f/c.k,16.f,84.f);
    }
    if (hit.over) view.distance=std::clamp(view.distance*std::pow(.91f,io.MouseWheel),.68f,1.8f);
    float sx=c.k*io.DisplayFramebufferScale.x,sy=c.k*io.DisplayFramebufferScale.y;
    auto surface=f.frame().applied;
    const auto now=f.index();
    auto& row=rack.rows[now];
    if (row[Servo].available) surface.roll=row[Servo].value[0]/100;
    auto pt=scene.bench(view,surface,anchors[selected],std::round(r.x*sx),std::round((c.h-r.bottom())*sy),
                        std::round(r.w*sx),std::round(r.h*sy));
    c.clip(r);
    auto& data=row[selected];
    const auto& d=devices[selected];
    bool supportedHere=supported(selected,f);
    bool active=rack.active(selected,f.index());
    float a=r.x+23,y=r.y+30;
    c.gradient({r.x,r.y,r.w,100},rgb(0x080e17,216),0);
    c.gradient({r.x,r.bottom()-117,r.w,117},0,rgb(0x070b12,251));
    c.icon(symbols[selected],a+10,y,22,orange);
    c.title(a+35,y,d.name,22);
    c.num(a+216,y,std::format("{} Hz   /   {} ms delay",hz/d.period,d.delay*5),15,label);
    if (button(c,{r.right()-61,y-17,39,35},"Home rig",Icon::reset,"",Style::glass,true,"R    Reset view")) view=home();
    if (button(c,{r.right()-221,y-17,151,35},"Jump fault",Icon::step,"Fault window",Style::glass,
               supportedHere && rack.begin[selected]<rack.rows.size(),"K    Jump to the middle of the test window"))
        f.seek(rack.begin[selected]+Rack::length/2);
    float px=r.x+r.w*pt.x,py=r.y+r.h*pt.y;
    Color signal=active?amber:cyan;
    if (area.x<px && px<area.right() && area.y<py && py<r.bottom()-45) {
        float side=px<r.cx()?-1:1;
        if (px<r.x+210 || px>r.right()-210) side=-side;
        float lx=px+side*64,ly=std::clamp(py-121,area.y+19,area.bottom()-20);
        c.line(px,py,lx,ly,signal,1.4);
        c.line(lx,ly,lx+side*23,ly,signal,1.4);
        c.ring(px,py,12,signal,2);
        c.dot(px,py,6,background);
        c.dot(px,py,3.8,signal);
        float tag=lx+side*85;
        c.box({tag-62,ly-15,124,30},glass,5);
        c.num(tag,ly,!supportedHere?"OFFLINE":!data.valid && data.fault?"NO FIX":!data.available?"WARMUP":
              active?"INJECTING":data.fault?"DELAYED":"TRACKING",15,signal,.5);
    }
    for (int i=0;i<3;++i) {
        Rect tile{a-9+i*197,r.bottom()-77,185,69};
        auto tap=target(c,tile,d.fields[i],true,"Select this component for the scope");
        if (tap.click) field=i;
        if (tap.over) c.box(tile,glass,6);
        if (field==i) c.box({tile.x+8,tile.bottom()-2,153,2},signal);
        c.text(tile.x+9,tile.y+13,d.fields[i],15,field==i?signal:label);
        c.num(tile.x+9,tile.y+42,data.available?value(data.value[i])+" "+d.units[i]:"—",19,
              data.valid?ink:muted);
        tap.focus(c,tile);
    }
    float b=r.right()-23;
    auto age=[&](size_t time){return data.available?std::format("{} ms",(now-time)*5):"—";};
    c.text(b-188,r.bottom()-62,"Sample age",15,label,1);
    c.num(b-188,r.bottom()-35,age(data.sampled),19,ink,1);
    Rect jump{b-151,r.bottom()-77,151,66};
    auto go=target(c,jump,"Trace origin",data.available,"G    Jump to the source tick");
    if (go.over) c.box(jump,glass,7);
    c.text(b-7,r.bottom()-62,selected==Pitot?"Total port age":"Origin age",15,label,1);
    c.num(b-7,r.bottom()-35,age(data.origin),19,data.origin!=data.sampled?amber:cyan,1);
    if (go.click) f.seek(data.origin);
    go.focus(c,jump);
    c.unclip();
    c.outline(r,edge);
}
void IronPanel::chart(const Canvas& c,Rect r,Session& f) {
    c.card(r);
    const auto& d=devices[selected];
    float left=r.x+94,right=r.right()-34,top=r.y+72,base=r.bottom()-35;
    c.title(r.x+22,r.y+29,d.fields[field],19);
    c.num(r.x+167,r.y+29,d.units[field],15,muted);
    c.dot(r.x+257,r.y+29,4,cyan); c.text(r.x+270,r.y+29,"Reference",16,label);
    c.dot(r.x+392,r.y+29,4,amber); c.text(r.x+405,r.y+29,"Bench",16,label);
    if (button(c,{r.right()-146,r.y+11,125,36},"Scope span",Icon::chart,
               span==0?"10 s":span==1?"500 ms":"Full",Style::filled,true,"Z    Cycle scope span"))
        span=(span+1)%3;
    if (!supported(selected,f)) {
        c.text(r.cx(),r.cy(),"Open an electric recording to inspect this system.",18,label,.5);
        return;
    }
    size_t n=rack.rows.size()-1;
    auto width=std::min(n,span==0?size_t(10*hz):span==1?size_t(hz/2):n);
    size_t first=std::min(n-width,f.index()>width/2?f.index()-width/2:0);
    size_t end=first+width;
    auto x=[&](size_t t){return left+float(double(t-first)/width)*(right-left);};
    double lo=std::numeric_limits<double>::max(),hi=-lo;
    auto include=[&](double v){lo=std::min(lo,v); hi=std::max(hi,v);};
    for (size_t t=std::max(first,size_t(1));t<=end;++t) {
        const auto& s=rack.rows[t][selected];
        include(s.reference[field]);
        if (s.available) include(s.value[field]);
    }
    double margin=std::max(.02,(hi-lo)*.085);
    lo-=margin; hi+=margin;
    auto y=[&](double v){return base-float((v-lo)/(hi-lo))*(base-top);};
    if (rack.mask&(1u<<selected)) {
        auto start=std::clamp(rack.begin[selected],first,end);
        auto stop=std::clamp(rack.begin[selected]+Rack::length,first,end);
        c.box({x(start),top,x(stop)-x(start),base-top},band);
        if (stop>start) c.line(x(start),top,x(stop),top,orange,2);
    }
    for (int i=0;i<=4;++i) {
        double v=std::lerp(lo,hi,i*.25);
        c.line(left,y(v),right,y(v),axisLine);
        c.num(left-10,y(v),std::format("{:.{}f}",v,hi-lo>10?0:2),14,muted,1);
    }
    for (int i=0;i<=5;++i) {
        if (width<5 && i && i!=5) continue;
        auto t=first+width*i/5;
        c.line(x(t),top,x(t),base,axisLine);
        c.num(x(t),base+17,std::format("{:.{}f} s",t*dt,width<10?3:2),13,muted,i==0?0:i==5?1:.5f);
    }
    // Preserve individual edges and packet gaps. Draw in chunks to keep
    // vertex counts small even when a whole minute is displayed.
    c.clip({left,top,right-left,base-top});
    for (bool bench:{false,true}) {
        auto color=bench?amber:cyan;
        bool connected=false;
        for (size_t i=std::max(size_t(1),first);i<=end;++i) {
            const auto& s=rack.rows[i][selected];
            if (bench && !s.valid) { connected=false; continue; }
            double v=bench?s.value[field]:s.reference[field];
            if (connected) {
                const auto& prev=rack.rows[i-1][selected];
                if (bench && d.period>1) c.d->PathLineTo(c.p(x(i),y(prev.value[field])));
            }
            c.d->PathLineTo(c.p(x(i),y(v)));
            connected=true;
            bool finish=i==end || (bench && !rack.rows[i+1][selected].valid);
            if (finish || i%512==0) {
                c.d->PathStroke(color,0,c.k*(bench?1.9f:1.55f));
                if (!finish) c.d->PathLineTo(c.p(x(i),y(v)));
            }
        }
    }
    c.unclip();
    float at=x(f.index());
    c.line(at,top-6,at,base,ink,1.5);
    c.dot(at,top-6,4,ink);
    auto& s=rack.rows[f.index()][selected];
    if (s.valid) {
        c.dot(at,y(s.value[field]),4,amber);
        c.num(r.right()-172,r.y+29,std::format("Δ  {:+.2f} {}",s.value[field]-s.reference[field],d.units[field]),16,ink,1);
    } else c.num(r.right()-172,r.y+29,s.fault?"NO FIX":"WARMUP",15,amber,1);
    Rect plot{left,top,right-left,base-top};
    auto hit=target(c,plot,"Scrub instrument",true);
    if (hit.over || hit.holding) {
        auto tick=first+size_t(std::lround(width*std::clamp((ImGui::GetMousePos().x/c.k-left)/plot.w,0.f,1.f)));
        const auto& measure=rack.rows[tick][selected];
        c.line(x(tick),top,x(tick),base,label);
        ImGui::SetTooltip("Tick %zu    %.3f s\nReference   %s\nBench       %s",tick,tick*dt,
            tick?value(measure.reference[field]).c_str():"—",measure.valid?value(measure.value[field]).c_str():"—");
        if (hit.click) f.seek(tick);
    }
    hit.focus(c,plot);
}
bool IronPanel::draw(const Canvas& c,Session& f,const Scenery& scene) {
    c.box({0,0,c.w,68},surface);
    c.icon(Icon::board,36,34,25,orange);
    c.title(63,34,"Iron Bird",24);
    c.line(185,19,185,49,raised);
    c.num(209,34,"REPLAY BENCH   /   200 Hz",15,label);
    auto& d=devices[selected];
    bool enabled=rack.mask&(1u<<selected),present=supported(selected,f);
    float a=c.w-950;
    c.title(a,24,d.fault,17,enabled?amber:ink);
    c.num(a+189,24,std::format("{:.2f} – {:.2f} s",rack.begin[selected]*dt,
          (rack.begin[selected]+Rack::length)*dt),15,enabled?amber:muted);
    c.text(a,46,d.effect,15,label);
    if (button(c,{c.w-525,13,140,42},"Switch injection",enabled?Icon::check:Icon::add,
               enabled?"Fault on":"Fault off",enabled?Style::selected:Style::outlined,present,
               "D    Toggle this five-second fault window")) inject(f,false);
    if (button(c,{c.w-375,13,178,42},"Inject at cursor",Icon::pin,"Start here",Style::outlined,present,
               "X    Move this fault to the cursor and enable it for five seconds")) inject(f,true);
    if (button(c,{c.w-186,13,167,42},"Return to deck",Icon::back,"Flight deck",Style::filled,true,
               "Esc    Leave the bench and discard the test setup")) return false;
    instruments(c,{c.w-399,84,381,c.h-218},f);
    model(c,{18,84,c.w-435,c.h-508},f,scene);
    chart(c,{18,c.h-408,c.w-435,274},f);
    return true;
}
} // namespace albatross::panel
