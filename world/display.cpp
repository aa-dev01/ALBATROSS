#include "tern_observer.hpp"
#include <bit>
#include <unistd.h>
#include "instruments.hpp"
#include "blackbox.hpp"
#include "prism_panel.hpp"
#include "listener.hpp"
#include "iron_panel.hpp"
#include "scene/scene.hpp"
#include "sound.hpp"
#include <SDL3/SDL.h>
#include <GL/gl.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace albatross {
namespace {
using namespace panel;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

// Index switch transitions in the immutable replay. The first row is
// the starting configuration. Event ticks refer to the first changed row.
struct Events {
    std::vector<size_t> ticks;
    size_t indexed{}, peak{};
    void update(const Session& flight) {
        const auto& rows = flight.tape().rows;
        if (!flight.replaying()) {
            ticks.clear();
            indexed = 0;
            return;
        }
        if (indexed == rows.size()) return;
        ticks.clear();
        for (size_t i = 1; i < rows.size(); ++i)
            if (rows[i - 1].input.hazards != rows[i].input.hazards ||
                (rows[i-1].frame.power.charge > 0 && rows[i].frame.power.charge == 0))
                ticks.push_back(i + 1);
        peak=0;
        for (size_t i=0;i<rows.size();++i)
            if ((rows[i].input.hazards & gradient) && std::abs(rows[i].frame.wing.roll) >
                (peak ? std::abs(rows[peak-1].frame.wing.roll) : 0.)) peak=i+1;
        if (peak) {
            auto pos=std::ranges::lower_bound(ticks,peak);
            if (pos==ticks.end() || *pos!=peak) ticks.insert(pos,peak);
        }
        indexed = rows.size();
    }
    size_t adjacent(size_t now, bool next) const {
        if (next) {
            auto it = std::ranges::upper_bound(ticks, now);
            return it == ticks.end() ? 0 : *it;
        }
        auto it = std::ranges::lower_bound(ticks, now);
        return it == ticks.begin() ? 0 : *std::prev(it);
    }
    std::string labelAt(const Session& f, size_t tick) const {
        const auto& rows = f.tape().rows;
        if (tick==1) return "Peak wing gradient";
        const auto before = rows[tick - 2].input.hazards, after = rows[tick - 1].input.hazards;
        std::string result;
        if (after & motorEnable) result="Motor enable requested";
        if (after & missRight) result="Right pulse missing";
        if (rows[tick-2].frame.power.charge > 0 && rows[tick-1].frame.power.charge == 0)
            result = "Battery empty";
        for (auto [bit, name] : switches)
            if ((before ^ after) & bit) {
                if (!result.empty()) result += ", ";
                result += name;
                result += (after & bit) ? " on" : " off";
            }
        if (before & missRight) result="Right target held";
        if ((before & missRight) && rows[tick-2].frame.applied.throttle>0 &&
            rows[tick-1].frame.applied.throttle==0) result="Output timeout";
        if (tick==peak) result += result.empty() ? "Peak wing gradient" : ", peak wing gradient";
        return result;
    }
};

struct Speakers {
    SDL_AudioStream* stream{};
    Sound sound;
    bool playing{};
    void start() {
        SDL_AudioSpec format{SDL_AUDIO_F32,2,Sound::rate};
        if (SDL_InitSubSystem(SDL_INIT_AUDIO))
            stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&format,nullptr,nullptr);
        if (stream && !SDL_ResumeAudioStreamDevice(stream)) {
            SDL_DestroyAudioStream(stream);
            stream = nullptr;
        }
        if (!stream) std::cerr << "Audio unavailable: " << SDL_GetError() << '\n';
    }
    int station=-1;
    double readHead{},step{};
    void update(const Frame& frame, const View& view, bool enabled,const Listener* listener,double speed) {
        if (!stream) return;
        int next=listener?listener->selected:-1;
        if (next!=station || (listener && step!=speed)) {
            SDL_ClearAudioStream(stream);
            station=next;
            playing=false;
            sound=Sound{};
        }
        if (!enabled) {
            if (playing) {
                SDL_ClearAudioStream(stream);
                sound = Sound{};
            }
            playing = false;
            return;
        }
        if (listener) {
            const auto& mic=listener->post.mics[station];
            const double now=frame.tick*ListeningPost::block;
            int queued=SDL_GetAudioStreamQueued(stream)/int(2*sizeof(float));
            if (!playing || std::abs(readHead-queued*speed-now)>Sound::rate*.045*speed) {
                SDL_ClearAudioStream(stream);
                queued=0;
                readHead=now;
            }
            playing=true;
            step=speed;
            std::array<float,960> data;
            while (queued<Sound::rate*4/100) {
                for (size_t j=0;j<data.size();j+=2) {
                    data[j]=data[j+1]=mic.sample(readHead);
                    readHead+=speed;
                }
                if (!SDL_PutAudioStreamData(stream,data.data(),sizeof data)) break;
                queued+=data.size()/2;
            }
            return;
        }
        playing = true;
        std::array<float,960> samples;
        const int queued = SDL_GetAudioStreamQueued(stream);
        if (queued < 0) return;
        // Fill up to 60 ms. Never wait for an audio device on the simulation thread.
        for (int i=queued/int(sizeof samples);i<6;++i) {
            sound.mix(frame,view.azimuth,view.distance,samples);
            if (!SDL_PutAudioStreamData(stream,samples.data(),sizeof samples)) break;
        }
    }
    ~Speakers() { if (stream) SDL_DestroyAudioStream(stream); }
};

struct Desktop {
    SDL_Window* window{};
    SDL_GLContext context{};
    ImFont *sans{}, *mono{}, *bold{};
    bool platform{}, graphics{};
    void init(bool hidden) {
        const auto flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_OPENGL |
                           (hidden ? SDL_WINDOW_HIDDEN : 0);
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        for (int samples : {4, 0}) {
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 0);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples);
            window = SDL_CreateWindow("ALBATROSS   /   Berlin Tempelhof", 1440, 900, flags);
            if (window && (context = SDL_GL_CreateContext(window))) break;
            if (window) SDL_DestroyWindow(window);
            window = nullptr;
        }
        if (!context) throw std::runtime_error(std::string("OpenGL 3.3 required: ") + SDL_GetError());
        SDL_SetWindowMinimumSize(window, 1080, 675);
        SDL_GL_SetSwapInterval(1);
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        auto font = [&](const char* path) {
            return fs::is_regular_file(path) ? io.Fonts->AddFontFromFileTTF(path, 17.f)
                                             : io.Fonts->AddFontDefault();
        };
        sans = font("/usr/share/fonts/rsms-inter-fonts/Inter-Medium.ttf");
        bold = font("/usr/share/fonts/rsms-inter-fonts/Inter-SemiBold.ttf");
        mono = font("/usr/share/fonts/adobe-source-code-pro-fonts/SourceCodePro-Medium.otf");
        if (!sans || !mono || !bold) throw std::runtime_error("Cannot initialize instrument typefaces");
        platform = ImGui_ImplSDL3_InitForOpenGL(window, context);
        graphics = platform && ImGui_ImplOpenGL3_Init("#version 330 core");
        if (!graphics) throw std::runtime_error("Cannot initialize instrument renderer");
    }
    ~Desktop() {
        if (graphics) ImGui_ImplOpenGL3_Shutdown();
        if (platform) ImGui_ImplSDL3_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        if (context) SDL_GL_DestroyContext(context);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
    void render(const fs::path& output) {
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!output.empty()) {
            int w, h;
            SDL_GetWindowSizeInPixels(window, &w, &h);
            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image(
                SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
            if (!image) throw std::runtime_error(SDL_GetError());
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, image->pixels);
            if (!SDL_FlipSurface(image.get(), SDL_FLIP_VERTICAL) || !SDL_SaveBMP(image.get(), output.c_str()))
                throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SwapWindow(window);
    }
};

void theme(float k) {
    auto& style = ImGui::GetStyle();
    style = ImGuiStyle{};
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = {0, 0};
    style.WindowBorderSize = 0;
    style.PopupRounding = 7;
    style.FramePadding = {9, 5};
    style.FrameRounding = 5;
    style.GrabRounding = 4;
    style.GrabMinSize = 12;
    style.ScaleAllSizes(k);
    auto color = [&](ImGuiCol key, Color value) {
        style.Colors[key] = ImGui::ColorConvertU32ToFloat4(value);
    };
    color(ImGuiCol_WindowBg, background);
    color(ImGuiCol_PopupBg, soft);
    color(ImGuiCol_Text, ink);
    color(ImGuiCol_Border, raised);
    color(ImGuiCol_FrameBg, edge);
    color(ImGuiCol_FrameBgHovered, raised);
    color(ImGuiCol_FrameBgActive, hover);
    color(ImGuiCol_SliderGrab, orange);
    color(ImGuiCol_SliderGrabActive, ink);
    color(ImGuiCol_Button, soft);
    color(ImGuiCol_ButtonHovered, raised);
    color(ImGuiCol_NavCursor, cyan);
}

