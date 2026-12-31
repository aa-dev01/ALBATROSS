#include "tern_observer.hpp"
#include "session.hpp"
#include "environment.hpp"
#include "sound.hpp"
#include "investigation.hpp"
#include "prism.hpp"
#include "acoustics.hpp"
#include "locator.hpp"
#include "iron.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace albatross;
void require(bool ok, const char* cause) {
    if (!ok) throw std::runtime_error(cause);
}

void checkEnvironment() {
    using namespace berlin;
    require(std::abs(ground(0,0)-47.81) < 1e-8, "wrong Berlin grid centre");
    require(ground(span,0) == datum && ground(-5000,0) == datum, "outside terrain");
    require(surface(0,0) == ground(0,0), "roof on the runway");
    // Inside a 29.5 m roof triangle on the terminal. Check the draped
    // roof plane at the centroid independently of the point lookup.
    const double roof = 29.5 + (ground(-1002.625,607.25) + ground(-1019,623.25) +
                                ground(-1000.25,620.125))/3;
    require(std::abs(surface(-1007.2916666666666,616.875)-roof) < .001, "terminal roof mismatch");
    const auto here = field(0,0,350,2,17,true);
    auto distance = [](Wind x, Wind y) {
        return std::hypot(x.east_mps-y.east_mps,x.north_mps-y.north_mps,x.down_mps-y.down_mps);
    };
    require(distance(here,field(0,0,350,2,17,true))==0, "field changed on second query");
    require(distance(here,field(.001,0,350,2,17,true))<.001, "spatial discontinuity");
    require(distance(here,field(0,0,350,2+dt,17,true))<.01, "temporal discontinuity");
    require(distance(here,field(0,0,350,2,18,true))>.01, "field ignored seed");
    require(distance({},field(0,0,ground(0,0),2,17,true))==0, "wind through ground");
    const auto terminal = field(-970,625,78,2,17,true);
    require(distance(terminal,field(-970,625,78,2,17,false))>.25, "missing urban influence");
    World city(17), calm(17);
    Input pilot;
    pilot.hazards = relief | weather;
    const auto start = city.frame().truth;
    const auto expected = field(east(start),north(start),start.altitude_m,0,17,true);
    auto first = city.advance(pilot);
    require(first.terrain && std::abs(first.truth.agl_m-302.19)<.05, "AGL not using ground");
    require(distance(first.wind,expected)==0, "wrong field time");
    require(std::abs(first.truth.airspeed_mps-calm.advance({}).truth.airspeed_mps)>1, "wind ignored");
    auto plain = city.advance({});
    require(!plain.terrain && distance(plain.wind,{})==0 &&
            std::abs(plain.truth.altitude_m-plain.truth.agl_m-datum)<.01, "failed to restore flat field");
    Session flight({17,{}});
    flight.pilot.hazards = weather | relief | gust | noise;
    for (int i=0; i<500; ++i) flight.step();
    flight.seek(230);
    flight.takeOver();
    for (int i=230; i<500; ++i) {
        flight.step();
        require(encode(flight.tape().rows[i])==encode(flight.ghost()[i]), "field branch drift");
    }
    // Constant manual input. Confirm that the last clear sample survives
    // and no new steps are appended after entering low-clearance review.
    Session low({17,{}});
    low.pilot.hazards = relief | weather;
    low.pilot.command.roll = .2;
    low.pilot.command.throttle = 0;
    low.toggle();
    for (int i=0; i<6000 && !low.paused; ++i) low.step();
    require(low.replaying() && low.paused && low.index() > 1 && low.frame().clearance_m < 1 &&
            low.tape().rows[low.index()-2].frame.clearance_m >= 1, "missed low-clearance boundary");
    const auto last = low.index();
    low.step();
    require(low.index() == last, "advanced below clearance limit");
}

