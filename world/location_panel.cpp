#include "listener.hpp"
#include "environment.hpp"
#include <algorithm>

namespace albatross::panel {
namespace {
constexpr Color channels[]{amber,cyan,ghost,good,rgb(0xff889e)};
constexpr Color mapWash=rgb(0x06121e,142), grid=rgb(0xb9e8ff,32);
constexpr Color glow=rgb(0x77edff,50);
}
void Listener::locate(Session& f) {
    f.paused=true;
    locating=true;
    clean=skew=revealed=ignoreWind=closeup=false;
    for (int i=0;i<5;++i) {
        const auto& samples=post.mics[i].samples;
        marks[i]=locator::detect(samples);
        if (!marks[i].valid()) continue;
        const auto start=size_t(std::llround(marks[i].time*Sound::rate))-3600;
        auto& peaks=snippets[i];
        peaks.fill(0);
        for (size_t j=0;j<7200;++j) {
            auto& peak=peaks[j*peaks.size()/7200];
            peak=std::max(peak,std::abs(samples[start+j]));
        }
        float scale=19/std::max(1e-6f,*std::max_element(peaks.begin(),peaks.end()));
        for (auto& v:peaks) v=std::max(.45f,v*scale);
    }
    refit();
}
void Listener::refit() {
    running=false;
    offset=duration=0;
    observed=marks;
    if (skew) observed[1].time+=.020;
    fix=locator::solve(observed,ignoreWind?0:post.eastWind,ignoreWind?0:post.northWind);
    if (fix.valid)
        for (auto m:observed) duration=std::max(duration,m.time-fix.time);
}
void Listener::reverse() {
    if (!fix.valid) return;
    if (!offset) offset=duration;
    running=!running;
}
void Listener::goToFix(Session& f) {
    if (!fix.valid) return;
    f.seek(size_t(std::llround(fix.time*hz)));
    running=locating=false;
}

void Listener::map(const Canvas& c,Rect r,const Session& f,unsigned aerial) {
    c.clip(r);
    c.box(r,background);
    const bool zoomed=closeup && fix.valid;
    const double east=zoomed?fix.east:100,north=zoomed?fix.north:-110;
    const float k=std::min(r.h/2180.f,r.w/3140.f)*(zoomed?34:1);
    auto x=[&](double v){return float(r.cx()+k*(v-east));};
    auto y=[&](double v){return float(r.cy()-k*(v-north));};
    c.d->AddImage(ImTextureID(aerial),c.p(x(-3073.15),y(3073.15)),c.p(x(3073.15),y(-3073.15)));
    c.box(r,mapWash);
    int spacing=zoomed?10:250;
    for (int i=-3100/spacing;i<=3100/spacing;++i) {
        float a=x(i*spacing),b=y(i*spacing);
        if (a>=r.x && a<=r.right()) c.line(a,r.y,a,r.bottom(),grid);
        if (b>=r.y && b<=r.bottom()) c.line(r.x,b,r.right(),b,grid);
    }
    // Intersect each back-propagated sphere with the fitted altitude.
    // The full circle can be many screen widths in the close-up.
    if (fix.valid) for (int i=0;i<5;++i) {
        const auto& s=post.mics[i].site;
        double age=observed[i].time-fix.time-offset;
        double z=fix.altitude-s.altitude;
        if (age*post.c<=std::abs(z)) continue;
        float radius=k*std::sqrt(std::pow(age*post.c,2)-z*z);
        float a=x(s.east-(ignoreWind?0:post.eastWind)*age);
        float b=y(s.north-(ignoreWind?0:post.northWind)*age);
        int segments=std::clamp(int(7*std::sqrt(radius)),80,1400);
        auto color=channels[i];
        c.d->AddCircle(c.p(a,b),radius*c.k,(color&0xffffff)|IM_COL32(0,0,0,34),segments,8*c.k);
        c.d->AddCircle(c.p(a,b),radius*c.k,color,segments,1.8*c.k);
    }
    if (!zoomed) for (int i=0;i<5;++i) {
        const auto& s=post.mics[i].site;
        float a=x(s.east),b=y(s.north);
        c.dot(a,b,11,glass);
        c.ring(a,b,8,channels[i],2);
        c.dot(a,b,3,channels[i]);
        float tx=a+(i==1?-105:14);
        c.box({tx,b-14,91,28},glass,5);
        c.num(tx+45,b,std::format("M{} {}",i+1,s.name),14,channels[i],.5f);
    }
    if (revealed && post.cutoff && fix.valid) {
        const auto& tape=f.tape().rows;
        auto& truth=tape[post.cutoff-1].frame.truth;
        float a=x(berlin::east(truth)),b=y(berlin::north(truth));
        for (size_t j=5;j<tape.size();j+=5) {
            auto& prev=tape[j-5].frame.truth;
            auto& next=tape[j].frame.truth;
            c.line(x(berlin::east(prev)),y(berlin::north(prev)),
                   x(berlin::east(next)),y(berlin::north(next)),ink,2);
        }
        c.dot(a,b,5,orange);
        c.ring(a,b,12,orange,3);
        c.line(a,b,x(fix.east),y(fix.north),orange,2);
        // A tight overhead intersection can hide a large vertical error.
        float left=r.x+21,top=r.y+60;
        c.box({left,top,268,131},rgb(0x0b111a,233),8);
        c.num(left+16,top+24,"POSITION ERROR",14,label);
        double lateral=std::hypot(fix.east-berlin::east(truth),fix.north-berlin::north(truth));
        double vertical=fix.altitude-truth.altitude_m;
        for (int j=0;j<2;++j) {
            float row=top+52+j*42;
            double value=j?vertical:lateral;
            c.text(left+16,row,j?"Vertical":"Horizontal",16,ink);
            c.num(left+252,row,j?std::format("{:+.3f} m",value):std::format("{:.3f} m",value),16,ink,1);
            c.box({left+16,row+15,236,4},raised,2);
            c.box({left+16,row+15,float(236*std::abs(value)/std::max(20.,std::hypot(lateral,vertical))),4},
                  j?amber:cyan,2);
        }
    }
    if (fix.valid && !offset) {
        float a=x(fix.east),b=y(fix.north);
        c.dot(a,b,26,glow);
        c.ring(a,b,18,ink,1.8);
        for (int i:{-1,1}) {
            c.line(a+i*10,b,a+i*30,b,ink,2);
            c.line(a,b+i*10,a,b+i*30,ink,2);
        }
        c.dot(a,b,3,ink);
        c.box({a+22,b-53,109,29},glass,5);
        c.num(a+76,b-39,"ESTIMATE",15,ink,.5);
    }
    c.gradient({r.x,r.y,r.w,90},rgb(0x060c14,225),0);
    c.gradient({r.x,r.bottom()-90,r.w,90},0,rgb(0x060c14,230));
    c.num(r.x+22,r.y+29,zoomed?"DETAIL   /   NORTH UP":"TEMPELHOF   /   NORTH UP",15,ink);
    if (fix.valid) c.num(r.right()-22,r.y+29,std::format("SLICE   {:.2f} m ASL",fix.altitude),15,ink,1);
    float base=r.bottom()-26;
    c.line(r.x+22,base,r.x+22+k*spacing,base,ink,3);
    c.num(r.x+34+k*spacing,base,std::format("{} m",spacing),15,ink);
    if (revealed && post.cutoff && fix.valid) {
        c.dot(r.right()-196,base,5,orange);
        c.text(r.right()-183,base,"Recorded power cut",16,ink);
    }
    if (!fix.valid) {
        c.box({r.cx()-240,r.cy()-54,480,108},background,10);
        c.title(r.cx(),r.cy()-17,"No consistent source",23,ink,.5);
        c.text(r.cx(),r.cy()+19,"Try an electric flight with a complete power cut.",17,label,.5);
    }
    c.unclip();
    c.outline(r,edge);
}

void Listener::locationPanel(const Canvas& c,Session& f,unsigned aerial) {
    if (running) {
        offset=std::max(0.,offset-ImGui::GetIO().DeltaTime*.75);
        if (!offset) running=false;
    }
    c.box({0,0,c.w,68},surface);
    c.icon(Icon::wave,36,34,26,orange);
    c.title(62,34,"Backtrace",25);
    c.line(203,20,203,48,raised);
    c.text(226,34,"Locate a power cut by sound",18,label);
    if (button(c,{c.w-489,13,137,42},"Detail",Icon::maximize,closeup?"Full field":"Zoom in",
               Style::outlined,fix.valid,"Z    Zoom around the estimated source")) closeup=!closeup;
    if (button(c,{c.w-342,13,168,42},"Truth",Icon::plane,revealed?"Hide flight":"Reveal flight",
               Style::primary,post.cutoff && fix.valid,"R    Compare with the recorded position")) revealed=!revealed;
    if (button(c,{c.w-164,13,146,42},"Return",Icon::back,"Listening",Style::outlined,true,
               "Esc    Return to Listening Post")) locating=false;
    Rect field{18,84,c.w-476,c.h-203};
    map(c,field,f,aerial);
    Rect panel{field.right()+16,field.y,424,field.h};
    c.card(panel);
    float a=panel.x+20,b=panel.right()-20,y=panel.y;
    c.icon(Icon::wave,a+10,y+29,21,orange);
    c.title(a+31,y+29,"Signal arrivals",20);
    c.num(b,y+29,"±75 ms",15,muted,1);
    c.line(a,y+55,b,y+55,edge);
    for (int i=0;i<5;++i) {
        const auto& m=post.mics[i];
        const float mid=y+88+60*i;
        const auto color=channels[i];
        c.num(a,mid,std::format("M{}",i+1),16,color);
        c.text(a+33,mid,m.site.name,16,label);
        c.num(b,mid,marks[i].valid()?std::format("{:.5f} s",observed[i].time):"No mark",16,
              i==1 && skew?amber:ink,1);
        if (marks[i].valid()) {
            const auto& peaks=snippets[i];
            const int w=peaks.size();
            float left=a+116;
            for (int j=0;j<w;++j) {
                float v=peaks[j];
                c.line(left+j,mid-v,left+j,mid+v,color);
            }
            c.line(left+w/2,mid-23,left+w/2,mid+23,ink,1.6);
        }
        c.line(a,mid+30,b,mid+30,edge);
    }
    if (button(c,{a,y+377,188,40},"Clock skew",Icon::delay,skew?"M2   +20 ms":"M2   +0 ms",
               skew?Style::selected:Style::outlined,true,"D    Add 20 ms to the Infield clock")) {
        skew=!skew;
        refit();
    }
    if (button(c,{b-184,y+377,184,40},"Fit wind",Icon::wind,ignoreWind||!post.eastWind?"Fit still air":"Fit wind",
               ignoreWind?Style::selected:Style::outlined,post.eastWind,
               "W    Change the assumed wind without changing the signals")) {
        ignoreWind=!ignoreWind;
        refit();
    }
    c.num(a,y+456,"ESTIMATED EMISSION",15,muted);
    c.num(b,y+456,"TIME RESIDUAL",15,muted,1);
    c.num(a,y+491,fix.valid?std::format("{:.5f} s",fix.time):"—",26,ink);
    c.num(b,y+491,fix.valid?std::format("{:.3f} ms",fix.rms*1000):"—",22,fix.rms>.001?amber:cyan,1);
    for (int i=0;i<3;++i) {
        const char* labels[]{"EAST","NORTH","ALTITUDE"};
        double value[]{fix.east,fix.north,fix.altitude};
        c.num(a+134*i,y+539,labels[i],14,muted);
        c.num(a+134*i,y+569,fix.valid?std::format("{:.2f} m",value[i]):"—",17,ink);
    }
    float bottom=panel.bottom()-56;
    c.box({a-4,bottom-39,b-a+8,78},soft,7);
    if (revealed && post.cutoff && fix.valid) {
        const auto& t=f.tape().rows[post.cutoff-1].frame.truth;
        double error=std::hypot(fix.east-berlin::east(t),fix.north-berlin::north(t),fix.altitude-t.altitude_m);
        c.text(a+12,bottom-15,"3D position error",16,label);
        c.num(b-12,bottom-15,std::format("{:.3f} m",error),20,orange,1);
        c.text(a+12,bottom+15,"Emission time error",16,label);
        c.num(b-12,bottom+15,std::format("{:+.3f} ms",(fix.time-post.cutoff*dt)*1000),17,ink,1);
    } else {
        c.title(a+12,bottom-14,"Five microphones, one event",17);
        c.text(a+12,bottom+14,"The solver reads audio and station geometry.",16,label);
    }
    Rect bar{18,c.h-103,c.w-36,85};
    c.card(bar);
    if (button(c,{bar.x+18,bar.y+20,169,45},"Reverse",running?Icon::pause:Icon::rewind,
               running?"Pause":"Trace back",Style::filled,fix.valid,"Space    Reverse the sound paths")) reverse();
    Rect axis{bar.x+213,bar.y+14,bar.w-626,56};
    auto hit=target(c,axis,"Reverse time",fix.valid,"Scrub from the last arrival to the estimated event");
    if (hit.holding) {
        offset=duration*std::clamp((axis.right()-ImGui::GetMousePos().x/c.k)/axis.w,0.f,1.f);
        running=false;
    }
    if (fix.valid) {
        float cursor=axis.right()-axis.w*offset/duration;
        c.box({axis.x,axis.y+15,axis.w,4},raised,2);
        c.box({axis.x,axis.y+15,cursor-axis.x,4},cyan,2);
        for (int i=0;i<5;++i) c.dot(axis.right()-axis.w*(observed[i].time-fix.time)/duration,axis.y+17,4,channels[i]);
        c.dot(cursor,axis.y+17,7,ink);
        c.num(axis.x,axis.y+42,"LAST ARRIVAL",13,muted);
        c.num(axis.right(),axis.y+42,"SOURCE",13,muted,1);
        c.num(bar.right()-209,bar.cy(),std::format("{:.5f} s",fix.time+offset),20,ink,1);
    }
    hit.focus(c,axis);
    if (button(c,{bar.right()-184,bar.y+20,166,45},"Seek estimate",Icon::step,"Go to estimate",
               Style::outlined,fix.valid,"J    Seek to the estimated emission in Listening Post")) goToFix(f);
}
} // namespace albatross::panel