struct Console {
    Session flight;
    Events events;
    BlackBox box;
    std::unique_ptr<PrismPanel> prism;
    std::unique_ptr<Listener> listener;
    std::unique_ptr<IronPanel> ironBird;
    size_t saved{};
    std::string message;
    int graphPage{};
    bool error{}, navigation{}, focus{}, clean{}, help{}, compare = true, library{}, mutedAudio{}, audioReady{};
    struct Recording {
        fs::path file;
        fs::file_time_type saved;
        std::string length;
    };
    std::vector<Recording> recordings;
    std::string libraryError;
    size_t page{};
    int mode{}, rate = 2;
    View camera{};
    bool oceanPreset{};
    void initView() {
        ironBird.reset();
        listener.reset();
        const auto& rows=flight.tape().rows;
        oceanPreset=!rows.empty() && (rows.front().input.hazards & (thermals|front|gradient));
        camera={};
        camera.flow=oceanPreset;
        if (flight.tape().drive==Drive::tern) {
            camera.distance=.81f;
            camera.elevation=19;
        }
        graphPage=0;
    }
    float mapZoom = 1;
    static constexpr float speeds[]{.25f, .5f, 1.f, 2.f, 4.f};
    void toggleHelp() {
        help = !help;
        flight.paused = true;
    }
    double until{};
    explicit Console(Tape tape) : flight(std::move(tape)), saved(flight.tape().rows.size()) {}
    void notify(std::string text, bool failure = false) {
        message = std::move(text);
        until = ImGui::GetTime() + 5;
        error = failure;
        if (error) flight.paused = true;
    }
    void inspect() {
        ironBird.reset();
        listener.reset();
        prism.reset();
        focus = clean = false;
        if (box.active) box = {};
        else box.open(flight,false);
    }
    void togglePrism() {
        if (prism) { prism.reset(); return; }
        if (!Prism::eligible(flight.tape())) {
            notify("Prism needs an unshifted recording with a gust front",true);
            return;
        }
        listener.reset();
        focus=clean=false;
        box={};
        flight.seek(flight.index());
        prism=std::make_unique<PrismPanel>(flight.tape());
    }
    void bench() {
        if (flight.tape().rows.empty()) return;
        listener.reset();
        prism.reset();
        box={};
        focus=clean=false;
        mode=0;
        if (flight.tape().drive==Drive::tern) {
            if (auto capture=spiObservation(flight.tape())) flight.seek(capture->acquisition);
            else notify("SPI capture available on Tern demo and Tern loss replays");
            return;
        }
        flight.seek(flight.index());
        ironBird=std::make_unique<IronPanel>(flight.tape());
    }
    void listen() {
        if (listener) { listener.reset(); return; }
        if (flight.tape().rows.empty()) return;
        prism.reset();
        box={};
        focus=clean=false;
        mode=0;
        rate=2;
        flight.seek(flight.index());
        try { listener=std::make_unique<Listener>(flight.tape()); }
        catch (const std::exception& e) { notify(e.what(),true); }
    }
    bool save(bool force = false, const Tape* alternate = nullptr) {
        const auto n = flight.tape().rows.size();
        if (!alternate && (!n || (!force && n == saved))) return true;
        try {
            fs::create_directories("runs");
            const auto time = std::chrono::system_clock::now().time_since_epoch();
            const auto path =
                fs::path("runs") /
                std::format("{}-{}.alb",alternate ? (prism?"prism":"comparison") : "manual",
                            std::chrono::duration_cast<std::chrono::microseconds>(time).count());
            (alternate ? *alternate : flight.tape()).save(path);
            if (!alternate) saved = n;
            notify("Saved  /  " + path.string());
            std::cout << message << std::endl;
            return true;
        } catch (const std::exception& e) {
            notify(e.what(), true);
            std::cerr << message << '\n';
            return false;
        }
    }
    void exportBench() {
        flight.paused=true;
        try {
            fs::create_directories("runs");
            char temp[]="runs/.iron-XXXXXX";
            int fd=::mkstemp(temp);
            if (fd<0) throw std::runtime_error("Cannot stage bench report");
            ::close(fd);
            struct Cleanup { const char* path; ~Cleanup(){ ::unlink(path); } } cleanup{temp};
            std::ofstream out(temp);
            ironBird->rack.report(out);
            out.close();
            if (!out) throw std::runtime_error("Cannot finish bench report");
            auto path=std::format("runs/iron-{}.csv",std::string_view(temp).substr(sizeof(temp)-7));
            fs::create_hard_link(temp,path);
            notify("Saved  /  "+path);
            std::cout<<message<<std::endl;
        } catch (const std::exception& e) { notify(e.what(),true); }
    }
    void saveSelected() {
        if (!prism) save(true);
        else if (!prism->sweep.running()) save(true,&prism->chosen(flight));
    }
    void branch() {
        if (!save()) return;
        ironBird.reset();
        listener.reset();
        if (prism) {
            if (prism->sweep.running() || flight.index()>prism->chosen(flight).rows.size()) return;
            if (prism->selected!=Prism::centre) {
                const auto& member=prism->chosen(flight);
                if (!save(true,&member)) return;
                Session next(member);
                next.seek(flight.index());
                flight=std::move(next);
            }
            prism.reset();
            initView();
            mode=0;
        }
        flight.takeOver();
        box = {};
        events = {};
        saved = flight.index();
        compare = true;
        notify("Branched   /   G toggles the ghost");
    }
    void reset() {
        if (!save()) return;
        prism.reset();
        box = {};
        const auto drive = flight.tape().drive;
        flight = Session({flight.tape().seed, {}, drive,flight.tape().frontMetres});
        if (oceanPreset && drive==Drive::piston) {
            flight.pilot.hazards=ocean;
            flight.step();
        } else if (drive==Drive::electric || drive==Drive::reserve) {
            flight.pilot.hazards = relief | weather | storm;
            flight.step();
        }
        events = {};
        initView();
        mapZoom = 1;
        rate = 2;
        saved = 0;
        error = false;
        until = 0;
    }
    void browse() {
        flight.paused = true;
        library = true;
        page = 0;
        libraryError.clear();
        recordings.clear();
        try {
            if (!fs::exists("runs")) return;
            for (const auto& item : fs::directory_iterator("runs")) {
                if (item.path().extension() != ".alb" || item.is_symlink() || !item.is_regular_file())
                    continue;
                // Preview only the footer. Loading still verifies the entire flight.
                std::ifstream in(item.path(), std::ios::binary | std::ios::ate);
                auto length = in.tellg();
                in.seekg(std::max(std::streamoff{0}, std::streamoff(length) - 40));
                std::string line, duration = "Unknown";
                while (std::getline(in, line)) {
                    if (line.starts_with("END ")) {
                        size_t n{};
                        std::istringstream footer(line.substr(4));
                        if (footer >> n) duration = stamp(n);
                    }
                }
                recordings.push_back({item.path(), item.last_write_time(), duration});
            }
            std::ranges::sort(recordings, std::greater<>(), &Recording::saved);
        } catch (const std::exception& e) {
            libraryError = e.what();
        }
    }
    void open(const fs::path& path) {
        try {
            Tape source{demoSeed, {}};
            if (path.empty()) {
                World world(source.seed);
                recordDemo(source, world);
            } else
                source = Tape::replay(path);
            if (source.rows.empty()) throw std::runtime_error("This flight has no recorded samples.");
            Session next(std::move(source));
            if (!save()) {
                libraryError = message;
                return;
            }
            flight = std::move(next);
            prism.reset();
            box = {};
            events = {};
            saved = flight.tape().rows.size();
            initView();
            if (oceanPreset || flight.tape().drive!=Drive::piston) flight.seek(1);
            mapZoom = 1;
            mode = 0;
            rate = 2;
            focus = clean = library = navigation = error = false;
            until = 0;
        } catch (const std::exception& e) {
            libraryError = e.what();
        }
    }
    void inputs() {
        if (flight.replaying()) return;
        auto axis = [&](ImGuiKey a, ImGuiKey b) {
            if (navigation || help || library || ImGui::GetIO().WantTextInput) return 0;
            return static_cast<int>(ImGui::IsKeyDown(a)) - static_cast<int>(ImGui::IsKeyDown(b));
        };
        auto& u = flight.pilot.command;
        u.pitch = .30 * axis(ImGuiKey_DownArrow, ImGuiKey_UpArrow);
        u.roll = .40 * axis(ImGuiKey_RightArrow, ImGuiKey_LeftArrow);
        u.yaw = .35 * axis(ImGuiKey_D, ImGuiKey_A);
        u.throttle = std::clamp(u.throttle + .4 * dt * axis(ImGuiKey_W, ImGuiKey_S), 0., 1.);
    }
    void keys() {
        auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
        if (listener && listener->locating) {
            auto& view=*listener;
            if (pressed(ImGuiKey_Escape) || pressed(ImGuiKey_X)) view.locating=false;
            if (pressed(ImGuiKey_Space)) view.reverse();
            if (pressed(ImGuiKey_R)) view.revealed=!view.revealed;
            if (pressed(ImGuiKey_Z)) view.closeup=!view.closeup;
            if (pressed(ImGuiKey_D)) {view.skew=!view.skew; view.refit();}
            if (pressed(ImGuiKey_W)) {view.ignoreWind=!view.ignoreWind; view.refit();}
            if (pressed(ImGuiKey_J)) view.goToFix(flight);
            return;
        }
        if (listener && listener->blind) {
            if (pressed(ImGuiKey_Space)) listener->mark(flight);
            else if (pressed(ImGuiKey_Escape) || flight.paused) {
                flight.paused=true;
                listener->blind=false;
            }
            return;
        }
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
        if (pressed(ImGuiKey_Escape)) {
            if (library)
                library = false;
            else if (help)
                help = false;
            else if (navigation)
                navigation = false;
            else if (ironBird) ironBird.reset();
            else if (listener && listener->clean) listener->clean=false;
            else if (listener) listener.reset();
            else if (prism && prism->expand) prism->clean=prism->expand=false;
            else if (prism) prism.reset();
            else if (box.active) box = {};
            else if (focus)
                focus = clean = false;
            flight.paused = true;
            return;
        }
        if (ImGui::GetIO().WantTextInput) return;
        if (pressed(ImGuiKey_Tab) && !navigation) {
            navigation = true;
            flight.paused = true;
        }
        if (pressed(ImGuiKey_O) && !help) {
            if (library)
                library = false;
            else
                browse();
            return;
        }
        if (library) return;
        if (pressed(ImGuiKey_H)) {
            toggleHelp();
            return;
        }
        if (help) return;
        if (pressed(ImGuiKey_F5)) saveSelected();
        if (navigation || ImGui::IsAnyItemActive()) return;
        if (pressed(ImGuiKey_T)) {
            if (ironBird) ironBird.reset(); else bench();
            return;
        }
        if (ironBird) {
            if (pressed(ImGuiKey_E)) exportBench();
            else ironBird->keys(flight);
            return;
        }
        if (pressed(ImGuiKey_4)) { togglePrism(); return; }
        if (pressed(ImGuiKey_L)) { listen(); return; }
        if (listener && pressed(ImGuiKey_X)) { listener->locate(flight); return; }
        if (listener && (pressed(ImGuiKey_1) || pressed(ImGuiKey_2) || pressed(ImGuiKey_3) ||
                         pressed(ImGuiKey_M))) listener.reset();
        if (listener) {
            if (pressed(ImGuiKey_LeftArrow) || pressed(ImGuiKey_RightArrow)) {
                listener->selected=(listener->selected+(pressed(ImGuiKey_LeftArrow)?2:1))%3;
                listener->guess=0;
            }
            if (pressed(ImGuiKey_P)) listener->spectrum=!listener->spectrum;
            if (pressed(ImGuiKey_C)) listener->clean=!listener->clean;
            if (pressed(ImGuiKey_R)) listener->zoom=1;
            if (pressed(ImGuiKey_J) && listener->post.cutoff) flight.seek(listener->post.cutoff);
            if (pressed(ImGuiKey_K) && listener->arrival() && listener->arrival()<=flight.tape().rows.size())
                flight.seek(listener->arrival());
        }
        if (prism && (pressed(ImGuiKey_1) || pressed(ImGuiKey_2) || pressed(ImGuiKey_3) ||
                      pressed(ImGuiKey_M))) prism.reset();
        if (prism) {
            if (prism->sweep.running()) return;
            if (pressed(ImGuiKey_X)) prism->solo=!prism->solo;
            if (pressed(ImGuiKey_G)) prism->trails=!prism->trails;
            if (pressed(ImGuiKey_F)) { prism->expand=!prism->expand; prism->clean=false; }
            if (pressed(ImGuiKey_C)) prism->expand=prism->clean=!prism->clean;
            if (pressed(ImGuiKey_R)) prism->view=PrismPanel::home();
            if (pressed(ImGuiKey_K)) flight.seek(prism->sweep.widestTick());
            if (pressed(ImGuiKey_LeftArrow)) prism->selected=(prism->selected+Prism::count-1)%Prism::count;
            if (pressed(ImGuiKey_RightArrow)) prism->selected=(prism->selected+1)%Prism::count;
        }
        if (pressed(ImGuiKey_B)) inspect();
        if (pressed(ImGuiKey_X) && box.active && box.trial && !box.trial->running())
            box.split = !box.split;
        if (!listener && pressed(ImGuiKey_P)) {
            if (box.active) {
                if (box.page==BlackBox::Probe && flight.frame().power.electric) box.show(BlackBox::Energy);
                else if (box.page!=BlackBox::WingProfile && (box.available & (thermals|front|gradient)))
                    box.show(BlackBox::WingProfile);
                else if (box.page!=BlackBox::Probe) box.show(BlackBox::Probe);
            } else if (!box.active) {
                const auto& frame=flight.frame();
                const bool wing=frame.airspace.mask & (thermals|front|gradient);
                graphPage=(graphPage+1)%(1+int(wing)+int(frame.power.electric));
            }
        }
        if (box.active && (pressed(ImGuiKey_M) || pressed(ImGuiKey_1) || pressed(ImGuiKey_2) ||
                           pressed(ImGuiKey_3) || pressed(ImGuiKey_F) || pressed(ImGuiKey_C))) box = {};
        if (pressed(ImGuiKey_I)) camera.flow=!camera.flow;
        if (pressed(ImGuiKey_V)) mutedAudio = !mutedAudio;
        if (pressed(ImGuiKey_M)) mode = mode == 2 ? 0 : 2;
        if (pressed(ImGuiKey_1)) mode = 0;
        if (pressed(ImGuiKey_2)) mode = 1;
        if (pressed(ImGuiKey_3)) mode = 2;
        if (!listener && !prism && pressed(ImGuiKey_F)) {
            focus = !focus;
            clean = false;
        }
        if (!listener && !prism && pressed(ImGuiKey_C)) {
            clean = !clean;
            focus = clean;
            if (clean) mode = 0;
        }
        if (mode != 0) clean = false;
        if (!prism && pressed(ImGuiKey_G)) compare = !compare;
        for (bool next : {false, true}) {
            if (!listener && !(prism && next) && pressed(next ? ImGuiKey_K : ImGuiKey_J)) {
                if (auto tick = events.adjacent(flight.index(), next)) flight.seek(tick);
            }
        }
        if (!prism && pressed(ImGuiKey_R)) {
            camera = View{.flow=camera.flow};
            mapZoom = 1;
        }
        if (pressed(ImGuiKey_Space)) flight.toggle();
        if (pressed(ImGuiKey_Period)) {
            flight.paused = true;
            inputs();
            flight.step();
        }
        if (pressed(ImGuiKey_Comma) && flight.index()) flight.seek(flight.index() - 1);
    }
};