void checkTempest() {
    Power pack;
    pack.start(Drive::electric);
    require(pack.supply(0) == 0 && pack.charge == 1 && pack.used_wh == 0, "idle pack drained");
    require(std::abs(pack.supply(1)-1) < 1e-12 && pack.amps < 155, "charged pack limited");
    World full(17, Drive::electric);
    Input pilot;
    pilot.hazards = storm;
    const auto wet = full.advance(pilot);
    require(wet.cell.active && wet.power.charge > .99, "manual electric start");
    require(!full.advance({}).cell.active, "cell remained after switch off");
    const auto core = stormAt(-650,-150,350,0,demoSeed);
    const auto outside = stormAt(2000,0,350,0,demoSeed);
    require(wet.cell.east != core.east && wet.cell.north != core.north, "storm ignored seed");
    require(core.rain == 1 && core.cloud == 1 && core.wind.down_mps > 0 &&
            outside.rain == 0 && outside.cloud == 0 && outside.wind.down_mps == 0, "storm extent");
    require(stormAt(-650,-150,350,8.4,demoSeed).flash == 1 && core.flash == 0, "flash timing");

    Tape tape{26061948, {}, Drive::reserve};
    World world(tape.seed, tape.drive);
    recordDemo(tape, world);
    require(tape.rows.size() == 60*hz, "short reserve flight");
    double charge = .043, energy = 0;
    size_t empty = 0;
    for (const auto& entry : tape.rows) {
        const auto& f = entry.frame;
        const auto& p = f.power;
        require(p.charge >= 0 && p.charge <= charge && p.amps >= 0 && p.amps <= 155 &&
                p.loss_w >= 0 && p.shaft_w >= 0, "invalid battery limits");
        require(std::abs((charge-p.charge)*36*3600-p.amps*dt) < 1e-10, "charge balance");
        require(std::abs((p.used_wh-energy)*3600-(p.shaft_w+p.loss_w)*dt) < 1e-8, "energy balance");
        if (empty) require(p.amps == 0 && p.shaft_w == 0 && p.used_wh == energy, "empty pack ran");
        if (charge > 0 && p.charge == 0) empty = f.tick;
        charge = p.charge;
        energy = p.used_wh;
    }
    const auto& high = tape.rows[13*hz-1].frame;
    require(high.applied.throttle == 1 && high.power.amps == 155 &&
            high.power.shaft_w > 37000 && high.power.shaft_w < 38000, "missing current limit");
    require(empty == 8945 && tape.rows[empty-1].frame.power.shaft_w > 0, "last partial step");
    const auto& off = tape.rows[empty].frame.power;
    const auto& end = tape.rows.back().frame.power;
    require(off.rpm > 1700 && off.thrust_n > 0 && end.rpm < off.rpm &&
            end.rpm > 0 && end.thrust_n < 0, "propeller failed to windmill");

    Frame engine{};
    engine.power = high.power;
    std::array<float, 4096> left, right, repeat;
    Sound{}.mix(engine, 90, 1, left);
    Sound{}.mix(engine, -90, 1, right);
    Sound{}.mix(engine, 90, 1, repeat);
    require(left == repeat && left != right, "audio repeat or orbit");
    for (size_t i = 0; i < left.size(); ++i)
        require(std::abs(left[i]) < 1 && left[i] == right[i^1], "stereo mirror or clipping");

    Session replay(std::move(tape));
    replay.seek(empty-45);
    replay.takeOver();
    for (size_t i = replay.index(); i < empty+15; ++i) {
        replay.step();
        require(encode(replay.tape().rows[i]) == encode(replay.ghost()[i]), "battery branch drift");
    }
}

