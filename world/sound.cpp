#include "sound.hpp"
#include "acoustics.hpp"
#include "environment.hpp"
#include "recording.hpp"
#include <bit>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace albatross {
double Sound::noise() {
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    return random*0x1p-31-1.;
}

void Sound::mix(const Frame& f, double azimuth, double distance, std::span<float> out) {
    if (out.size()%2) throw std::invalid_argument("Incomplete stereo pair");
    constexpr double pi = std::numbers::pi;
    const auto& p = f.power;
    const double target = p.electric ? p.shaft_w/p.ratedWatts() : f.applied.throttle;
    const double angle = azimuth*pi/180;
    // Listener at the chase camera. The nose and the shower are separate sources.
    const double side = -.63*std::sin(angle);
    const double gain = .23/std::clamp(distance,.65,2.4);
    const double l = gain*std::sqrt(1-side), r = gain*std::sqrt(1+side);
    const double x = f.cell.east-berlin::east(f.truth), y = f.cell.north-berlin::north(f.truth);
    const double range = std::hypot(x,y,250.);
    const double heading = f.truth.heading_rad+angle;
    const double direction = (x*std::cos(heading)-y*std::sin(heading))/range;
    double rumble = 0;
    if (f.cell.active) {
        for (double strike : lightningTimes) {
            double elapsed = f.tick*dt-strike-range/343.;
            if (elapsed>=0) rumble += std::exp(-elapsed*.86)*std::min(1.,520/range);
        }
    }
    const double velocity = std::min(1.5,f.truth.airspeed_mps/40.);
    const double frequency = std::clamp(p.rpm,0.,6000.);
    for (size_t i=0;i<out.size();i+=2) {
        // Slew block-rate targets to avoid zipper noise while orbiting.
        rpm += .003*(frequency-rpm);
        left += .003*(l-left);
        right += .003*(r-right);
        load += .002*(target-load);
        air += .001*(velocity-air);
        rain += .002*(f.cell.rain-rain);
        thunder += .004*(rumble-thunder);
        pan += .002*(direction-pan);
        phase += rpm*(2*pi/(60*rate));
        if (phase >= 2*pi) phase -= 2*pi;
        const double n = noise(), m = noise();
        low += .027*(n-low);
        body += .087*(m-body);
        roll += .008*(n-roll);
        const double blade = 2*phase+.032*low;
        double prop = (.43*std::sin(blade)+.21*std::sin(2*blade)+.105*std::sin(3*blade)
                      +.08*std::sin(phase)+.23*body)*( .27+.73*load)*std::min(1.,rpm/1150.);
        if (p.electric)
            prop += load*(.105*std::sin(14*phase)+.053*std::sin(28*phase));
        else
            prop += (.13+.2*load)*std::sin(4*phase+.45*std::sin(blade));
        const double wash = air*air*(.21*low+.06*body);
        const double crack = thunder*(1.9*roll+.29*low+.08*body);
        const double hiss = rain*(.018*n+.061*body);
        out[i] = std::tanh(prop*left+wash+crack*(1-.65*pan)+hiss+.025*rain*m);
        out[i+1] = std::tanh(prop*right+wash+crack*(1+.65*pan)+hiss+.025*rain*noise());
    }
}
void renderAudio(const Tape& tape, const std::filesystem::path& output,int station) {
    static_assert(std::endian::native == std::endian::little && Sound::rate % hz == 0);
    constexpr uint32_t samples = Sound::rate/hz*2;
    constexpr uint32_t bytes = samples*sizeof(int16_t);
    if (tape.rows.empty() || tape.rows.size() > (UINT32_MAX-36)/bytes)
        throw std::invalid_argument("Invalid length for PCM WAV");
    const uint32_t size = tape.rows.size()*bytes;
    std::unique_ptr<ListeningPost> post;
    if (station>=0) {
        post=std::make_unique<ListeningPost>(tape,true,station>=3);
        if (size_t(station)>=post->mics.size()) throw std::invalid_argument("Invalid station");
    }
    auto closeFile = [](FILE* stream) { std::fclose(stream); };
    std::unique_ptr<FILE,decltype(closeFile)> file(std::fopen(output.c_str(),"wbx"),closeFile);
    if (!file) throw std::runtime_error("Need a fresh WAV output path");
    auto write = [&](const void* data, size_t n) {
        if (std::fwrite(data,1,n,file.get()) != n) throw std::runtime_error("Cannot write WAV");
    };
    auto word = [&](uint32_t n) { write(&n,4); };
    write("RIFF",4); word(size+36); write("WAVEfmt ",8); word(16);
    word(1 | 2 << 16); // PCM, two channels
    word(Sound::rate); word(Sound::rate*4);
    word(4 | 16 << 16); // frame size, bits per sample
    write("data",4); word(size);
    Sound sound;
    std::array<float,samples> block;
    std::array<int16_t,samples> pcm;
    for (const auto& row : tape.rows) {
        if (post) {
            const auto& mic=post->mics[station];
            for (size_t j=0;j<samples/2;++j)
                block[2*j]=block[2*j+1]=mic.samples[(row.frame.tick-1)*(samples/2)+j];
        } else sound.mix(row.frame,29,1,block);
        std::transform(block.begin(),block.end(),pcm.begin(),[](float s) {
            return int16_t(std::lround(s*32767));
        });
        write(pcm.data(),bytes);
    }
    if (std::fclose(file.release())) throw std::runtime_error("Cannot finish WAV");
}
} // namespace albatross