void header(const Canvas& c, Console& app) {
    c.box({0, 0, c.w, 68}, surface);
    c.line(0, 67, c.w, 67, edge);
    // Folded wing emblem.
    auto triangle = [&](float a, float b, float u, float v, float m, float n, Color f) {
        c.d->AddTriangleFilled(c.p(a, b), c.p(u, v), c.p(m, n), f);
    };
    triangle(20, 21, 48, 27, 51, 43, orange);
    triangle(48, 27, 51, 43, 62, 32, rgb(0xe36530));
    triangle(51, 43, 82, 16, 67, 41, orange);
    triangle(51, 43, 67, 41, 58, 51, rgb(0xffb178));
    triangle(27, 30, 39, 33, 51, 43, rgb(0xf6f7fa));
    c.title(95, 33, "A L B A T R O S S", 19);
    c.line(271, 21, 271, 47, raised);
    c.icon(Icon::plane, 298, 34, 19, muted);
    c.text(317, 34, app.flight.frame().power.tern ? "Tern A1" : app.flight.frame().power.electric ? "E-Cub" : "J3 Cub", 17, label);
    if (button(c,{391,14,137,40},"Inspect flight",Icon::wave,"Black box",
               app.box.active ? Style::selected : Style::outlined,!app.flight.tape().rows.empty(),
               app.flight.tape().rows.empty() ? "Record at least one tick to investigate" :
               "B    Inspect sensors, forces and replay with one switch removed")) app.inspect();
    float center = c.w / 2;
    c.box({center - 184, 12, 368, 44}, background, 10);
    const Icon modes[]{Icon::camera, Icon::horizon, Icon::map};
    const char* names[]{"Chase", "Attitude", "Track"};
    const char* tips[]{"1    Orbit the aircraft", "2    Primary flight instruments",
                       "3    North-up flight path"};
    for (int i = 0; i < 3; i++)
        if (button(c, {center - 180 + 120.f * i, 16, 120, 36}, names[i], modes[i], names[i],
                   !app.listener && !app.prism && !app.box.active && i == app.mode ? Style::selected : Style::plain, true, tips[i])) {
            app.listener.reset();
            app.prism.reset();
            app.box = {};
            app.mode = i;
        }
    if (button(c,{c.w-525,14,104,40},"Listen",Icon::wave,"Listen",app.listener?Style::selected:Style::plain,
               !app.flight.tape().rows.empty(),"L    Inspect a recording at three ground microphones")) app.listen();
    if (button(c, {c.w - 422, 14, 105, 40}, "Open library", Icon::folder, "Flights", Style::plain, true,
               "O    Open the demo or a saved recording"))
        app.browse();
    if (button(c,{c.w-320,14,124,40},"Audio",Icon::wave,
               !app.audioReady ? "Silent" : app.mutedAudio ? "Muted" : "Sound",
               Style::plain,app.audioReady,"V    Toggle stereo sound. Board offline."))
        app.mutedAudio = !app.mutedAudio;
    c.line(c.w - 191, 22, c.w - 191, 46, edge);
    if (app.prism || (app.flight.frame().airspace.mask & front && !app.flight.tape().frontMetres)) {
        if (button(c,{c.w-187,14,104,40},"Prism mode",Icon::branch,"Prism",
                   app.prism?Style::selected:Style::outlined,true,"4    Replay nine gust positions"))
            app.togglePrism();
    } else if (app.flight.tape().frontMetres) {
        c.num(c.w-135,34,std::format("{:+} m",app.flight.tape().frontMetres),16,amber,.5);
    } else {
        if (button(c,{c.w-187,14,104,40},"Systems bench",Icon::board,"Bench",Style::outlined,
                   !app.flight.tape().rows.empty(),app.flight.frame().power.tern ?
                   "T    Jump to Tern gyro acquisition 206" : "T    Inspect the Iron Bird replay bench")) app.bench();
    }
    c.line(c.w - 79, 22, c.w - 79, 46, edge);
    if (button(c, {c.w - 61, 14, 42, 40}, "Help", Icon::keys, "", Style::plain, true,
               "H    Controls and shortcuts"))
        app.toggleHelp();
}