void checkBlackBox() {
    Tape demo{demoSeed,{}};
    World world(demo.seed);
    recordDemo(demo,world);
    const auto& row=demo.rows.at(2599).frame;
    const auto& air=row.air;
    const auto& source=row.origin;
    require(source.tick==2000 && air.sampled_at==2592 && air.valid,"lost physical sample");
    require(source.truth==demo.rows[1999].frame.truth.airspeed_mps &&
            source.bias==demo.rows[1999].frame.bias && source.truth+source.bias+source.noise==air.speed_mps,
            "probe lineage arithmetic");
    require(demo.rows[2807].frame.origin.tick==2000 &&
            demo.rows[2808].frame.origin.tick==2801, "thaw delay");
    require(demo.rows.front().frame.origin.tick==0, "warm sample incorrectly dated");
    auto axis=[](Force f) {return std::hypot(f.forward,f.right,f.down);};
    const auto& aero=row.aero;
    require(std::abs(axis(aero.lift)-1)<1e-10 && std::abs(axis(aero.side)-1)<1e-10 &&
            std::abs(axis(aero.drag)-1)<1e-10 && aero.lift.down<0 && aero.drag.forward<0 &&
            aero.side.right>0 && aero.lift.newtons>5000 && aero.drag.newtons>300, "wind axes");
    Trial unfrozen(demo,freeze,1);
    while (unfrozen.running()) unfrozen.advance(demo,73);
    require(unfrozen.first.input==2001 && unfrozen.first.packet==2009 && !unfrozen.first.motion,
            "wrong first difference for freeze");
    require(unfrozen.tape.rows.size()==demo.rows.size() && row.origin.tick==2000 &&
            unfrozen.tape.rows[2599].frame.origin.tick==2592,"comparison changed original");
    for (size_t i=0;i<demo.rows.size();++i) {
        const auto& a=demo.rows[i].input;
        const auto& b=unfrozen.tape.rows[i].input;
        require(b.hazards==(a.hazards & ~freeze) && a.command.pitch==b.command.pitch &&
                a.command.roll==b.command.roll && a.command.yaw==b.command.yaw &&
                a.command.throttle==b.command.throttle,"pilot inputs changed");
    }
    Trial later(demo,freeze,2600);
    later.advance(demo,2700);
    require(later.first.input==2600 && later.first.packet==2608 &&
            encode(later.tape.rows[2598])==encode(demo.rows[2598]), "wrong intervention tick");
    Trial calm(demo,gust,1);
    calm.advance(demo,demo.rows.size());
    require(calm.first.input==1201 && calm.first.motion>=1201 &&
            calm.first.packet>=1209,"wind removal had no effect");
    Trial delivered(demo,dropout,1);
    delivered.advance(demo,demo.rows.size());
    require(delivered.first.packet>4200 && delivered.first.packet<=4600 &&
            !demo.rows[delivered.first.packet-1].frame.air.valid && !delivered.first.motion,
            "packet loss comparison");
    for (unsigned bit:{0u,unsigned(freeze|gust),unsigned(jam)}) {
        try {
            Trial invalid(demo,bit,1);
            throw std::runtime_error("invalid switch accepted");
        } catch (const std::invalid_argument&) {}
    }
    demo.rows[17].frame.bias+=1;
    Trial corrupt(demo,freeze,2001);
    try {
        corrupt.advance(demo,2001);
        throw std::runtime_error("accepted corrupted prefix");
    } catch (const std::runtime_error& e) {
        require(std::string_view(e.what()).ends_with("tick 18"), "wrong prefix rejection");
    }
}

