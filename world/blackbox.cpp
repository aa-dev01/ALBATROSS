#include "blackbox.hpp"
#include <algorithm>
#include <array>
#include <numbers>

namespace albatross::panel {
namespace {
constexpr Color violet = ghost;
constexpr Color dark = rgb(0x0d1219);
constexpr Color pine = rgb(0x133331);
constexpr Color copper = rgb(0x392820);
std::string timeOf(size_t t) { return std::format("{}   /   #{}",stamp(t),t); }
const char* nameOf(unsigned bit) {
    for (auto item : switches)
        if (item.bit == bit) return item.label.data();
    return "No switches";
}
void heading(const Canvas& c, Rect r, Icon icon, const char* text) {
    c.icon(icon,r.x+29,r.y+29,20,orange);
    c.title(r.x+50,r.y+29,text,19);
}
void airframe(const Canvas& c, Rect r, const Frame& f, const Scenery& scene, const View& view,
              const Frame* variant, bool vectors, bool compact) {
    const auto& io = ImGui::GetIO();
    const auto kx = c.k*io.DisplayFramebufferScale.x, ky = c.k*io.DisplayFramebufferScale.y;
    Projection p;
    scene.flyby(f,variant,view,std::round(r.x*kx),std::round((c.h-r.bottom())*ky),
                std::round(r.w*kx),std::round(r.h*ky),&p);
    c.clip(r);
    c.gradient({r.x,r.y,r.w,96},rgb(0x070b12,210),0);
    c.gradient({r.x,r.bottom()-115,r.w,115},0,rgb(0x070b12,247));
    const std::array forces{f.aero.lift,f.aero.drag,f.aero.side};
    const Color colors[]{cyan,amber,good};
    const char* names[]{"LIFT","DRAG","SIDE"};
    const float ox = r.x+p.origin.x*r.w, oy = r.y+p.origin.y*r.h;
    for (int i=0;i<3;++i) {
        const float x = r.x+22+i*r.w/(compact?3:4);
        c.dot(x,r.bottom()-47,4,colors[i]);
        c.num(x+12,r.bottom()-47,names[i],14,label);
        c.num(x-3,r.bottom()-22,std::format("{:.1f} N",forces[i].newtons),19,ink);
        if (!vectors) continue;
        float dx = (p.tips[i].x-p.origin.x)*r.w, dy = (p.tips[i].y-p.origin.y)*r.h;
        float length = std::hypot(dx,dy);
        if (length < 6) continue;
        const float u = dx/length, v = dy/length;
        if (v < 0) length = std::min(length,(r.y+62-oy)/v);
        if (v > 0) length = std::min(length,(r.bottom()-69-oy)/v);
        const float tx = ox+length*u, ty = oy+length*v;
        const float head = std::min(12.f,length*.5f);
        c.line(ox,oy,tx,ty,background,5);
        c.line(ox,oy,tx,ty,colors[i],2.7);
        c.d->AddTriangleFilled(c.p(tx,ty),c.p(tx-head*u+head*.48f*v,ty-head*v-head*.48f*u),
                              c.p(tx-head*u-head*.48f*v,ty-head*v+head*.48f*u),colors[i]);
    }
    if (vectors && f.tick) {
        c.dot(ox,oy,6,background);
        c.ring(ox,oy,5,ink);
        c.dot(ox,oy,1.8f,ink);
    }
    if (!compact) {
        c.num(r.x+22+r.w*.75f,r.bottom()-47,"AIRSPEED",14,label);
        c.num(r.x+22+r.w*.75f,r.bottom()-22,std::format("{:.2f} m/s",f.truth.airspeed_mps),19,ink);
    }
    c.unclip();
    c.outline(r,edge);
}

void sceneView(const Canvas& c, Rect r, Session& flight, const Scenery& scene, View& view,
               const Frame* variant, BlackBox& box) {
    const auto& f = flight.frame();
    auto& vectors = box.vectors;
    const auto& io = ImGui::GetIO();
    Rect area{r.x,r.y+54,r.w,r.h-112};
    auto hit = target(c,area,"Inspect airframe",true,"Drag to orbit   /   Wheel to zoom   /   R to reset");
    if (hit.holding && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        view.azimuth = std::remainder(view.azimuth - io.MouseDelta.x*.28f/c.k,360.f);
        view.elevation = std::clamp(view.elevation+io.MouseDelta.y*.19f/c.k,-55.f,83.f);
    }
    if (hit.over && io.MouseWheel)
        view.distance = std::clamp(view.distance*std::pow(.91f,io.MouseWheel),.61f,view.flow ? 13.f : 2.4f);
    if (box.split && variant) {
        const float width=(r.w-8)/2;
        Rect left{r.x,r.y,width,r.h}, right{r.x+width+8,r.y,width,r.h};
        airframe(c,left,f,scene,view,nullptr,vectors,true);
        airframe(c,right,*variant,scene,view,nullptr,vectors,true);
        auto tag=[&](Rect view, const Frame& frame, const char* text, Color color) {
            c.box({view.x+14,view.y+59,194,33},glass,6);
            c.num(view.x+26,view.y+75,std::format("{}   {:.2f} m/s",text,frame.truth.airspeed_mps),15,color);
        };
        tag(left,f,"A  TRUE",cyan);
        tag(right,*variant,"B  TRUE",violet);
    } else airframe(c,r,f,scene,view,variant,vectors,false);
    c.clip(r);
    c.icon(Icon::wave,r.x+28,r.y+28,21,orange);
    c.title(r.x+48,r.y+28,"Black box",21);
    if (button(c,{r.x+163,r.y+11,228,36},"Seek tick",Icon::delay,timeOf(f.tick).c_str(),
               Style::glass,true,"Go to an exact sample")) {
        flight.paused=true;
        box.requested=f.tick;
        ImGui::OpenPopup("Go to tick");
    }
    ImGui::SetNextWindowPos(c.p(r.x+163,r.y+53),ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,c.p(14,12));
    if (ImGui::BeginPopup("Go to tick")) {
        ImGui::Text("Tick   0 to %zu",flight.tape().rows.size());
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(212*c.k);
        ImGui::InputScalar("##tick",ImGuiDataType_U64,&box.requested,nullptr,nullptr,
                           nullptr,ImGuiInputTextFlags_AutoSelectAll);
        bool enter=ImGui::IsKeyPressed(ImGuiKey_Enter,false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false);
        bool allowed=box.requested<=flight.tape().rows.size();
        ImGui::BeginDisabled(!allowed);
        if ((ImGui::Button("Go",c.p(96,32)) || enter) && allowed) {
            flight.seek(box.requested);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel",c.p(96,32))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    if (button(c,{r.right()-202,r.y+11,142,36},"Force overlay",Icon::wind,
               vectors?"Forces on":"Forces off",Style::glass,true,
               "JSBSim wind axes in newtons. Arrow lengths use a compressed scale."))
        vectors = !vectors;
    if (button(c,{r.right()-51,r.y+11,36,36},"Reset orbit",Icon::reset,"",Style::glass,true,"R    Reset orbit"))
        view = View{.flow=view.flow};
    c.unclip();
    if (button(c,{r.right()-328,r.y+11,116,36},"Split scenes",Icon::branch,box.split?"Overlay":"Split",
               Style::glass,variant,"X    Compare both flights at the same tick")) box.split=!box.split;
    hit.focus(c,area);
}

void spanProfile(const Canvas& c, Rect r, const Frame& f, Color color) {
    const auto& w=f.wing;
    const bool coupled=f.airspace.mask & gradient;
    const float left=r.x+21, right=r.right()-21, mid=r.y+166;
    c.num(left,r.y+82,"BODY UP   /   m/s",15,label);
    c.num(right,r.y+82,coupled?"COUPLED":"OBSERVE ONLY",15,coupled?color:muted,1);
    double range=5;
    for (double v:w.up) range=std::max(range,std::abs(v));
    c.box({left,r.y+103,right-left,125},dark,7);
    c.line(left,mid,right,mid,raised);
    for (int i=0;i<9;++i) {
        const float x=left+(i+.5f)*(right-left)/9;
        const float y=mid-45*w.up[i]/range;
        c.line(x,mid,x,y,color,12);
        c.line(x-7,y,x+7,y,ink,1.5);
        c.num(x,y+(w.up[i]<0 ? 13 : -13),std::format("{:+.2f}",w.up[i]),13,ink,.5f);
    }
    c.num(left,r.y+245,"LEFT TIP",13,muted);
    c.num(r.cx(),r.y+245,"CENTRE",13,muted,.5f);
    c.num(right,r.y+245,"RIGHT TIP",13,muted,1);
    c.line(left,r.y+266,right,r.y+266,edge);
    const auto readout=[&](int i,const char* title,double value,const char* unit) {
        const float x=left+161*i;
        c.num(x,r.y+293,title,14,label);
        c.num(x,r.y+322,std::format("{:+.2f}{}",value/rad,unit),20,i==0?color:ink);
    };
    readout(0,"AIR ROLL",w.roll,"°/s");
    readout(1,"BODY ROLL",f.truth.p_rad_s,"°/s");
    readout(2,"BANK",f.truth.roll_rad,"°");
    c.text(left,r.y+358,"Positive roll lowers the right wing.",15,muted);
}

void inspection(const Canvas& c, Rect r, Session& flight, const Trial* trial, BlackBox& box) {
    c.card(r);
    if (trial) {
        if (button(c,{r.x+192,r.y+11,40,36},"Inspect source",Icon::none,"A",
                   !box.inspectB?Style::selected:Style::plain,true,"Inspect the recorded flight"))
            box.inspectB=false;
        if (button(c,{r.x+235,r.y+11,40,36},"Inspect variant",Icon::none,"B",
                   box.inspectB?Style::selected:Style::plain,true,"Inspect the alternate flight"))
            box.inspectB=true;
    } else box.inspectB=false;
    bool electric=flight.frame().power.electric;
    bool wing=box.available & (thermals|front|gradient);
    if (electric || wing) {
        const float width=wing && electric ? 71 : 102;
        float x=r.right()-18-(width+2)*(1+int(electric)+int(wing));
        auto tab=[&](BlackBox::Page page,const char* name) {
            if (button(c,{x,r.y+11,width,36},name,Icon::none,name,
                       box.page==page?Style::selected:Style::plain)) box.show(page);
            x+=width+2;
        };
        tab(BlackBox::Probe,"Probe");
        if (electric) tab(BlackBox::Energy,"Energy");
        if (wing) tab(BlackBox::WingProfile,"Wing");
    } else c.num(r.right()-20,r.y+29,"AIRSPEED   /   m/s",15,muted,1);
    const bool energy=box.page==BlackBox::Energy;
    const bool profile=box.page==BlackBox::WingProfile;
    heading(c,r,profile ? Icon::wind : energy ? Icon::wave : Icon::delay,
            profile ? "Wing profile" : energy ? "Energy ledger" : "Signal history");
    c.line(r.x+18,r.y+56,r.right()-18,r.y+56,edge);
    const auto& tape=box.inspectB?trial->tape:flight.tape();
    if (!flight.index() || flight.index()>tape.rows.size()) {
        c.text(r.cx(),r.cy(),flight.index()?"B ended at the clearance limit.":
               "Step forward to inspect the first sample.",17,label,.5);
        return;
    }
    const auto& f=tape.rows[flight.index()-1].frame;
    if (profile) return spanProfile(c,r,f,box.inspectB?violet:cyan);
    const float left=r.x+21, right=r.right()-21;
    if (energy) {
        const auto& p = f.power;
        const double before = f.tick>1 ? tape.rows[f.tick-2].frame.power.used_wh : 0.;
        auto row = [&](int i, const char* title, std::string value, Color color) {
            float y = r.y+87+i*37;
            c.text(left,y,title,16,label);
            c.num(right,y,value,17,color,1);
        };
        row(0,"Charge remaining",std::format("{:.5f} %",100*p.charge),p.charge ? good:amber);
        row(1,"Terminal",std::format("{:.2f} V   /   {:.2f} A",p.volts,p.amps),ink);
        row(2,"Requested shaft power",std::format("{:.3f} kW",f.applied.throttle*p.ratedWatts()/1000),amber);
        row(3,"Delivered shaft power",std::format("{:.3f} kW",p.shaft_w/1000),cyan);
        row(4,"Electrical losses",std::format("{:.3f} kW",p.loss_w/1000),ink);
        row(5,"This step  /  5 ms",std::format("{:.4f} J",(p.used_wh-before)*3600),ink);
        row(6,"Total drawn",std::format("{:.5f} Wh",p.used_wh),ink);
        c.line(left,r.y+330,right,r.y+330,edge);
        c.num(left,r.y+354,std::format("{:.1f} RPM   /   {:+.1f} N",p.rpm,p.thrust_n),16,label);
        c.num(right,r.y+354,p.charge==0?"EMPTY":p.amps==155?"LIMITED":"SUPPLY",15,
              p.charge==0 || p.amps==155?amber:good,1);
        return;
    }
    // Snapshot the selected row before a click moves the session cursor.
    const auto& a = f.air;
    const auto& o = f.origin;
    const bool held = o.tick != a.sampled_at;
    float y = r.y+86;
    auto node = [&](int i, Color color, const char* name, size_t tick, bool seek) {
        y = r.y+86+88*i;
        if (i<2) c.line(left+12,y+10,left+12,y+78,raised,2);
        c.dot(left+12,y,11,soft);
        c.ring(left+12,y,11,color);
        c.num(left+12,y,std::to_string(i+1),14,color,.5);
        c.title(left+37,y,name,17);
        if (seek) {
            std::string label = std::format("{}    #{}",stamp(tick),tick);
            if (button(c,{right-210,y-17,210,34},name,Icon::rewind,label.c_str(),Style::filled,true,
                       "Seek to this stage of the selected reading")) flight.seek(tick);
        } else c.num(right,y,timeOf(tick),15,label,1);
    };
    node(0,cyan,"Physical sample",o.tick,true);
    c.num(left+37,y+32,std::format("{:.3f} true   {:+.3f} bias   {:+.3f} noise",o.truth,o.bias,o.noise),15,label);
    node(1,held?amber:cyan,held?"Frozen value":"Probe reading",a.sampled_at,true);
    c.num(left+37,y+32,std::format("{:.3f} m/s    /    held {} ms",a.speed_mps,
          (a.sampled_at-o.tick)*5),16,held?amber:label);
    node(2,a.valid?good:alert,a.valid?"Delivered":"Dropped",f.tick,false);
    c.num(left+37,y+32,std::format("{}   /   {} ms in transit",a.valid?"Valid packet":"No reading",
          (f.tick-a.sampled_at)*5),16,a.valid?label:alert);
    c.box({left,r.y+326,r.w-42,40},held?copper:pine,7);
    c.num(left+14,r.y+346,std::format("VALUE AGE   {} ms",(f.tick-o.tick)*5),15,held?amber:good);
    c.num(right-14,r.y+346,a.valid?std::format("ERROR   {:+.3f} m/s",a.speed_mps-f.truth.airspeed_mps):
          "NO DELIVERY",15,ink,1);
}

struct Metric { const char* name; const char* unit; double (*read)(const Frame&); };
constexpr Metric metrics[]{
    {"Probe", "m/s", [](const Frame& f) {return f.air.speed_mps;}},
    {"Airspeed", "m/s", [](const Frame& f) {return f.truth.airspeed_mps;}},
    {"Bank", "deg", [](const Frame& f) {return f.truth.roll_rad*180/std::numbers::pi;}},
    {"Shaft", "kW", [](const Frame& f) {return f.power.shaft_w/1000;}},
    {"Altitude", "m", [](const Frame& f) {return f.truth.altitude_m;}},
    {"Lift", "N", [](const Frame& f) {return f.aero.lift.newtons;}},
    {"Drag", "N", [](const Frame& f) {return f.aero.drag.newtons;}},
    {"Side force", "N", [](const Frame& f) {return f.aero.side.newtons;}},
    {"Energy", "Wh", [](const Frame& f) {return f.power.used_wh;}},
    {"Clearance", "m", [](const Frame& f) {return f.clearance_m;}},
    {"Left tip", "m/s", [](const Frame& f) {return f.wing.up.front();}},
    {"Right tip", "m/s", [](const Frame& f) {return f.wing.up.back();}},
    {"Air roll", "deg/s", [](const Frame& f) {return f.wing.roll*180/std::numbers::pi;}},
    {"Body roll", "deg/s", [](const Frame& f) {return f.truth.p_rad_s*180/std::numbers::pi;}},
};
std::string value(const Frame* f,int metric) {
    if (!f) return "—";
    if (!metric && !f->air.valid) return "Lost";
    return std::format("{:.2f}",metrics[metric].read(*f));
}
void traces(const Canvas& c, Rect r, Session& flight, BlackBox& box, const Trial* b) {
    c.card(r);
    const auto& a = flight.tape().rows;
    const auto index = flight.index();
    const auto* other = b && index && index<=b->tape.rows.size()?&b->tape.rows[index-1].frame:nullptr;
    const float y=r.y+30;
    auto& metric=box.metric;
    if (button(c,{r.x+16,y-18,150,36},"Plot channel",Icon::chevron,metrics[metric].name,Style::filled))
        ImGui::OpenPopup("Channels");
    if (ImGui::BeginPopup("Channels")) {
        for (size_t i=0;i<std::size(metrics);++i) {
            if ((i==3 || i==8) && !flight.frame().power.electric) continue;
            if (i>=10 && i<=12 && !(box.available & (thermals|front|gradient))) continue;
            if (ImGui::Selectable(metrics[i].name,size_t(metric)==i,0,c.p(146,28))) metric=i;
        }
        ImGui::EndPopup();
    }
    const char* windows[]{"10 s","1 s","100 ms"};
    const size_t lengths[]{10*hz,hz,hz/10};
    for (int i=0;i<3;++i)
        if (button(c,{r.right()-224+i*69,y-17,68,34},windows[i],Icon::none,windows[i],
                   box.zoom==i?Style::selected:Style::plain)) box.zoom=i;
    const auto& m=metrics[metric];
    c.num(r.x+185,y,std::format("A  {} {}",value(index?&flight.frame():nullptr,metric),m.unit),16,cyan);
    if (b) c.num(r.x+353,y,std::format("B  {} {}",value(other,metric),m.unit),16,violet);
    const size_t n=std::min(a.size(),lengths[box.zoom]+1);
    const size_t cursor=index?index-1:0;
    const Rect plot{r.x+78,r.y+69,r.w-103,r.h-112};
    const auto hit = target(c,plot,"Scrub traces");
    if (!box.dragging)
        box.left = std::min(cursor>n/2?cursor-n/2:0,a.size()-n);
    box.dragging=hit.holding;
    size_t left=std::min(box.left,a.size()-n);
    double lo=INFINITY,hi=-INFINITY;
    auto valid=[&](const Frame& f) {return metric || f.air.valid;};
    auto bounds=[&](const Frame& f) {
        if (valid(f)) { lo=std::min(lo,m.read(f)); hi=std::max(hi,m.read(f)); }
    };
    for (size_t i=left;i<left+n;++i) {
        bounds(a[i].frame);
        if (b && i<b->tape.rows.size()) bounds(b->tape.rows[i].frame);
    }
    if (!std::isfinite(lo)) {lo=0;hi=1;}
    double pad=std::max(.05,(hi-lo)*.085);
    lo-=pad; hi+=pad;
    auto px=[&](size_t i) {return plot.x+plot.w*(i-left)/std::max<size_t>(1,n-1);};
    auto py=[&](double v) {return float(plot.bottom()-plot.h*(v-lo)/(hi-lo));};
    for (int i=0;i<=4;++i) {
        auto y0=plot.y+plot.h*i*.25f;
        c.line(plot.x,y0,plot.right(),y0,edge);
        c.num(plot.x-12,y0,std::format("{:.2f}",hi-(hi-lo)*i/4),14,muted,1);
        auto j=left+(n-1)*i/4;
        if (i==0 || n>=5)
            c.num(px(j),plot.bottom()+22,stamp(j+1),14,muted,i==0?0:i==4?1:.5f);
    }
    c.clip({plot.x-4,plot.y-4,plot.w+8,plot.h+8});
    if (b) {
        for (size_t i=left;i<left+n;) {
            if (i+1<b->start || !(a[i].input.hazards & b->removed)) {++i;continue;}
            auto first=i;
            while (i<left+n && (a[i].input.hazards & b->removed)) ++i;
            c.box({px(first),plot.y,std::max(1.f,px(i-1)-px(first)),plot.h},rgb(0xff9548,20));
            c.line(px(first),plot.y,px(first),plot.bottom(),rgb(0xffb05e,120));
        }
    }
    auto trace=[&](const std::vector<Entry>& rows,Color color,float width) {
        auto flush=[&] {c.d->PathStroke(color,ImDrawFlags_None,width*c.k);};
        for (size_t i=left;i<std::min(left+n,rows.size());++i) {
            const auto& f=rows[i].frame;
            if (!valid(f)) {flush(); continue;}
            c.d->PathLineTo(c.p(px(i),py(m.read(f))));
        }
        flush();
    };
    if (b) trace(b->tape.rows,violet,3.8f);
    trace(a,cyan,1.8f);
    if (index && cursor>=left && cursor<left+n) {
        float x=px(cursor);
        c.line(x,plot.y,x,plot.bottom(),ink);
        for (auto f : {other,&flight.frame()}) if (f && valid(*f)) {
            const float yy=py(m.read(*f));
            c.dot(x,yy,5,background);
            c.dot(x,yy,3.4f,f==other?violet:cyan);
        }
    }
    if (hit.over || hit.holding) {
        const float u=std::clamp((ImGui::GetMousePos().x/c.k-plot.x)/plot.w,0.f,1.f);
        const size_t i=left+std::lround(u*(n-1));
        c.line(px(i),plot.y,px(i),plot.bottom(),amber);
        const auto* alt=b && i<b->tape.rows.size()?&b->tape.rows[i].frame:nullptr;
        ImGui::SetTooltip("%s     A  %s     B  %s    %s",timeOf(i+1).c_str(),
                          value(&a[i].frame,metric).c_str(),value(alt,metric).c_str(),m.unit);
        if (hit.holding) flight.seek(i+1);
    }
    c.unclip();
    hit.focus(c,plot);
}

bool experiment(const Canvas& c, Rect r, Session& flight, BlackBox& box) {
    c.card(r);
    heading(c,r,Icon::branch,"Compare flights");
    const auto& a=flight.tape();
    const float x=r.x+18,y=r.y,right=r.right()-18;
    bool save=false;
    if (!box.available) {
        c.text(x,y+88,"No switches were active during this recording.",17,label);
        c.text(x,y+124,"Try the frozen probe in Flights.",16,muted);
        return false;
    }
    const auto* trial=box.trial.get();
    const bool running=trial && trial->running();
    if (button(c,{right-116,y+11,116,36},"Save alternate",Icon::save,"Save B",Style::outlined,
               trial && !running,"Save the alternate as a separate recording in runs/")) save=true;
    c.line(x,y+56,right,y+56,edge);
    c.num(x,y+76,"REMOVE FROM B",14,muted);
    c.num(x+212,y+76,"START TICK",14,muted);
    if (button(c,{x,y+90,201,37},"Remove switch",Icon::chevron,nameOf(box.selected),Style::filled))
        ImGui::OpenPopup("Switch list");
    if (ImGui::BeginPopup("Switch list")) {
        for (auto item:switches) if (box.available & item.bit) {
            if (ImGui::Selectable(item.label.data(),box.selected==item.bit,0,c.p(190,29))) {
                box.selected=item.bit;
                box.trial.reset();
                box.failure.clear();
            }
        }
        ImGui::EndPopup();
    }
    const auto start=box.from==1?std::string("All ticks"):std::format("#{}",box.from);
    if (button(c,{x+210,y+90,123,37},"Set start",Icon::rewind,start.c_str(),Style::filled,true,
               "Switch between the whole recording and the current tick inclusive")) {
        box.from=box.from==1?std::max<size_t>(1,flight.index()):1;
        box.trial.reset();
        box.failure.clear();
    }
    trial=box.trial.get();
    if (button(c,{x+343,y+90,right-x-343,37},"Run trial",running?Icon::close:Icon::play,
               running?"Cancel":"Run B",Style::primary,true,
               "Replay the original stick and throttle inputs with one switch removed")) {
        if (running) box.trial.reset();
        else box.run(flight);
    }
    trial=box.trial.get();
    if (!box.failure.empty()) {
        c.clip({x,y+140,right-x,90});
        c.text(x,y+173,box.failure,16,alert);
        c.unclip();
    } else if (!trial || trial->running()) {
        c.text(x,y+171,"A   /   Recorded flight",17,cyan);
        c.text(x,y+206,std::format("B   /   Same controls without {}",nameOf(box.selected)),17,violet);
        if (trial) {
            float q=float(trial->tape.rows.size())/a.rows.size();
            c.box({x,y+237,right-x,5},raised,2);
            c.box({x,y+237,(right-x)*q,5},violet,2);
            c.num(x,y+263,std::format("REPLAYING    {:.0f}%",q*100),14,label);
        } else c.text(x,y+253,"Choose Run B to locate the first differences.",16,muted);
    } else {
        const auto i=flight.index();
        const auto* f=i && i<=trial->tape.rows.size()?&trial->tape.rows[i-1].frame:nullptr;
        c.num(x,y+152,"FIRST DIFFERENCE",14,muted);
        c.num(right,y+152,trial->stopped?std::format("B STOPPED   #{}",trial->tape.rows.size()):
              "SAME PILOT INPUTS",14,trial->stopped?amber:muted,1);
        const auto& d=trial->first;
        const size_t times[]{d.input,d.packet,d.motion};
        const char* names[]{"Switch","Packet","Motion"};
        float width=(right-x-16)/3;
        for (int j=0;j<3;++j) {
            Rect cell{x+j*(width+8),y+168,width,58};
            auto at=times[j];
            auto hit=target(c,cell,names[j],at,at?"Jump to the first changed tick":
                            "No difference over the shared interval");
            c.box(cell,hit.over?hover:soft,6);
            c.text(cell.x+12,cell.y+16,names[j],15,label);
            c.num(cell.x+12,cell.y+40,at?stamp(at):"Same",16,at?amber:good);
            if (at) c.icon(Icon::step,cell.right()-16,cell.y+17,15,amber);
            hit.focus(c,cell);
            if (hit.click) flight.seek(at);
        }
        if (f) {
            const auto& t=a.rows[i-1].frame.truth;
            const auto& u=f->truth;
            const double gap=std::hypot((t.latitude_deg-u.latitude_deg)*111320,
                                       (t.longitude_deg-u.longitude_deg)*67810,t.altitude_m-u.altitude_m);
            c.num(x,y+255,std::format("A   {:.1f} m AGL",t.agl_m),15,cyan);
            c.num(x+154,y+255,std::format("B   {:.1f} m AGL",u.agl_m),15,violet);
            c.num(right,y+255,std::format("GAP   {:.2f} m",gap),15,ink,1);
        } else c.text(x,y+255,i?"B ended at the clearance limit.":"Initial state",16,label);
    }
    return save && trial && !trial->running();
}
} // namespace

void BlackBox::open(Session& flight,bool automatic) {
    if (flight.tape().rows.empty()) return;
    *this=BlackBox{};
    active=true;
    flight.seek(flight.index());
    available=usedSwitches(flight.tape(),1);
    selected=available & gradient ? gradient : available & freeze ? freeze : available & storm ? storm :
             available & weather ? weather : available & (0u-available);
    show((available & (thermals|front|gradient)) ? WingProfile :
         flight.frame().power.electric ? Energy : Probe);
    if (automatic && selected) run(flight);
}
void BlackBox::run(Session& flight) {
    flight.paused=true;
    failure.clear();
    trial.reset();
    try {
        trial=std::make_unique<Trial>(flight.tape(),selected,from);
    } catch (const std::exception& e) { failure=e.what(); }
}
void BlackBox::update(const Tape& tape, size_t count) {
    if (!trial || !trial->running()) return;
    try {
        trial->advance(tape,count);
    } catch (const std::exception& e) { failure=e.what(); trial.reset(); }
}
bool BlackBox::draw(const Canvas& c, Session& flight, const Scenery& scene, View& view) {
    const auto* b=trial && !trial->running()?trial.get():nullptr;
    const auto i=flight.index();
    const Frame* alt=b && i && i<=b->tape.rows.size()?&b->tape.rows[i-1].frame:nullptr;
    Rect viewport{18,84,c.w-564,c.h-487};
    sceneView(c,viewport,flight,scene,view,alt,*this);
    traces(c,{18,viewport.bottom()+16,viewport.w,253},flight,*this,b);
    inspection(c,{c.w-530,84,512,384},flight,b,*this);
    return experiment(c,{c.w-530,484,512,c.h-618},flight,*this);
}
} // namespace albatross::panel