void inspector(const Canvas& c, Session& f, Rect r) {
    c.card(r);
    c.icon(Icon::sliders, r.x + 29, r.y + 28, 21, orange);
    c.title(r.x + 51, r.y + 28, "World & faults", 20);
    const int active = std::popcount(f.pilot.hazards & ~motorEnable);
    c.box({r.right() - 98, r.y + 15, 80, 26}, active ? rgb(0x392820) : soft, 13);
    c.text(r.right() - 58, r.y + 28, std::format("{} active", active), 15, active ? amber : label, .5);
    c.line(r.x + 20, r.y + 55, r.right() - 20, r.y + 55, edge);
    constexpr Icon icons[]{Icon::wind, Icon::wave, Icon::drift, Icon::delay,
                           Icon::loss, Icon::ice,  Icon::snail, Icon::jam, Icon::map, Icon::wind, Icon::wave,
                           Icon::drift, Icon::wind, Icon::plane};
    const char* names[]{"Wind gusts",  "Airspeed noise",  "Bias drift",   "Sensor delay",
                        "Packet loss", "Frozen airspeed", "Slow aileron", "Jammed aileron",
                        "Berlin terrain", "Wind field", "Storm cell", "Thermals", "Gust front", "Wing gradient"};
    const char* values[]{"", "±0.45", "", "40 ms", "10%", "", f.frame().power.tern?"1.50/s":"0.18/s", "", "8 m", "3D", "", "", "", "9 pts"};
    const char* descriptions[]{"Add gusts to the three wind axes",
                               "Add up to 0.45 m/s of probe noise",
                               "Vary the airspeed bias a little each tick",
                               "Delay probe samples by eight ticks",
                               "Drop one in ten packets on average",
                               "Hold the probe value while timestamps advance",
                               f.frame().power.tern ? "Halve aileron travel speed" : "Limit normalized roll movement to 0.18 per second",
                               "Hold the applied roll position",
                               "Use surveyed elevations and stop at low ground or roof clearance",
                               "Apply a synthetic moving wind field. Press 3 to inspect it.",
                               "Moving cloud, rain, lightning and downburst. Track shows the cell footprint.",
                               "Four rising columns with surrounding sink. I shows flow lines.",
                               "An oblique band of rising and sinking air moving across the field",
                               "Apply the measured spanwise gradient to the roll model"};
    static_assert(std::size(icons)==switches.size() && std::size(names)==switches.size() &&
                  std::size(values)==switches.size() && std::size(descriptions)==switches.size());
    float gap = (r.h - 119) / switches.size();
    for (size_t i = 0; i < switches.size(); i++) {
        bool on = (f.pilot.hazards & switches[i].bit) != 0;
        const Rect row{r.x + 10, r.y + 62 + i * gap, r.w - 20, gap - 2};
        auto hit = target(c, row, names[i], !f.replaying(),
                          f.replaying() ? "Recorded input. Take control to change it." : descriptions[i]);
        if (hit.click) {
            f.pilot.hazards ^= switches[i].bit;
            on = !on;
        }
        if (hit.over || hit.holding) c.box(row, hit.holding ? raised : soft, 6);
        hit.focus(c, row);
        auto y = row.cy();
        const bool environment = switches[i].bit & (spatial | relief | gradient);
        c.icon(icons[i], r.x + 30, y, 19, on ? (environment ? cyan : amber) : muted);
        c.text(r.x + 53, y, names[i], 17, on ? ink : label);
        c.num(r.right() - 76, y, values[i], 14, muted, 1);
        float x = r.right() - 57;
        c.box({x, y - 10, 36, 20}, on ? (environment ? cyan : orange) : raised, 10);
        c.dot(x + (on ? 26 : 10), y, 7, on ? background : label);
    }
    const float y = r.bottom() - 26;
    c.line(r.x + 20, y - 25, r.right() - 20, y - 25, edge);
    const auto& a = f.frame().air;
    c.icon(f.replaying() ? Icon::lock : Icon::sliders, r.x + 29, y, 16, muted);
    c.text(r.x + 47, y, f.replaying() ? "Recorded" : "Editable", 15, muted);
    c.num(r.right() - 20, y,
          a.valid ? std::format("VALID  /  {} ms", (f.frame().tick - a.sampled_at) * 5) : "PACKET LOST", 14,
          a.valid ? good : alert, 1);
}