void checkOcean() {
    constexpr double span=10.7442;
    Wing w;
    w.up.fill(3.5);
    require(w.fit(span)==0, "uniform flow produced a roll");
    for (double slope:{-.08,.08}) {
        for (int i=-4;i<=4;++i) w.up[i+4]=3-slope*i*span/8;
        require(std::abs(w.fit(span)-slope)<1e-14,"incorrect spanwise fit");
    }
    for (int i=-4;i<=4;++i) w.up[i+4]=i*i;
    require(w.fit(span)==0,"symmetric gust produced a roll");
    Atmosphere air{demoSeed,thermals,0};
    auto c=air.columns().front();
    require(air.sample(c.east,c.north,430).down_mps < -3.5 &&
            air.sample(c.east+c.radius*std::sqrt(2.),c.north,430).down_mps > .4,
            "missing thermal core or return");
    for (double h:{50.,810.})
        require(air.sample(c.east,c.north,h).down_mps==0,"thermal outside layer");
    require(Atmosphere{43,thermals,0}.columns()[0].east!=c.east,"seed ignored by columns");
    air.time=10;
    require(air.columns()[0].east==c.east+38 && air.columns()[0].north==c.north+11,
            "incorrect thermal advection");
    air.mask=ocean;
    Truth t{};
    t.latitude_deg=52.473;
    t.longitude_deg=13.402;
    t.altitude_m=430;
    auto wing=sampleWing(air,t,span);
    require(wing.up.front()==-air.sample(-span/2,0,430).down_mps &&
            wing.up.back()==-air.sample(span/2,0,430).down_mps,"wrong tip locations");
    t.roll_rad=std::acos(0.);
    require(std::abs(sampleWing(air,t,span).up.back()-air.sample(0,0,430-span/2).east_mps)<1e-10,
            "wrong projection with vertical wing");
    for (auto model:{Dynamics::Model::pistonCub,Dynamics::Model::electricCub,Dynamics::Model::tern}) {
        Dynamics neutral(dt,model),left(dt,model),right(dt,model);
        const bool tern=model==Dynamics::Model::tern;
        require(std::abs(neutral.spanMetres()-(tern?2.4:span))<1e-6,"unexpected model span");
        for (int i=0;i<6;++i) {
            Controls u{0,0,0,tern?.3:spawn_throttle};
            neutral.step(u);
            left.step(u,{},-.1);
            right.step(u,{},.1);
        }
        require(left.truth().p_rad_s<neutral.truth().p_rad_s &&
                right.truth().p_rad_s>neutral.truth().p_rad_s,"roll damping sign");
    }
    for (bool legacy:{false,true}) {
        // Recreate the historical disconnected Tern and the coupled model.
        Session tern({demoSeed,{},Drive::tern,0,legacy});
        tern.pilot.hazards=front|gradient;
        for (int i=0;i<1000;++i) tern.step();
        const auto& original=tern.tape();
        Trial control(original,gradient,1);
        control.advance(original,original.rows.size());
        require(control.first.input==1 && bool(control.first.motion)==!legacy,
                "Tern gradient did not respect model version");
        const auto roll=original.rows[892].frame.truth.roll_rad;
        const auto flat=control.tape.rows[892].frame.truth.roll_rad;
        require(legacy ? roll==flat : roll<flat-.069,"Tern gust response changed");
        tern.seek(880);
        tern.takeOver();
        for (int i=880;i<1000;++i) {
            tern.step();
            require(encode(tern.tape().rows[i])==encode(tern.ghost()[i]),
                    "Tern gust branch changed dynamics");
        }
    }
    Tape source{demoSeed,{}};
    World world(source.seed);
    recordDemo(source,world,false,true);
    Trial trial(source,gradient,1);
    trial.advance(source,source.rows.size());
    require(source.rows.size()==60*hz && trial.tape.rows.size()==source.rows.size() &&
            trial.first.input==1 && trial.first.motion,"missing gradient response");
    const auto& f=source.rows.front().frame;
    const auto& b=trial.tape.rows.front().frame;
    require(f.wing.up==b.wing.up && f.wind.down_mps==b.wind.down_mps &&
            f.wind.north_mps==b.wind.north_mps && f.wind.east_mps==b.wind.east_mps,
            "removing gradient changed the field");
    double bank=0;
    for (size_t i=0;i<source.rows.size();++i) {
        auto& a=source.rows[i];
        auto& alt=trial.tape.rows[i];
        auto u=a.input.command,v=alt.input.command;
        require(alt.input.hazards==(ocean & ~gradient) && u.roll==v.roll && u.pitch==v.pitch &&
                u.yaw==v.yaw && u.throttle==v.throttle,"changed pilot or weather");
        if (i<10*hz) bank=std::max(bank,std::abs(a.frame.truth.roll_rad-alt.frame.truth.roll_rad));
    }
    require(bank>.0175,"no measurable bank difference");
    Session branch(source);
    branch.seek(716);
    branch.takeOver();
    for (size_t i=716;i<816;++i) {
        branch.step();
        require(encode(branch.tape().rows[i])==encode(source.rows[i]),"air changed on resume");
    }
}

void checkPrism() {
    // Project +6 m onto the signed (.8 east, -.6 north) normal.
    Atmosphere base{demoSeed,front,0}, moved{demoSeed,front,0,6};
    auto a=base.sample(-104,0,430), b=moved.sample(-99.2,-3.6,430);
    require(std::abs(a.down_mps-b.down_mps)<1e-12 && std::abs(a.east_mps-b.east_mps)<1e-12 &&
            std::abs(a.down_mps-moved.sample(-104,0,430).down_mps)>1,"wrong front displacement");
    for (int bad:{-30,-2,7,30}) {
        try {
            World invalid(demoSeed,Drive::piston,bad);
            throw std::runtime_error("invalid shift accepted");
        } catch (const std::invalid_argument&) {}
    }
    Tape src{demoSeed,{},Drive::electric};
    World cub(src.seed,src.drive);
    Input pilot;
    pilot.hazards=(ocean & ~front)|noise|delay|gust|storm;
    for (int i=0;i<800;++i) {
        if (i==200) pilot.hazards|=front;
        if (i==350) pilot.command.roll=.1;
        src.rows.push_back({pilot,cub.advance(pilot)});
        if (!i) require(!Prism::eligible(src),"missing front accepted");
    }
    Prism sweep(src);
    sweep.advance(src,1);
    require(sweep.running() && !sweep.sample(src,0,2),"sweep overran work slice");
    while (sweep.running()) sweep.advance(src,73);
    require(sweep.completed()==8 && sweep.widestTick()>200 && sweep.spread(200)==0 &&
            sweep.spread(sweep.widestTick())>0,"incorrect spread");
    for (int i=0;i<9;++i) {
        const auto& member=sweep.tape(src,i);
        require(member.seed==src.seed && member.frontMetres==(i-4)*6 && member.drive==src.drive &&
                member.rows.size()==src.rows.size(),"incorrect member");
        if (i==4) {
            require(&member==&src && !sweep.first(i).motion,"reference changed");
            continue;
        }
        require(!Prism::eligible(member) && !sweep.first(i).input && sweep.first(i).motion>200 &&
                sweep.first(i).packet>=209,"unrelated change in sweep");
        for (size_t j=0;j<member.rows.size();++j) {
            const auto& ref=src.rows[j];
            const auto& row=member.rows[j];
            if (j<200) require(encode(row)==encode(ref),"front changed an earlier sample");
            require(row.frame.origin.noise==ref.frame.origin.noise &&
                    row.frame.cell.east==ref.frame.cell.east,"shift changed random channels");
        }
    }
    auto& chosen=sweep.tape(src,0);
    Session session(chosen);
    session.seek(615);
    session.takeOver();
    session.step();
    require(encode(session.tape().rows.back())==encode(chosen.rows[615]),"offset lost on takeover");
    Trial trial(chosen,gradient,617);
    trial.advance(chosen,618);
    require(trial.tape.frontMetres==-24 && trial.first.input==617,"offset lost in Black box");
    const auto peak=sweep.widestTick();
    const auto [l,r]=sweep.pair(peak);
    require(l!=r && sweep.spread(peak)==Prism::distance(sweep.sample(src,l,peak)->truth,
            sweep.sample(src,r,peak)->truth),"incorrect widest pair");
}