void controls(const Canvas& c, const Session& f, Rect r) {
    c.card(r);
    c.icon(Icon::stick, r.x + 29, r.y + 28, 21, cyan);
    c.title(r.x + 51, r.y + 28, "Controls", 20);
    c.line(r.right() - 150, r.y + 22, r.right() - 150, r.y + 34, amber, 2.5);
    c.text(r.right() - 141, r.y + 28, "Input", 14, label);
    c.box({r.right() - 91, r.y + 26, 13, 4}, cyan, 2);
    c.text(r.right() - 72, r.y + 28, "Applied", 14, label);
    c.line(r.x + 20, r.y + 55, r.right() - 20, r.y + 55, edge);
    auto u = f.pilot.command, v = f.frame().applied;
    auto row = [&](int i, const char* name, double cmd, double applied) {
        float y = r.y + 61 + (i + .5f) * (r.h - 73) / 4;
        c.text(r.x + 21, y, name, 16, label);
        const float left = r.x + 100, end = r.right() - 87, mid = i == 3 ? left : (left + end) * .5f;
        c.box({left, y - 2.5f, end - left, 5}, raised, 2.5);
        for (int j = 0; j <= 4; j++) {
            float x = left + j * (end - left) / 4;
            c.line(x, y - 5, x, y + 5, j == 2 && i != 3 ? muted : raised);
        }
        if (applied != 0) c.line(mid, y, mid + applied * (end - mid), y, cyan, 5);
        float marker = mid + cmd * (end - mid);
        c.box({marker - 1.6f, y - 7, 3.2f, 14}, amber, 1);
        c.num(r.right() - 20, y,
              i == 3 ? std::format("{:.0f}%", applied * 100) : std::format("{:+.2f}", applied), 16, ink, 1);
    };
    row(0, "Pitch", u.pitch, v.pitch);
    row(1, "Roll", u.roll, v.roll);
    row(2, "Yaw", u.yaw, v.yaw);
    row(3, "Throttle", u.throttle, v.throttle);
}

void eventControls(const Canvas& c, Console& app, Rect graph) {
    auto& f = app.flight;
    const auto& ticks = app.events.ticks;
    if (ticks.empty()) return;
    const float x = graph.x + 226, y = graph.y + 28;
    const auto index = std::ranges::upper_bound(ticks, f.index()) - ticks.begin();
    const bool exact = index && ticks[index - 1] == f.index();
    auto title = std::format("Events    {} / {}", index, ticks.size());
    if (exact) {
        auto label = app.events.labelAt(f, f.index());
        if (c.width(label, 16) < 202) title = label;
    }
    c.box({x, y - 18, 286, 36}, soft, 7);
    c.text(x + 143, y, title, 16, exact ? amber : label, .5);
    for (bool next : {false, true}) {
        auto tick = app.events.adjacent(f.index(), next);
        const auto tip =
            tick ? std::format("{}    {}    /    {}", next ? "K" : "J", stamp(tick), app.events.labelAt(f, tick))
            : next ? "No later events"
                   : "No earlier events";
        if (button(c, {next ? x + 248 : x, y - 18, 38, 36}, next ? "Next event" : "Previous event",
                   next ? Icon::step : Icon::back, "", Style::plain, tick != 0, tip.c_str()))
            f.seek(tick);
    }
}

void timeline(const Canvas& c, Console& app, float top) {
    auto& f = app.flight;
    auto n = f.tape().rows.size();
    float left = 26, right = c.w - 26, y = top + 35;
    auto span = std::max(n, size_t(1));
    float playhead = left + (right - left) * f.index() / span;
    int tick = int(f.index());
    c.at(left - 7, top + 21);
    ImGui::SetNextItemWidth((right - left + 14) * c.k);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Color(0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Color(0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Color(0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, Color(0));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Color(0));
    ImGui::BeginDisabled(!n);
    if (ImGui::SliderInt("##scrub", &tick, 0, int(n), "", ImGuiSliderFlags_NoInput)) f.seek(tick);
    ImGui::EndDisabled();
    ImGui::PopStyleColor(5);
    bool over = ImGui::IsItemHovered() || ImGui::IsItemActive();
    c.box({left, y - 2, right - left, 4}, raised, 2);
    if (playhead > left) c.box({left, y - 2, playhead - left, 4}, orange, 2);
    size_t nearby = 0;
    float nearest = 7;
    for (auto at : app.events.ticks) {
        const float x = left + (right - left) * at / span;
        c.box({x - 2, y - 6, 4, 12}, background, 2);
        c.box({x - 1.25f, y - 5, 2.5f, 10}, amber, 1);
        const float dx = std::abs(ImGui::GetMousePos().x / c.k - x);
        if (over && dx < nearest) {
            nearby = at;
            nearest = dx;
        }
    }
    for (size_t i = 0; i <= 120; i++) {
        float x = left + (right - left) * i / 120;
        if (i % 10 == 0) {
            size_t t = n * i / 120;
            auto time = std::format("{:02}:{:02}", t / hz / 60, t / hz % 60);
            if (n >= 12 * hz || i == 0 || i == 120)
                c.num(x, y - 20, n >= 12 * hz ? time : stamp(t), 14,
                      i <= f.index() * 120 / span ? label : muted,
                      i == 0     ? 0
                      : i == 120 ? 1
                                 : .5f);
        } else
            c.line(x, y - 10, x, y - (i % 5 == 0 ? 19 : 14), raised);
    }
    c.dot(playhead, y, over ? 9 : 7, orange);
    c.dot(playhead, y, 3, background);
    if (nearby) {
        ImGui::SetTooltip("%s     /     %s", stamp(nearby).c_str(), app.events.labelAt(f, nearby).c_str());
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            f.seek(nearby);
    } else if (over && n) {
        double q = std::clamp((ImGui::GetMousePos().x / c.k - left) / (right - left), 0.f, 1.f);
        ImGui::SetTooltip("%s     /     tick %zu", stamp(std::lround(n * q)).c_str(),
                          size_t(std::lround(n * q)));
    }
}

void transport(const Canvas& c, Console& app) {
    auto& f = app.flight;
    size_t n = f.tape().rows.size();
    float top = c.h - 118;
    c.box({0, top, c.w, 118}, surface);
    c.line(0, top, c.w, top, edge);
    timeline(c, app, top);
    float y = top + 78;
    if (button(c, {18, y - 19, 40, 38}, "Previous", Icon::back, "", Style::plain, f.index() > 0,
               ",    Previous tick"))
        f.seek(f.index() - 1);
    if (button(c, {66, y - 22, 48, 44}, "Run", f.paused ? Icon::play : Icon::pause, "", Style::primary, true,
               "Space    Play or pause"))
        f.toggle();
    if (button(c, {122, y - 19, 40, 38}, "Step", Icon::step, "", Style::plain,
               !f.replaying() || f.index() < n, ".    Next tick")) {
        f.paused = true;
        app.inputs();
        f.step();
    }
    c.num(184, y, stamp(f.index()), 20, ink);
    c.num(302, y, "/  " + stamp(n), 17, muted);
    const char* rates[]{"0.25×", "0.5×", "1×", "2×", "4×"};
    if (button(c, {452, y - 18, 72, 36}, "Speed", Icon::none, rates[app.rate], Style::filled, true,
               "Cycle playback speed"))
        app.rate = (app.rate + 1) % 5;
    c.line(548, y - 14, 548, y + 14, raised);
    c.dot(574, y, 4.2, f.paused ? amber : good);
    auto status = f.frame().clearance_m < 1 ? "LOW CLR"
                  : f.paused                ? "PAUSED"
                  : f.replaying()           ? "PLAYING"
                                            : "FLYING";
    c.num(588, y, status, 16, f.paused ? amber : good);
    if (!app.error && app.until > ImGui::GetTime()) {
        c.icon(Icon::check, 690, y, 18, good);
        c.clip({704, y - 17, c.w - 1150, 34});
        c.text(708, y, app.message, 14, label);
        c.unclip();
    } else {
        c.num(687, y, app.prism ? "/   PRISM" : f.replaying() ? "/   REPLAY" : "/   MANUAL", 16, label);
        c.num(837, y, std::format("SEED  {}", f.tape().seed), 15, muted);
    }
    if (app.prism) {
        c.num(c.w-313,y,std::format("FRONT {:+} m",Prism::offset(app.prism->selected)),16,label,1);
    } else if (app.ironBird) {
        if (button(c,{c.w-441,y-21,130,42},"Export bench",Icon::save,"CSV",Style::outlined,true,
                   "E    Export all bench signals and fault times")) app.exportBench();
    } else if (button(c, {c.w - 441, y - 21, 130, 42}, "New", Icon::add, "New flight", Style::plain, n > 0,
                      "Save unsaved data and start at 300 m")) app.reset();
    if (button(c, {c.w - 295, y - 21, 102, 42}, "Save", Icon::save, "Save", Style::outlined, n > 0,
               app.prism?"F5    Save selected flight":"F5    Save a copy"))
        app.saveSelected();
    if (f.replaying()) {
        const auto* pose=app.prism && f.index() ?
            app.prism->sweep.sample(f.tape(),app.prism->selected,f.index()) : &f.frame();
        if (button(c, {c.w - 180, y - 21, 156, 42}, "Take", Icon::branch, app.prism?"Fly selected":"Take control", Style::primary,
                   pose && pose->clearance_m >= 1, "Keep the original flight and start a branch here"))
            app.branch();
    } else if (button(c, {c.w - 180, y - 21, 156, 42}, "Flight help", Icon::keys, "Flight keys",
                      Style::outlined))
        app.toggleHelp();
}

void shortcuts(const Canvas& c, Console& app) {
    c.box({0, 0, c.w, c.h}, rgb(0x040608, 177));
    const Rect r{c.w / 2 - 338, c.h / 2 - 268, 676, 536};
    c.card(r);
    c.title(r.x + 28, r.y + 36, app.ironBird?"Iron Bird controls":app.listener?"Listening post controls":app.prism?"Prism controls":"Flight deck controls", 24);
    if (button(c, {r.right() - 61, r.y + 15, 42, 42}, "Close", Icon::close)) app.help = false;
    const char* table[][2] = {{"Space", "Fly or pause"},
                              {"Arrows", app.listener?"Left / right for mic":app.prism?"Left / right to select":"Pitch and roll"},
                              {app.listener?"J":app.prism?"X":"A  D", app.listener?"Power cut":app.prism?"Solo or all flights":"Yaw"},
                              {app.listener||app.prism?"K":"W  S", app.listener?"Cutoff arrival":app.prism?"Widest spread":"Throttle"},
                              {",  .", "Step back or forward"},
                              {"F5", app.prism?"Save selected flight":"Save recording"},
                              {"O", "Open flights"},
                              {"F11", "Fullscreen"},
                              {"1  2  3", "Chase, attitude, track"},
                              {"M", "Toggle track"},
                              {app.listener?"P":"F", app.listener?"Toggle spectrum":"Focus view"},
                              {app.listener?"L":"Drag", app.listener?"Leave listening post":"Orbit the camera"},
                              {"Wheel", "Zoom the view"},
                              {"R", "Reset camera and map"},
                              {app.listener?"V":"G", app.listener?"Mute audio":app.prism?"Toggle trails":"Toggle 3D ghost"},
                              {"C", "Clean view"}};
    const char* ironKeys[][2]={{"Space","Play or pause"},{"1 – 8","Choose instrument"},{"Up/down","Change instrument"},
        {"Left/right","Change component"},{"D","Toggle fault"},{"X","Inject here for 5 s"},{"J","Jump to fault start"},
        {"K","Jump to midpoint"},{",  .","Step one tick"},{"G","Trace sample origin"},{"Z","Cycle scope span"},
        {"Drag","Orbit the rig"},{"Wheel","Zoom the rig"},{"R","Reset camera"},{"E","Export signals and times"},{"Esc","Leave the bench"}};
    auto keys=app.ironBird?ironKeys:table;
    for (int i = 0; i < 16; ++i) {
        float x = r.x + 29 + (i / 8) * 307, y = r.y + 99 + (i % 8) * 43;
        c.box({x, y - 15, 80, 30}, soft, 5);
        c.outline({x, y - 15, 80, 30}, raised, 5);
        c.num(x + 40, y, keys[i][0], 15, ink, .5);
        c.text(x + 93, y, keys[i][1], 16, label);
    }
    c.line(r.x + 28, r.y + 440, r.right() - 28, r.y + 440, edge);
    c.text(r.x + 28, r.y + 468, "Tab navigates controls. Enter selects. Esc returns to flight keys.", 16,
           ink);
    c.text(r.x + 28, r.y + 500, app.ironBird?"Bench faults affect test readings only. Take control restores the original aircraft.":
           "B  Black box    4  Prism    L  Listen    T  Iron Bird    J / K  Events    I  Flow    V  Sound", 15, muted);
}

void library(const Canvas& c, Console& app) {
    c.box({0, 0, c.w, c.h}, rgb(0x040608, 182));
    Rect panel{c.w / 2 - 350, c.h / 2 - 282, 700, 564};
    c.card(panel);
    const auto left = panel.x + 28, top = panel.y;
    c.icon(Icon::folder, left + 12, top + 37, 25, orange);
    c.title(left + 38, top + 37, "Flights", 25);
    if (button(c, {panel.right() - 62, top + 16, 42, 42}, "Close library", Icon::close)) app.library = false;
    const Rect sample{left, top + 76, panel.w - 56, 84};
    auto demo = target(c, sample, "Open sample");
    c.box(sample, demo.over ? raised : soft, 8);
    c.outline(sample, raised, 8);
    c.box({left + 18, sample.y + 18, 48, 48}, rgb(0x3e3029), 9);
    c.icon(Icon::ice, left + 42, sample.cy(), 25, amber);
    c.title(left + 84, sample.y + 29, "The frozen probe", 20);
    c.text(left + 84, sample.y + 55, "Tempelhof   /   Recorded inputs   /   60 seconds", 16, label);
    c.icon(Icon::play, sample.right() - 35, sample.cy(), 24, orange);
    demo.focus(c, sample);
    if (demo.click) app.open({});
    constexpr size_t perPage = 5;
    const auto count = app.recordings.size();
    c.num(left, top + 192, std::format("LOCAL RECORDINGS   /   {}", count), 15, muted);
    if (count > perPage) {
        float x = panel.right() - 145;
        if (button(c, {x - 34, top + 175, 36, 33}, "Earlier", Icon::back, "", Style::plain, app.page > 0))
            --app.page;
        if (button(c, {x + 82, top + 175, 36, 33}, "Later", Icon::step, "", Style::plain,
                   (app.page + 1) * perPage < count))
            ++app.page;
        c.num(x + 41, top + 192, std::format("{} / {}", app.page + 1, (count + perPage - 1) / perPage), 15,
              ink, .5);
    }
    if (!count) c.text(panel.cx(), top + 312, "Press F5 during a flight to save it here.", 17, label, .5);
    for (size_t i = 0; i < perPage && app.page * perPage + i < count; ++i) {
        const auto& item = app.recordings[app.page * perPage + i];
        Rect row{left, top + 215 + i * 52, panel.w - 56, 50};
        auto id = item.file.string();
        auto hit = target(c, row, id.c_str(), true, id.c_str());
        if (hit.over) c.box(row, hover, 6);
        c.icon(Icon::chart, left + 20, row.cy(), 19, cyan);
        c.clip({left + 41, row.y, row.w - 218, row.h});
        c.text(left + 43, row.cy(), item.file.filename().string(), 17, ink);
        c.unclip();
        c.num(row.right() - 52, row.cy(), item.length, 16, label, 1);
        c.icon(Icon::play, row.right() - 17, row.cy(), 15, hit.over ? orange : muted);
        hit.focus(c, row);
        c.line(left, row.bottom(), row.right(), row.bottom(), edge);
        if (hit.click) app.open(item.file);
    }
    c.clip({left, top + 478, panel.w - 56, 82});
    if (!app.libraryError.empty()) {
        c.text(left, top + 500, "Could not open flight", 17, alert);
        c.text(left, top + 528, app.libraryError, 16, label);
    } else {
        c.text(left, top + 502, "Opening a recording saves any new flight data first.", 16, label);
        c.text(left, top + 529, "Every loaded recording is checked against the simulator.", 15, muted);
    }
    c.unclip();
}

void preflight(const Canvas& c, Console& app, Rect r) {
    c.card(r);
    c.icon(Icon::stick, r.x + 31, r.y + 33, 22, cyan);
    c.title(r.x + 53, r.y + 33, "Manual flight", 21);
    c.line(r.x + 21, r.y + 65, r.right() - 21, r.y + 65, edge);
    c.text(r.x + 214, r.y + 33, "Airborne start, 300 m above the field", 16, label);
    if (button(c, {r.right() - 224, r.y + 14, 203, 38}, "Start manually", Icon::play, "Start flight    Space",
               Style::primary))
        app.flight.toggle();
    struct Binding {
        const char* title;
        const char* meaning;
        const char* first;
        const char* second;
    };
    constexpr Binding keys[] = {{"Pitch", "Up / down", "↓", "↑"},
                                {"Roll", "Left / right", "←", "→"},
                                {"Yaw", "Left / right", "A", "D"},
                                {"Throttle", "More / less", "W", "S"}};
    float span = (r.w - 24) / 4;
    for (int i = 0; i < 4; i++) {
        auto [title, meaning, first, second] = keys[i];
        float x = r.x + 24 + i * span, y = r.y + 124;
        if (i) c.line(x - 12, y - 27, x - 12, y + 27, edge);
        for (int j : {0, 1}) {
            Rect cap{x + j * 45, y - 19, 38, 38};
            c.box(cap, raised, 6);
            c.box({cap.x, cap.y, 38, 36}, soft, 6);
            c.outline(cap, raised, 6);
            if (i < 2) {
                int dx = i ? (j ? 1 : -1) : 0, dy = i ? 0 : (j ? -1 : 1);
                float a = cap.cx(), b = cap.cy();
                c.line(a - 7 * dx, b - 7 * dy, a + 7 * dx, b + 7 * dy, ink, 1.8);
                for (float s : {-1.f, 1.f})
                    c.line(a + 7 * dx, b + 7 * dy, a + dx + 6 * s * dy, b + dy + 6 * s * dx, ink, 1.8);
            } else
                c.title(cap.cx(), cap.cy() - 1, j ? second : first, 18, ink, .5);
        }
        c.title(x + 100, y - 12, title, 18);
        c.text(x + 100, y + 12, meaning, 15, muted);
    }
}

void deck(const Canvas& c, Console& app, const Scenery& scene) {
    auto& f = app.flight;
    ImGui::BeginDisabled(app.help || app.library);
    if (!app.ironBird && !app.focus && !(app.prism && app.prism->expand) &&
        !(app.listener && (app.listener->blind || app.listener->clean || app.listener->locating))) header(c, app);
    if (app.ironBird) {
        if (!app.ironBird->draw(c,f,scene)) app.ironBird.reset();
        transport(c,app);
    } else if (app.listener) {
        app.listener->draw(c,f,scene,app.audioReady && !app.mutedAudio && app.rate==2);
        if (!app.listener->blind && !app.listener->clean && !app.listener->locating) transport(c,app);
    } else if (app.prism) {
        app.prism->draw(c,f,scene);
        if (!app.prism->expand && !app.prism->sweep.running()) transport(c,app);
    } else if (app.box.active) {
        if (app.box.draw(c,f,scene,app.camera)) app.save(true,&app.box.trial->tape);
        transport(c,app);
    } else {
        const Rect viewport = app.focus ? Rect{0, 0, c.w, c.h} : Rect{18, 84, c.w - 384, c.h - 416};
        auto& io = ImGui::GetIO();
        if (app.mode == 0) {
            Rect orbit = viewport;
            if (!app.clean) {
                const float top = f.ghost().empty() ? 66 : 108;
                orbit.y += top;
                orbit.h -= top;
            }
            auto hit = target(c, orbit, "Orbit");
            if (hit.holding && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                app.camera.azimuth = std::remainder(app.camera.azimuth - io.MouseDelta.x * .28f / c.k, 360.f);
                app.camera.elevation =
                    std::clamp(app.camera.elevation + io.MouseDelta.y * .19f / c.k, -55.f, 83.f);
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }
            if (hit.over && io.MouseWheel)
                app.camera.distance = std::clamp(app.camera.distance * std::pow(.91f, io.MouseWheel), .61f, app.camera.flow ? 13.f : 2.4f);
            auto kx = c.k * io.DisplayFramebufferScale.x, ky = c.k * io.DisplayFramebufferScale.y;
            const Frame* reference = app.compare && f.index() && f.index() <= f.ghost().size()
                                         ? &f.ghost()[f.index() - 1].frame
                                         : nullptr;
            scene.flyby(f.frame(), reference, app.camera, std::round(viewport.x * kx),
                        std::round((c.h - viewport.bottom()) * ky), std::round(viewport.w * kx),
                        std::round(viewport.h * ky));
        } else if (app.mode == 1)
            attitude(c, f.frame(), viewport);
        else {
            const auto map = target(c, {viewport.x, viewport.y + 66, viewport.w, viewport.h - 66}, "Zoom map");
            if (map.over && io.MouseWheel)
                app.mapZoom = std::clamp(app.mapZoom * std::pow(1.14f, io.MouseWheel), .5f, 6.f);
            groundTrack(c, f, viewport, scene.aerial(), app.mapZoom);
        }
        if (!app.clean) overlay(c, f, viewport, app.mode == 2, app.mode == 0);
        if (!app.clean && app.mode == 0 && !f.ghost().empty()) {
            Rect badge{viewport.x + 18, viewport.y + 72, 174, 32};
            const bool ended = f.index() > f.ghost().size();
            const auto hit = target(c, badge, "Show original", !ended, "G    Toggle the original aircraft");
            if (hit.click) app.compare = !app.compare;
            const auto color = ended ? muted : app.compare ? ghost : label;
            auto& current = f.frame().truth;
            const auto& past = ended || !f.index() ? current : f.ghost()[f.index() - 1].frame.truth;
            const auto dist =
                std::hypot((current.longitude_deg - past.longitude_deg) * 67810,
                           (current.latitude_deg - past.latitude_deg) * 111320, current.altitude_m - past.altitude_m);
            c.box(badge, hit.over ? hover : glass, 6);
            hit.focus(c, badge);
            c.icon(Icon::branch, badge.x + 17, badge.cy(), 17, color);
            c.num(badge.x + 31, badge.cy(),
                  ended         ? "Original ended"
                  : app.compare ? std::format("Ghost   {:.1f} m", dist)
                                : "Ghost hidden",
                  15, color);
        }
        if (!app.clean && app.mode==0 && (f.frame().airspace.mask & spatial) &&
            button(c,{viewport.right()-248,viewport.y+16,140,36},"Flow lines",Icon::wind,
                   app.camera.flow ? "Flow on   I" : "Flow off   I",Style::glass,true,
                   "I    Show spatial wind. Cyan rises, orange sinks. Scroll to pull back."))
            app.camera.flow=!app.camera.flow;
        if (!app.clean && app.mode != 1 &&
            button(c, {viewport.right() - 100, viewport.y + 16, 36, 36}, "Recenter", Icon::reset, "",
                   Style::glass, true, "R    Reset camera and map")) {
            app.camera = View{.flow=app.camera.flow};
            app.mapZoom = 1;
        }
        bool expand = !app.clean && button(c, {viewport.right() - 53, viewport.y + 16, 36, 36}, "Focus",
                                           app.focus ? Icon::minimize : Icon::maximize, "", Style::glass, true,
                                           "F    Focus view");
        if (!app.focus) {
            Rect graph{18, c.h - 318, viewport.w, 184};
            if (f.tape().rows.empty())
                preflight(c, app, graph);
            else {
                history(c, f, graph, app.graphPage);
                eventControls(c, app, graph);
            }
            inspector(c, f, {c.w - 350, 84, 332, c.h - 458});
            controls(c, f, {c.w - 350, c.h - 360, 332, 226});
            transport(c, app);
        } else if (f.paused && !app.clean) {
            float y = viewport.y + (app.mode == 2 && !f.ghost().empty() ? 108 : 64);
            c.box({viewport.cx() - 129, y, 258, 34}, glass, 6);
            c.num(viewport.cx(), y + 17, "PAUSED    /    SPACE TO PLAY", 15, ink, .5);
        }
        if (expand) app.focus = !app.focus;
    }
    ImGui::EndDisabled();
    if (app.library || app.help) {
        // Isolate hits from the viewport's drag target, including disabled
        // items, which still participate in Dear ImGui's hover arbitration.
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        if (ImGui::Begin("##Flight overlay", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoScrollWithMouse)) {
            Canvas overlayCanvas = c;
            overlayCanvas.d = ImGui::GetWindowDrawList();
            if (app.library)
                library(overlayCanvas, app);
            else
                shortcuts(overlayCanvas, app);
        }
        ImGui::End();
    } else if (app.error || (app.focus && !app.clean && app.until > ImGui::GetTime()) || app.navigation) {
        auto msg = app.navigation && !app.error
                       ? "Tab to navigate    /    Enter to select    /    Esc to return"
                       : app.message;
        float w = std::min(c.w - 64, c.width(msg, 16) + 56);
        Rect toast{c.w / 2 - w / 2, app.focus ? c.h - 148 : 154, w, 41};
        c.box(toast, soft, 7);
        c.outline(toast, app.error ? alert : raised, 7);
        c.clip(toast);
        c.text(toast.cx(), toast.cy(), msg, 16, app.error ? alert : ink, .5);
        c.unclip();
    }
}
void drawDeck(Desktop& desktop, Console& app, Scenery& scene, ImVec2 size, float scale) {
    glClearColor(11 / 255.f, 14 / 255.f, 18 / 255.f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    ImGui::PushFont(desktop.sans, 17 * scale);
    if (ImGui::Begin("Flight deck", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                         ImGuiWindowFlags_NoBackground)) {
        const Canvas c{ImGui::GetWindowDrawList(),
                       desktop.sans,
                       desktop.mono,
                       desktop.bold,
                       scale,
                       size.x / scale,
                       size.y / scale};
        deck(c, app, scene);
    }
    ImGui::End();
    ImGui::PopFont();
}
} // namespace

// Fixed-time capture for an external encoder. No wall clock, input or audio device.
void renderFrames(Tape tape, Film film) {
    constexpr int width = 1440, height = 900, fps = 25;
    static_assert(hz % fps == 0);
    if (isatty(STDOUT_FILENO) || tape.rows.empty())
        throw std::invalid_argument("Pipe --render-frames from a nonempty tape to a video encoder");
    Desktop desktop;
    desktop.init(true);
    int w{}, h{};
    if (!SDL_GetWindowSizeInPixels(desktop.window, &w, &h) || w != width || h != height)
        throw std::runtime_error("Video export requires a 1440 by 900 framebuffer");
    SDL_GL_SetSwapInterval(0);
    Scenery scene;
    Console app(std::move(tape));
    app.audioReady = true; // Paired with --render-audio in the exported movie.
    auto& flight = app.flight;
    app.initView();
    if (film==Film::Iron) {
        if (flight.tape().drive==Drive::piston || flight.tape().drive==Drive::tern || flight.tape().rows.size()<30*hz)
            throw std::invalid_argument("Iron Bird tour requires a 30 s or longer electric recording");
        app.bench();
    }
    if (film==Film::Listening || film==Film::Backtrace) app.listener=std::make_unique<Listener>(flight.tape());
    if (film==Film::Backtrace) {
        app.listener->locate(flight);
        if (!app.listener->fix.valid || !app.listener->post.cutoff)
            throw std::invalid_argument("Backtrace film requires a detected, recorded cutoff");
    }
    if (film==Film::Prism) {
        app.prism=std::make_unique<PrismPanel>(flight.tape());
        app.prism->update(flight,SIZE_MAX);
    }
    if (film==Film::Comparison) {
        app.box.open(flight,true);
        app.box.update(flight.tape(),flight.tape().rows.size());
        if (!app.box.trial) throw std::invalid_argument(app.box.failure.empty() ?
            "Recording has no active switches" : app.box.failure);
        app.box.split=true;
        if (app.box.selected==storm) app.box.metric=4;
    }
    app.events.update(flight);
    theme(1);
    std::vector<char> pixels(width * height * 4);
    const int frames=film==Film::Backtrace?16*fps:film==Film::Iron?6*iron::Count*fps:0;
    for (int frame=0;frames ? frame<frames : flight.index()<flight.tape().rows.size();++frame) {
        if (film==Film::Iron) {
            auto& panel=*app.ironBird;
            int shot=frame/(6*fps),local=frame%(6*fps);
            if (!local) {
                panel.select(shot);
                panel.rack.mask=1u<<shot;
                panel.rack.rebuild(flight.tape());
                panel.span=shot==iron::Accel?1:0;
            }
            flight.seek(panel.rack.begin[shot]-hz/2+local*(hz/fps));
            flight.paused=false;
            panel.view.azimuth=148.f+frame*.45f;
            panel.view.elevation=26.f+7*std::cos(panel.view.azimuth*.034906585f);
        } else if (film==Film::Backtrace) {
            // Replay the instrument, leaving the aircraft and its recording paused.
            auto& view=*app.listener;
            view.offset=view.duration*std::max(0.,1.-double(frame)/(5*fps));
            view.revealed=frame>=6*fps;
            view.closeup=frame>=8*fps && frame<14*fps;
            if (frame==8*fps || frame==11*fps || frame==14*fps) {
                view.skew=frame==8*fps;
                view.ignoreWind=frame==11*fps;
                view.refit();
            }
        } else {
            for (unsigned i = 0; i < hz / fps && flight.index() < flight.tape().rows.size(); ++i)
                flight.step();
            flight.paused = false;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        drawDeck(desktop, app, scene, {width, height}, 1);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (!std::cout.write(pixels.data(), pixels.size())) throw std::runtime_error("Video pipe failed");
        SDL_GL_SwapWindow(desktop.window);
    }
    if (!std::cout.flush()) throw std::runtime_error("Cannot finish video stream");
}

void display(Tape tape, const fs::path& screenshot, bool berlin, size_t tick, bool inspect, bool oceanStart, bool prism, bool listen,bool locate,bool bench) {
    if (bench && tape.drive==Drive::tern)
        throw std::invalid_argument("Use --replay with Tern and press T for the rig trace");
    Desktop desktop;
    desktop.init(!screenshot.empty());
    Scenery scene;
    Console app(std::move(tape));
    Speakers speakers;
    if (screenshot.empty()) speakers.start();
    app.audioReady = speakers.stream != nullptr;
    if (berlin) {
        app.flight.pilot.hazards = oceanStart ? ocean : relief | weather;
        if (app.flight.frame().power.electric) app.flight.pilot.hazards |= storm;
        app.flight.step();
    }
    app.initView();
    if (bench) {
        app.bench();
        app.flight.seek(tick==SIZE_MAX?2500:tick);
    } else if (listen) {
        app.listener=std::make_unique<Listener>(app.flight.tape());
        auto cutoff=app.listener->post.cutoff;
        if (tick==SIZE_MAX) tick=cutoff?cutoff+60:1;
        app.flight.seek(tick);
        if (locate) app.listener->locate(app.flight);
    } else if (prism) {
        app.prism=std::make_unique<PrismPanel>(app.flight.tape());
        if (tick==SIZE_MAX) app.prism->jump=true;
        else app.flight.seek(tick);
        if (!screenshot.empty()) app.prism->update(app.flight,SIZE_MAX);
    } else if (inspect || !screenshot.empty()) app.flight.seek(tick);
    if (inspect) {
        if (app.flight.tape().rows.empty()) throw std::invalid_argument("No samples to inspect");
        app.box.open(app.flight,true);
        if (!screenshot.empty()) app.box.update(app.flight.tape(),app.flight.tape().rows.size());
    }
    else if (!bench && !listen && !prism && screenshot.empty() && app.flight.replaying() && (app.oceanPreset || app.flight.tape().drive != Drive::piston)) app.flight.seek(tick);
    auto last = Clock::now();
    double carry = 0;
    bool exiting = false;
    float previousScale = 0;
    int idle = 0;
    while (!exiting) {
        SDL_Event e;
        // A paused deck can wait for input. Keep timeouts for tooltips and
        // short-lived notifications, then draw immediately on the next event.
        bool working = app.box.trial && app.box.trial->running();
        if (working) app.box.update(app.flight.tape(),720);
        if (app.prism && app.prism->sweep.running()) {
            working=true;
            try { app.prism->update(app.flight,1600); }
            catch (const std::exception& e) { app.prism.reset(); app.notify(e.what(),true); }
        }
        if (!working && app.flight.paused && idle > 4) SDL_WaitEventTimeout(nullptr, 140);
        if (!app.flight.paused)
            idle = 0;
        else if (idle < 5)
            ++idle;
        while (SDL_PollEvent(&e)) {
            idle = 0;
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_F11 && !e.key.repeat)
                SDL_SetWindowFullscreen(desktop.window,
                                        !(SDL_GetWindowFlags(desktop.window) & SDL_WINDOW_FULLSCREEN));
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) exiting = app.save();
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) app.flight.paused = true;
        }
        if (exiting) break;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        auto& io = ImGui::GetIO();
        if (app.navigation)
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        else
            io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
        const auto size = io.DisplaySize;
        if (size.x <= 0 || size.y <= 0) {
            SDL_Delay(32);
            last = Clock::now();
            continue;
        }
        float scale = std::min(size.x / 1440, size.y / 900);
        if (scale != previousScale) {
            theme(scale);
            previousScale = scale;
        }
        ImGui::NewFrame();
        app.events.update(app.flight);
        const bool wasPaused = app.flight.paused;
        app.keys();
        const auto now = Clock::now();
        if (wasPaused || app.flight.paused)
            carry = 0;
        else
            carry +=
                std::min(.10, std::chrono::duration<double>(now - last).count()) * Console::speeds[app.rate];
        last = now;
        while (!app.flight.paused && carry >= dt) {
            app.inputs();
            app.flight.step();
            carry -= dt;
        }
        drawDeck(desktop, app, scene, size, scale);
        speakers.update(app.flight.frame(),app.camera,!app.ironBird && !app.flight.paused && !app.mutedAudio && !exiting,
                        app.listener.get(),Console::speeds[app.rate]);
        desktop.render(screenshot);
        if (!screenshot.empty()) break;
        if (!working && app.flight.paused) SDL_Delay(12);
    }
}
} // namespace albatross