void checkListeningPost() {
    auto travel=ListeningPost::travel;
    require(travel(343,0,0,0,0)==1 && travel(353,0,0,10,0)==1 &&
            travel(-333,0,0,10,0)==1,"incorrect sound speed or wind direction");
    const double cross=travel(0,343,0,10,0);
    require(cross>1 && std::abs(std::hypot(10*cross,343.)-343*cross)<1e-10,"crosswind travel time");
    Microphone test{};
    test.arrivals={{1,343},{1+dt*.9,343-34.3*dt},{1+2*dt,343}};
    require(!test.at(.99).valid && std::abs(test.at(1).ratio-1/.9)<1e-12 &&
            std::abs(test.at(1.005).ratio-1/1.1)<1e-12,"Doppler sign");
    Tape src{demoSeed,{},Drive::reserve};
    World cub(src.seed,src.drive);
    recordDemo(src,cub);
    const auto original=encode(src.rows[8944]);
    ListeningPost post(src,true,true);
    require(post.cutoff==8945 && encode(src.rows[8944])==original,"wrong depletion boundary");
    const double times[]{47.9687646254,45.740415151,47.7124179182};
    for (int i=0;i<3;++i) {
        const auto& m=post.mics[i];
        require(m.samples.size()==60*Sound::rate && m.arrivals.size()==12001,"receiver duration");
        const auto a=m.arrivals[post.cutoff];
        require(std::abs(a.time-times[i])<1e-8 && std::abs(m.at(a.time).emitted-44.725)<1e-10,
                "cutoff was not mapped to the correct receiver time");
        double energy=0;
        for (size_t j=0;j<m.samples.size();++j) {
            double s=m.samples[j];
            require(std::abs(s)<=1,"receiver overflow");
            if (j<m.arrivals[0].time*Sound::rate) require(s==0,"signal arrived too early");
            if (j>(a.time+.3)*Sound::rate) energy+=s*s;
        }
        require(energy>1,"propeller stopped at battery depletion");
    }
    locator::Marks marks;
    for (int i=0;i<5;++i) {
        marks[i]=locator::detect(post.mics[i].samples);
        require(marks[i].valid() && std::abs(marks[i].time-post.mics[i].arrivals[8945].time)<.001,
                "signal detector missed the reference cutoff");
    }
    const auto& t=src.rows[8944].frame.truth;
    auto error=[&](locator::Fix p){
        return std::hypot(p.east-berlin::east(t),p.north-berlin::north(t),p.altitude-t.altitude_m);
    };
    auto baseline=locator::solve(marks,5.2,1.4);
    require(baseline.valid && error(baseline)<.1 && std::abs(baseline.time-44.725)<.0002,"incorrect acoustic fix");
    auto calm=locator::solve(marks,0,0);
    require(calm.valid && error(calm)>5,"wind assumption ignored");
    for (auto& m:marks) m.time+=.125;
    auto shifted=locator::solve(marks,5.2,1.4);
    require(shifted.valid && error(shifted)<.1 && std::abs(shifted.time-baseline.time-.125)<1e-8,
            "common clock offset changed geometry");
    marks[1].time+=.020;
    auto skewed=locator::solve(marks,5.2,1.4);
    require(skewed.valid && error(skewed)>1,"station clock offset ignored");
    marks[1].time+=10;
    require(!locator::solve(marks,5.2,1.4).valid,"accepted impossible timing");
    marks[1]=locator::detect(std::vector<float>(48000));
    require(!marks[1].valid() && !locator::solve(marks,5.2,1.4).valid,"accepted silent channel");
}

void checkIronBird() {
    using namespace iron;
    Tape src{demoSeed,{},Drive::reserve};
    World cub(src.seed,src.drive);
    recordDemo(src,cub);
    auto evidence=encode(src.rows[2499]);
    Rack quiet(src,0),all(src,255);
    auto& rows=all.rows;
    require(rows.size()==12001 && !rows[0][Servo].available,"bench origin");
    for (int i=0;i<Count;++i) {
        const auto d=devices[i];
        size_t first=d.period+d.delay;
        require(!rows[first-1][i].available && rows[first][i].valid &&
                rows[first][i].sampled==d.period,"bench startup");
        for (size_t t=first;t<rows.size();++t) {
            const auto& s=rows[t][i];
            require(s.origin<=s.sampled && s.sampled+d.delay<=t &&
                    s.sampled%d.period==0,"future or off-cadence sample");
            if (s.valid) require(s.sampled==((t-d.delay)/d.period)*d.period,"wrong delivery tick");
            for (double v:s.value) require(std::isfinite(v),"nonfinite instrument");
            require(s.reference==quiet.rows[t][i].reference,"injection changed reference");
        }
    }
    require(!rows[1803][Pitot].fault && rows[1804][Pitot].fault &&
            rows[2803][Pitot].fault && !rows[2804][Pitot].fault,"pitot propagation");
    auto& stuck=rows[2500][Pitot];
    require(stuck.valid && stuck.origin==1799 && stuck.sampled==2496 &&
            stuck.value[0]==stuck.value[1]-stuck.value[2] && stuck.value[0]<0 &&
            stuck.reference[0]>500 && quiet.rows[2500][Pitot].value[0]>500,"blocked pitot");
    // Isolate the leak from the changing external pressure on the flight.
    // Compare the entire step and recovery against the closed form, with
    // one count of tolerance for subtracting two rounded readings.
    {
        Tape level{src.seed,{src.rows.begin(),src.rows.begin()+3200},src.drive};
        for (auto& sample:level.rows) sample.frame.instruments.staticPa=96000.;
        Rack closed(level,0),leaky(level,1u<<Static);
        for (size_t t=14;t<=level.rows.size();++t) {
            auto& m=leaky.rows[t][Static];
            double elapsed=std::max(0.,(double(m.sampled)-1799)*dt);
            double step=165*(1-std::exp(-std::min(elapsed,5.)/.55));
            double expected=step*std::exp(-std::max(0.,elapsed-5.)/.12);
            require(std::abs(m.value[0]-closed.rows[t][Static].value[0]-expected)<=.25,
                    "barometer leak or recovery");
        }
    }
    require(rows[3600][Gyro].value[0]-quiet.rows[3600][Gyro].value[0]>2.3 &&
            rows[3600][Gyro].value[1]==quiet.rows[3600][Gyro].value[1],"gyro bias isolation");
    require(rows[2400][Accel].value[0]!=quiet.rows[2400][Accel].value[0] &&
            rows[2400][Accel].value[1]==quiet.rows[2400][Accel].value[1],"mount vibration");
    require(rows[4823][GNSS].valid && !rows[4824][GNSS].valid &&
            rows[5823][GNSS].sampled==4760 && !rows[5823][GNSS].valid &&
            rows[5824][GNSS].valid && rows[5824][GNSS].sampled==5800,"fix loss or recovery");
    require(rows[4900][Servo].value[0]==0 && rows[4900][Servo].value[1]==6 &&
            quiet.rows[4803][Servo].value[0]==0 && quiet.rows[4804][Servo].value[0]>0 &&
            std::abs(quiet.rows[4900][Servo].value[0]-4.8)<1e-8,"servo delay, backlash or jam");
    for (size_t t=1;t<rows.size();++t) {
        const auto& p=src.rows[t-1].frame.power;
        require(quiet.rows[t][Pack].value[0]==p.volts && quiet.rows[t][Pack].value[1]==p.amps &&
                std::abs(quiet.rows[t][Motor].value[0]*1000-p.shaft_w)<1e-7,"power baseline changed");
        const auto& supply=rows[t][Pack].value;
        const auto& motor=rows[t][Motor].value;
        double input=supply[0]*supply[1];
        require(std::abs(input-1000*(motor[0]+motor[2])-(all.active(Pack,t)?std::min(input,12000.):0.))<1e-7,
                "bench power imbalance");
    }
    require(rows[3400][Pack].value[1]==155 && rows[3400][Pack].value[2]>quiet.rows[3400][Pack].value[2] &&
            rows[8800][Motor].value[0]==0 && quiet.rows[8800][Motor].value[0]>0,"pack history");
    require(rows[2400][Motor].value[2]>quiet.rows[2400][Motor].value[2],"loss not converted to heat");
    all.mask=1;
    all.begin[Pitot]=100;
    all.rebuild(src);
    require(rows[104][Pitot].origin==99 && rows[2500][GNSS].value==quiet.rows[2500][GNSS].value &&
            rows[8800][Pack].value==quiet.rows[8800][Pack].value && evidence==encode(src.rows[2499]),
            "rebuild contaminated source or unrelated channel");
    Tape shortFlight{demoSeed,{}};
    World start(demoSeed);
    shortFlight.rows.push_back({{},start.advance({})});
    Rack one(shortFlight);
    require(!one.rows[1][Motor].available && !one.rows[1][GNSS].available,"fabricated bench values");
}

int main() try {
    checkIronBird();
    checkListeningPost();
    checkPrism();
    checkOcean();
    checkEnvironment();
    checkTempest();
    checkBlackBox();
    World a(17), b(17), other(18);
    Input pilot;
    pilot.command.roll = 1;
    pilot.hazards = jam | freeze | gust | noise;
    auto first = a.frame().air;
    auto f = a.advance(pilot);
    require(f.applied.roll == 0 && f.air.speed_mps == first.speed_mps, "freeze and jam");
    require(f.air.valid && f.air.sampled_at == 1, "frozen signal retains fresh timestamp");
    auto copy = b.advance(pilot);
    require(encode({pilot, copy}) == encode({pilot, f}), "fresh world mismatch");
    require(other.advance(pilot).wind.east_mps != f.wind.east_mps, "seed ignored");
    pilot.hazards = delay | slow | gust;
    for (unsigned i = 2; i < 80; ++i) {
        auto noisy = pilot;
        noisy.hazards |= noise | drift | dropout;
        auto left = a.advance(pilot);
        auto right = b.advance(noisy);
        require(left.air.sampled_at == (i > 8 ? i - 8 : 0), "sensor delay");
        require(left.wind.north_mps == right.wind.north_mps, "coupled RNG");
        require(left.truth.roll_rad == right.truth.roll_rad, "sensor leaked to controls");
        if (i == 2) require(left.applied.roll > 0 && left.applied.roll < .001, "servo rate");
    }
    pilot.command.pitch = std::numeric_limits<double>::quiet_NaN();
    try {
        a.advance(pilot);
        throw std::runtime_error("NaN accepted");
    } catch (const std::invalid_argument&) {}
    require(a.frame().tick == 79, "bad input advanced world");
    Session tern({demoSeed,{},Drive::tern});
    require(tern.pilot.command.throttle==.3,"Tern spawn");
    for (int i=0;i<210;++i) {
        tern.pilot.command.roll=i>=200?.12:0.;
        tern.pilot.hazards=i==200?unsigned(missRight):0u;
        tern.step();
    }
    auto capture=[](const Tape& tape){ return panel::matchArchive(tape,{1,2},{3,4}); };
    const auto lost=capture(tern.tape());
    require(lost && lost->missedPulse && lost->gyroX.code==3 && lost->gyroX.axiLowPs==4 &&
            lost->acquisition==206 && lost->read==207,"Unrecognized loss prefix");
    auto candidate=tern.tape();
    candidate.rows[200].input.hazards=0;
    const auto clean=capture(candidate);
    require(clean && !clean->missedPulse && clean->gyroX.code==1,"Unrecognized clean prefix");
    candidate.seed++;
    require(!capture(candidate),"Matched another seed");
    candidate.seed--;
    candidate.rows[205].input.command.yaw=.01;
    require(!capture(candidate),"Matched a different final input");
    tern.seek(201);
    require(tern.frame().right==0 && tern.frame().left==.015,"Missing pulse did not hold target");
    tern.takeOver();
    for (int i=201;i<210;++i) {
        tern.step();
        require(encode(tern.tape().rows[i])==encode(tern.ghost()[i]),"Tern branch lost servo state");
    }
    tern.seek(200);
    tern.takeOver();
    tern.pilot.command.roll=-.12;
    tern.step();
    require(tern.frame().right<0 && !capture(tern.tape()),"Tern branch did not diverge");
    Session session({987,{}});
    session.pilot.hazards=gust|noise|delay|drift|dropout;
    for (int i=0;i<800;++i) session.step();
    const Tape original=session.tape();
    session.seek(399);
    require(session.paused && session.replaying(), "seek did not lock controls");
    session.pilot.command.pitch=1;
    session.step();
    require(session.pilot.command.pitch==0 && session.frame().tick==400, "replay used live input");
    session.takeOver();
    require(session.paused && !session.replaying() && session.ghost().size()==800, "branch lost source");
    for (size_t i=400;i<680;++i) {
        session.step();
        require(encode(session.tape().rows[i])==encode(original.rows[i]),"branch lost hidden state");
    }
    session.pilot.command.roll=.4;
    for (int i=0;i<120;++i) session.step();
    require(session.frame().truth.roll_rad!=original.rows.back().frame.truth.roll_rad,"branch failed");
    require(encode(session.ghost().back())==encode(original.rows.back()),"overwrote source");
    session.seek(0);
    session.toggle();
    for (int i=0;i<800;++i) session.step();
    require(session.paused && session.index()==800, "end did not pause");
    session.toggle();
    require(!session.paused && session.index()==0,"restart failed");
    Tape bad=original;
    bad.rows[200].frame.bias+=1;
    Session corrupt(std::move(bad));
    corrupt.seek(500);
    bool rejected=false;
    try { corrupt.takeOver(); } catch (const std::runtime_error&) { rejected=true; }
    require(rejected && corrupt.replaying() && corrupt.tape().rows.size()==800,"branched from corrupt data");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
