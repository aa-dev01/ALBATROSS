// Feed SDL events between offscreen OpenGL frames. The linker hook is
// used only in this test executable. No live input or user recordings are read.
#include "recording.hpp"
#include <SDL3/SDL.h>
#include <GL/gl.h>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace albatross;
namespace fs = std::filesystem;
namespace {
bool electric{};
bool oceanTest{};
bool prismTest{};
bool listenTest{};
bool locateTest{};
bool ironTest{};
bool ternTest{};
bool heardSignal{};
bool inspect{};
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void key(SDL_WindowID id, SDL_Keycode code, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.windowID = id;
    e.key.key = code;
    e.key.scancode = SDL_GetScancodeFromKey(code, nullptr);
    e.key.down = down;
    require(SDL_PushEvent(&e), "push key event");
}
void motion(SDL_WindowID id, float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = id;
    e.motion.x = x;
    e.motion.y = y;
    require(SDL_PushEvent(&e), "move cursor");
}
void mouse(SDL_WindowID id, float x, float y, bool down) {
    motion(id, x, y);
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = id;
    e.button.x = x;
    e.button.y = y;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = down;
    require(SDL_PushEvent(&e), "push click");
}
std::vector<unsigned char> pixels(SDL_Window* window) {
    int w, h;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    std::vector<unsigned char> rgba(4 * w * h);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return rgba;
}
// Compare the visible frame, allowing rasterization noise along triangle
// edges. Simulation rows are checked independently by exact replay.
double changed(SDL_Window* window, const std::vector<unsigned char>& before) {
    auto after = pixels(window);
    require(after.size() == before.size(), "unexpected frame resize");
    size_t count{};
    for (size_t i = 0; i < after.size(); i += 4) {
        for (size_t c = i; c < i + 3; ++c) {
            if (std::abs(int(after[c]) - before[c]) > 4) {
                ++count;
                break;
            }
        }
    }
    return 4. * count / after.size();
}
void capture(SDL_Window* window, const char* name) {
    const char* dir = std::getenv("ALBATROSS_TEST_FRAMES");
    if (!dir) return;
    int w, h;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    auto* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    require(surface, "capture allocation");
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
    const auto path = fs::path(dir) / (std::string(name) + ".bmp");
    require(SDL_FlipSurface(surface, SDL_FLIP_VERTICAL) && SDL_SaveBMP(surface, path.c_str()), "capture");
    SDL_DestroySurface(surface);
}
} // namespace

// Check the float playback stream before the dummy device discards it.
extern "C" bool __real_SDL_PutAudioStreamData(SDL_AudioStream*,const void*,int);
extern "C" bool __wrap_SDL_PutAudioStreamData(SDL_AudioStream* stream,const void* data,int bytes) {
    bool ok=__real_SDL_PutAudioStreamData(stream,data,bytes);
    if (ok && listenTest && !heardSignal) {
        const auto* samples=static_cast<const float*>(data);
        for (int i=0;i<bytes/int(sizeof(float));++i)
            if (samples[i]>.001f || samples[i]<-.001f) { heardSignal=true; break; }
    }
    return ok;
}
// The offscreen EGL backend keeps its initial pbuffer even if SDL changes
// the logical window size. Allocate the widest surface required by the test.
extern "C" SDL_Window* __real_SDL_CreateWindow(const char*, int, int, SDL_WindowFlags);
extern "C" SDL_Window* __wrap_SDL_CreateWindow(const char* title, int, int, SDL_WindowFlags flags) {
    return __real_SDL_CreateWindow(title, 1700, 900, flags);
}
extern "C" bool __real_SDL_GL_SwapWindow(SDL_Window*);
extern "C" bool __wrap_SDL_GL_SwapWindow(SDL_Window* window) {
    static int frame = -1;
    static std::vector<unsigned char> reference;
    auto id = SDL_GetWindowID(window);
    if (ternTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 2: reference=pixels(window); break;
        case 3: case 4: key(id,SDLK_T,frame==3); break;
        case 6:
            require(changed(window,reference)>.01,"Tern jump ignored");
            capture(window,"tern-loss");
            SDL_SetWindowSize(window,1080,675);
            break;
        case 8: capture(window,"tern-small"); SDL_SetWindowSize(window,1440,900); break;
        case 10: case 11: mouse(id,1340,860,frame==10); break;
        case 13: key(id,SDLK_LEFT,true); break;
        case 14: case 15: case 16: case 17: case 18: case 19:
            key(id,SDLK_PERIOD,frame%2==0); break;
        case 20: key(id,SDLK_LEFT,false); break;
        case 21: capture(window,"tern-branch"); break;
        case 22: {
            SDL_Event e{};
            e.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&e),"quit Tern");
            break;
        }
        default: require(frame<25,"Tern did not close");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (ironTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 2: capture(window,"pitot"); reference=pixels(window); break;
        case 3: case 4: key(id,SDLK_D,frame==3); break;
        case 5: require(changed(window,reference)>.025,"fault switch ignored"); capture(window,"clear"); break;
        case 6: case 7: key(id,SDLK_5,frame==6); break;
        case 8: case 9: key(id,SDLK_K,frame==8); break;
        case 10: case 11: mouse(id,980,35,frame==10); break;
        case 13: capture(window,"gnss"); SDL_SetWindowSize(window,1080,675); break;
        case 15: capture(window,"small"); SDL_SetWindowSize(window,1700,800); break;
        case 17: capture(window,"wide"); SDL_SetWindowSize(window,1440,900); break;
        case 19: case 20: key(id,SDLK_4,frame==19); break;
        case 21: case 22: key(id,SDLK_X,frame==21); break;
        case 23: case 24: key(id,SDLK_Z,frame==23); break;
        case 25: capture(window,"vibration"); break;
        case 26: case 27: key(id,SDLK_E,frame==26); break;
        case 28: case 29: key(id,SDLK_H,frame==28); break;
        case 30: capture(window,"help"); break;
        case 31: case 32: key(id,SDLK_ESCAPE,frame==31); break;
        case 33: case 34: mouse(id,1315,735,frame==33); break;
        case 36: case 37: key(id,SDLK_J,frame==36); break;
        case 38: case 39: key(id,SDLK_K,frame==38); break;
        case 40: case 41: key(id,SDLK_G,frame==40); break;
        case 42: capture(window,"origin"); break;
        case 43: case 44: mouse(id,1340,860,frame==43); break;
        case 46: case 47: key(id,SDLK_PERIOD,frame==46); break;
        case 49: {
            SDL_Event e{};
            e.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&e),"quit Iron Bird");
            break;
        }
        default: require(frame<53,"bench did not close");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (locateTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 2: capture(window,"array"); reference=pixels(window); break;
        case 3: case 4: key(id,SDLK_SPACE,frame==3); break;
        case 5: case 6: case 7: SDL_Delay(60); break;
        case 8:
            require(changed(window,reference)>.025,"reverse animation did not move");
            capture(window,"reverse"); break;
        case 9: case 10: key(id,SDLK_D,frame==9); break;
        case 11: case 12: mouse(id,1170,30,frame==11); break;
        case 13: case 14: key(id,SDLK_Z,frame==13); break;
        case 15:
            require(changed(window,reference)>.4,"missing zoomed comparison");
            capture(window,"skew"); reference=pixels(window); break;
        case 16: case 17: key(id,SDLK_D,frame==16); break;
        case 18: case 19: key(id,SDLK_W,frame==18); break;
        case 20:
            require(changed(window,reference)>.03,"wind and clock controls ignored");
            capture(window,"calm"); break;
        case 21: case 22: key(id,SDLK_W,frame==21); break;
        case 23: case 24: key(id,SDLK_Z,frame==23); break;
        case 25:
            capture(window,"reveal");
            SDL_SetWindowSize(window,1080,675); break;
        case 27: capture(window,"narrow"); SDL_SetWindowSize(window,1700,800); break;
        case 29: capture(window,"wide"); SDL_SetWindowSize(window,1440,900); break;
        case 31: case 32: key(id,SDLK_J,frame==31); break;
        case 34: case 35: mouse(id,1340,860,frame==34); break;
        case 37: case 38: key(id,SDLK_PERIOD,frame==37); break;
        case 40: {
            SDL_Event e{};
            e.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&e),"quit locator");
            break;
        }
        default: require(frame<43,"locator did not close");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (listenTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 2:
            capture(window,"listening");
            reference=pixels(window);
            key(id,SDLK_P,true);
            break;
        case 3: key(id,SDLK_P,false); break;
        case 4:
            require(changed(window,reference)>.07,"signal mode unchanged");
            capture(window,"waves");
            key(id,SDLK_P,true);
            break;
        case 5: key(id,SDLK_P,false); break;
        case 6:
        case 7: mouse(id,895,112,frame==6); break;
        case 9:
            require(changed(window,reference)>.5,"blind test did not hide timing cues");
            capture(window,"blind");
            break;
        case 10: case 11: case 12: case 13:
            // Let the audio device drain several buffers before marking.
            SDL_Delay(25);
            break;
        case 14:
            require(heardSignal,"blind test did not submit audible samples to SDL");
            key(id,SDLK_SPACE,true);
            break;
        case 15: key(id,SDLK_SPACE,false); break;
        case 16: capture(window,"marked"); break;
        case 17:
        case 18: mouse(id,1170,430,frame==17); break;
        case 19:
        case 20: key(id,SDLK_K,frame==19); break;
        case 21:
            capture(window,"west");
            SDL_SetWindowSize(window,1080,675);
            break;
        case 23: capture(window,"listen-small"); break;
        case 24: SDL_SetWindowSize(window,1440,900); break;
        case 26:
        case 27: key(id,SDLK_LEFT,frame==26); break;
        case 28:
        case 29: key(id,SDLK_K,frame==28); break;
        case 30: capture(window,"east"); reference=pixels(window); break;
        case 31:
        case 32: mouse(id,1315,725,frame==31); break;
        case 33: require(changed(window,reference)>.025,"acoustic wind did not affect signal"); break;
        case 34:
        case 35: mouse(id,1315,725,frame==34); break;
        case 37:
        case 38: mouse(id,1340,860,frame==37); break;
        case 40:
        case 41: key(id,SDLK_PERIOD,frame==40); break;
        case 43: {
            SDL_Event e{};
            e.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&e),"quit listening post");
            break;
        }
        default: require(frame<46,"listening post did not close");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (prismTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 64:
            capture(window,"prism-peak");
            reference=pixels(window);
            key(id,SDLK_G,true);
            break;
        case 65: key(id,SDLK_G,false); break;
        case 66:
            require(changed(window,reference)>.002,"trails missing");
            key(id,SDLK_G,true);
            break;
        case 67: key(id,SDLK_G,false); break;
        case 68:
        case 69: mouse(id,186,268,frame==68); break; // projected -12 m aircraft
        case 70:
        case 71: key(id,SDLK_F5,frame==70); break;
        case 72:
        case 73: key(id,SDLK_X,frame==72); break;
        case 74:
            require(changed(window,reference)>.15,"solo failed");
            capture(window,"prism-solo");
            key(id,SDLK_X,true);
            break;
        case 75: key(id,SDLK_X,false); break;
        case 76:
        case 77: key(id,SDLK_C,frame==76); break;
        case 78: capture(window,"prism-clean"); break;
        case 79:
        case 80: key(id,SDLK_C,frame==79); break;
        case 81: SDL_SetWindowSize(window,1080,675); break;
        case 83: capture(window,"prism-small"); break;
        case 84: SDL_SetWindowSize(window,1440,900); break;
        case 86:
        case 87: mouse(id,1190,475,frame==86); break; // +18 m
        case 88:
        case 89: mouse(id,541,690,frame==88); break;
        case 90: capture(window,"prism-half"); break;
        case 91:
        case 92: key(id,SDLK_K,frame==91); break;
        case 93:
        case 94: mouse(id,1340,860,frame==93); break;
        case 96:
        case 97: key(id,SDLK_PERIOD,frame==96); break;
        case 98: capture(window,"prism-flying"); break;
        case 99: {
            SDL_Event e{};
            e.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&e),"quit Prism");
            break;
        }
        default: require(frame<102,"Prism failed to close");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (oceanTest) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 1:
        case 2: key(id,SDLK_K,frame==1); break;
        case 3:
            capture(window,"ocean-peak");
            reference=pixels(window);
            key(id,SDLK_I,true);
            break;
        case 4: key(id,SDLK_I,false); break;
        case 5:
            require(changed(window,reference)>.002,"flow did not disappear");
            key(id,SDLK_I,true);
            break;
        case 6: key(id,SDLK_I,false); break;
        case 7:
            require(changed(window,reference)<.0001,"flow changed while paused");
            motion(id,550,340);
            break;
        case 8: {
            SDL_Event e{};
            e.type=SDL_EVENT_MOUSE_WHEEL;
            e.wheel.windowID=id;
            e.wheel.y=-24;
            require(SDL_PushEvent(&e),"zoom out");
            break;
        }
        case 10:
            require(changed(window,reference)>.15,"missing wide view");
            capture(window,"ocean-wide");
            key(id,SDLK_3,true);
            break;
        case 11: key(id,SDLK_3,false); break;
        case 12: motion(id,689,355); break;
        case 14: capture(window,"ocean-track"); break;
        case 15:
        case 16: mouse(id,1340,860,frame==15); break;
        case 18:
        case 19: mouse(id,1380,457,frame==18); break;
        case 21:
        case 22: key(id,SDLK_PERIOD,frame==21); break;
        case 24: {
            SDL_Event quit{};
            quit.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&quit),"quit ocean");
            break;
        }
        default: require(frame<27,"ocean deck failed to exit");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (inspect) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window,1440,900); break;
        case 18:
            capture(window,electric?"ledger":"lineage");
            reference=pixels(window);
            key(id,SDLK_X,true);
            break;
        case 19: key(id,SDLK_X,false); break;
        case 20:
            require(changed(window,reference)>.1,"missing split comparison");
            capture(window,electric?"storm-split":"probe-split");
            break;
        case 21:
        case 22: mouse(id,1342,515,frame==21); break; // Save B
        case 23:
        case 24: mouse(id,1161,679,frame==23); break; // first different packet
        case 25:
        case 26: mouse(id,835,545,frame==25); break; // 100 ms
        case 27:
            capture(window,electric?"storm-packet":"delayed");
            if (electric) key(id,SDLK_P,true);
            else mouse(id,1300,170,true); // original sample
            break;
        case 28:
            if (electric) key(id,SDLK_P,false);
            else mouse(id,1300,170,false);
            break;
        case 29: SDL_SetWindowSize(window,1080,675); break;
        case 31: capture(window,electric?"small-storm":"small-box"); break;
        case 32: SDL_SetWindowSize(window,1440,900); break;
        case 34:
        case 35: mouse(id,1340,860,frame==34); break; // Take control of A
        case 36:
        case 37: key(id,SDLK_F5,frame==36); break;
        case 38:
        case 39: key(id,SDLK_B,frame==38); break;
        case 40: capture(window,electric?"reopen-storm":"reopen-box"); break;
        case 41:
        case 42: mouse(id,294,112,frame==41); break; // exact tick popup
        case 45: {
            SDL_Event input{};
            input.type=SDL_EVENT_TEXT_INPUT;
            input.text.windowID=id;
            input.text.text="31";
            require(SDL_PushEvent(&input),"type a tick");
            break;
        }
        case 46: capture(window,electric?"seek-electric":"seek-box"); break;
        case 47:
        case 48: key(id,SDLK_RETURN,frame==47); break;
        case 50:
        case 51: mouse(id,1340,860,frame==50); break;
        case 52:
        case 53: key(id,SDLK_F5,frame==52); break;
        case 55: {
            SDL_Event quit{};
            quit.type=SDL_EVENT_QUIT;
            require(SDL_PushEvent(&quit),"quit inspector");
            break;
        }
        default: require(frame<58,"failed to exit inspector");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    if (electric) {
        switch (++frame) {
        case 0: SDL_SetWindowSize(window, 1440, 900); break;
        case 1:
        case 2: key(id, SDLK_K, frame == 1); break;
        case 3:
            capture(window, "empty");
            reference = pixels(window);
            key(id, SDLK_P, true);
            break;
        case 4: key(id, SDLK_P, false); break;
        case 5:
            require(changed(window, reference) > .001, "power graph did not switch");
            key(id, SDLK_P, true);
            break;
        case 6: key(id, SDLK_P, false); break;
        case 7:
            require(changed(window, reference) < .0001, "power graph did not return");
            key(id, SDLK_V, true);
            break;
        case 8: key(id, SDLK_V, false); break;
        case 9:
            require(changed(window, reference) > .00005, "mute did not change");
            key(id, SDLK_3, true);
            break;
        case 10: key(id, SDLK_3, false); break;
        case 11:
            require(changed(window, reference) > .2, "storm track missing");
            capture(window, "cell");
            break;
        case 12:
        case 13: mouse(id, 1340, 860, frame == 12); break;
        case 14:
        case 15: key(id, SDLK_PERIOD, frame == 14); break;
        case 16: {
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            require(SDL_PushEvent(&quit), "quit electric");
            break;
        }
        default: require(frame < 19, "electric deck failed to exit");
        }
        return __real_SDL_GL_SwapWindow(window);
    }
    switch (++frame) {
    case 0: SDL_SetWindowSize(window, 1440, 900); break;
    case 1:
    case 2: mouse(id, 720, 817, frame == 1); break; // scrub halfway
    case 3: capture(window, "scrub"); break;
    case 4:
    case 5: mouse(id, 1340, 860, frame == 4); break; // take control
    case 7:
    case 8: mouse(id, 1380, 158, frame == 7); break; // gusts
    case 10:
    case 11:
        key(id, SDLK_RIGHT, frame == 10);
        key(id, SDLK_PERIOD, frame == 10);
        break;
    case 13:
    case 14: key(id, SDLK_M, frame == 13); break;
    case 15:
        capture(window, "track");
        SDL_SetWindowSize(window, 1080, 675);
        break;
    case 18:
    case 19: key(id, SDLK_F5, frame == 18); break;
    case 20:
        capture(window, "small");
        SDL_SetWindowSize(window, 1700, 800);
        break;
    case 21:
    case 22: key(id, SDLK_2, frame == 21); break;
    case 23: capture(window, "attitude"); break;
    case 24:
    case 25: key(id, SDLK_H, frame == 24); break;
    case 26: capture(window, "help"); break;
    case 27:
    case 28: key(id, SDLK_ESCAPE, frame == 27); break;
    case 29:
    case 30: key(id, SDLK_1, frame == 29); break;
    case 31: SDL_SetWindowSize(window, 1440, 900); break;
    case 33:
    case 34: mouse(id, 1050, 860, frame == 33); break; // new flight
    case 35:
    case 36: key(id, SDLK_F, frame == 35); break;
    case 37: capture(window, "focus"); break;
    case 38:
    case 39: key(id, SDLK_F, frame == 38); break;
    case 40: capture(window, "start"); break;
    case 41:
    case 42: key(id, SDLK_PERIOD, frame == 41); break;
    case 43:
        std::ofstream("runs/broken.alb") << "Invalid tape\n";
        fs::last_write_time("runs/broken.alb", fs::file_time_type::clock::now() + std::chrono::seconds(1));
        break;
    case 44:
    case 45: key(id, SDLK_O, frame == 44); break;
    case 46: capture(window, "flights"); break;
    case 47:
    case 48: mouse(id, 680, 408, frame == 47); break; // invalid file
    case 49: capture(window, "rejected"); break;
    case 50:
    case 51: mouse(id, 680, 283, frame == 50); break; // sample, autosave
    case 52: capture(window, "sample"); break;
    case 53:
    case 54: mouse(id, 564, 696, frame == 53); break; // graph seek to ~5 s
    case 55: capture(window, "seek"); break;
    case 56:
    case 57: mouse(id, 1340, 860, frame == 56); break; // take control
    case 58:
    case 59: key(id, SDLK_F5, frame == 58); break;
    case 60:
        key(id, SDLK_SPACE, true);
        key(id, SDLK_LEFT, true);
        break;
    case 61: key(id, SDLK_SPACE, false); break;
    case 68: key(id, SDLK_LEFT, false); break;
    case 80:
    case 81: key(id, SDLK_SPACE, frame == 80); break;
    case 82: capture(window, "ghost"); break;
    case 83:
    case 84: key(id, SDLK_C, frame == 83); break;
    case 85:
        capture(window, "clean");
        reference = pixels(window);
        break;
    case 86:
    case 87: key(id, SDLK_G, frame == 86); break;
    case 88:
        capture(window, "solo");
        require(changed(window, reference) > .002, "original aircraft missing from clean scene");
        reference = pixels(window);
        mouse(id, 640, 420, true);
        break;
    case 89: motion(id, 905, 484); break;
    case 90: mouse(id, 905, 484, false); break;
    case 91:
        capture(window, "orbit");
        require(changed(window, reference) > .2, "camera did not orbit");
        key(id, SDLK_R, true);
        break;
    case 92: key(id, SDLK_R, false); break;
    case 93:
        capture(window, "reset");
        require(changed(window, reference) < .0001, "reset failed to restore the camera");
        key(id, SDLK_O, true);
        break;
    case 94: key(id, SDLK_O, false); break;
    case 95:
    case 96: mouse(id, 680, 283, frame == 95); break;
    case 97:
    case 98: key(id, SDLK_K, frame == 97); break; // gusts on
    case 99:
    case 100: mouse(id, 511, 610, frame == 99); break; // freeze on
    case 101:
    case 102: key(id, SDLK_K, frame == 101); break; // freeze off
    case 103:
    case 104: key(id, SDLK_J, frame == 103); break;
    case 105: capture(window, "event"); break;
    case 106:
    case 107: mouse(id, 1340, 860, frame == 106); break;
    case 108:
    case 109: key(id, SDLK_F5, frame == 108); break;
    case 110:
    case 111: mouse(id, 1380, 342, frame == 110); break; // terrain
    case 112:
    case 113: mouse(id, 1380, 365, frame == 112); break; // wind field
    case 114:
    case 115: key(id, SDLK_PERIOD, frame == 114); break;
    case 116: capture(window, "terrain"); break;
    case 117:
    case 118: key(id, SDLK_3, frame == 117); break;
    case 119: capture(window, "airflow"); break;
    case 120:
    case 121: motion(id, 723, 253); break;
    case 122: capture(window, "probe"); break;
    case 123: {
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        require(SDL_PushEvent(&quit), "quit");
        break;
    }
    default: require(frame < 126, "failed to exit");
    }
    // Exceed the interactive clock's 100 ms cap so each flying frame has
    // the same duration, independently of the graphics driver.
    if (frame >= 60 && frame < 80) SDL_Delay(101);
    return __real_SDL_GL_SwapWindow(window);
}

int main(int argc, char** argv) try {
    const auto cwd = fs::current_path();
    std::string pattern = (cwd / "deck-XXXXXX").string();
    auto* directory = mkdtemp(pattern.data());
    require(directory, "could not prepare private rehearsal");
    struct Cleanup {
        fs::path cwd, tmp;
        ~Cleanup() {
            fs::current_path(cwd);
            fs::remove_all(tmp);
        }
    } cleanup{cwd, directory};
    fs::current_path(directory);
    ternTest=argc==2 && std::string(argv[1])=="--tern";
    if (ternTest) {
        const auto source=recordTern(true);
        display(source,{});
        bool saved=false;
        for (const auto& file:fs::directory_iterator("runs")) {
            auto result=Tape::replay(file.path());
            if (result.rows.size()!=209) continue;
            for (size_t i=0;i<206;++i)
                require(encode(result.rows[i])==encode(source.rows[i]),"Changed branch prefix");
            require(result.drive==Drive::tern && result.rows[208].input.command.roll<0 &&
                    result.rows[208].frame.right<source.rows[208].frame.right,"Tern controls ignored");
            saved=true;
        }
        require(saved,"Tern did not save branch after acquisition 206");
        return 0;
    }
    listenTest=argc>=2 && std::string(argv[1])=="--listen";
    locateTest=argc>=2 && std::string(argv[1])=="--locate";
    ironTest=argc>=2 && std::string(argv[1])=="--iron";
    if (listenTest || locateTest || ironTest) {
        Tape source{demoSeed,{},Drive::reserve};
        World cub(source.seed,source.drive);
        recordDemo(source,cub);
        display(source,{},false,SIZE_MAX,false,false,false,!ironTest,locateTest,ironTest);
        int count=0,reports=0;
        for (const auto& file:fs::directory_iterator("runs")) {
            if (ironTest && file.path().extension()==".csv") {
                std::ifstream input(file.path());
                std::string line;
                std::getline(input,line);
                require(line.ends_with(",mask,begin_tick"),"missing schedule");
                size_t rows=0;
                while (std::getline(input,line)) {
                    if (++rows==4) require(line.ends_with(",24,5300"),"lost injected window");
                }
                require(rows==8*source.rows.size(),"partial report");
                ++reports;
                continue;
            }
            auto result=Tape::replay(file.path());
            size_t end=ironTest?1800:locateTest?8946:9544;
            require(result.rows.size()==end && encode(result.rows.back())==encode(source.rows[end-1]),
                    "wrong instrument event or takeover");
            ++count;
        }
        require(count==1 && reports==int(ironTest),"missing branch or report");
        return 0;
    }
    prismTest=argc>=2 && std::string(argv[1])=="--prism";
    if (prismTest) {
        Tape source{demoSeed,{}};
        World cub(source.seed);
        recordDemo(source,cub,false,true);
        display(std::move(source),{},false,SIZE_MAX,false,false,true);
        bool picked=false;
        std::string full,branch;
        for (const auto& file:fs::directory_iterator("runs")) {
            auto t=Tape::replay(file.path());
            if (t.frontMetres==-12 && t.rows.size()==12000) picked=true;
            else if (t.frontMetres==18 && t.rows.size()==12000) full=encode(t.rows[10753]);
            else if (t.frontMetres==18 && t.rows.size()==10754) branch=encode(t.rows.back());
            else throw std::runtime_error("incorrect Prism selection or takeover");
        }
        require(picked && !full.empty() && full==branch,"Prism lost the branch or hidden state");
        return 0;
    }
    oceanTest = argc >= 2 && std::string(argv[1]) == "--ocean";
    if (oceanTest) {
        Tape source{demoSeed,{}};
        World cub(source.seed);
        recordDemo(source,cub,false,true);
        display(source,{});
        int count=0;
        for (const auto& file:fs::directory_iterator("runs")) {
            const auto flight=Tape::replay(file.path());
            require(flight.rows.size()==718 && encode(flight.rows[716])==encode(source.rows[716]) &&
                    flight.rows.back().input.hazards==(ocean & ~gradient) &&
                    flight.rows.back().frame.wing.up==source.rows[717].frame.wing.up,
                    "wrong peak, branch or coupling switch");
            ++count;
        }
        require(count==1,"missing or duplicate ocean branch");
        return 0;
    }
    electric = argc >= 2 && std::string(argv[1]) == "--tempest";
    inspect = argc >= 2 && std::string(argv[argc-1]) == "--inspect";
    if (inspect) {
        Tape source{demoSeed,{},electric?Drive::reserve:Drive::piston};
        World cub(source.seed,source.drive);
        recordDemo(source,cub);
        display(source,{},false,electric?8946:2600,true);
        bool alt=false,original=false,exact=false;
        for (const auto& file:fs::directory_iterator("runs")) {
            auto saved=Tape::replay(file.path());
            if (file.path().filename().string().starts_with("comparison-")) {
                require(!alt && saved.rows.size()==source.rows.size(),"incomplete trial save");
                for (size_t i=0;i<saved.rows.size();++i)
                    require(saved.rows[i].input.hazards==(source.rows[i].input.hazards & ~(electric?storm:freeze)),
                            "saved wrong alternate");
                alt=true;
            } else if (saved.rows.size()==31) {
                require(!exact && encode(saved.rows.back())==encode(source.rows[30]),"wrong exact tick");
                exact=true;
            } else {
                size_t expected=electric?73:2000;
                require(!original && saved.rows.size()==expected,"incorrect history jump");
                require(encode(saved.rows.back())==encode(source.rows[expected-1]),"modified source");
                original=true;
            }
        }
        require(alt && original && exact,"missing inspection recordings");
        return 0;
    }
    if (electric) {
        Tape demo{26061948, {}, Drive::reserve};
        World cub(demo.seed, demo.drive);
        recordDemo(demo, cub);
        display(std::move(demo), {});
        int count = 0;
        for (const auto& file : fs::directory_iterator("runs")) {
            const auto flight = Tape::replay(file.path());
            require(flight.drive == Drive::reserve && flight.rows.size() == 8946 &&
                    flight.rows[8944].frame.power.charge == 0 &&
                    flight.rows.back().frame.power.shaft_w == 0, "missed cutoff branch");
            ++count;
        }
        require(count == 1, "missing or duplicated electric branch");
        return 0;
    }
    Tape tape{717, {}};
    World world(tape.seed);
    for (unsigned i = 0; i < 20 * hz; ++i)
        tape.rows.push_back({{}, world.advance({})});
    display(std::move(tape), {});
    bool autosaved = false, branched = false, graphSeek = false, flown = false, eventFound = false;
    bool field = false;
    for (const auto& file : fs::directory_iterator("runs")) {
        if (file.path().filename() == "broken.alb") continue;
        const auto result = Tape::replay(file.path());
        const auto n = result.rows.size();
        if (n == 1) {
            autosaved = true;
            continue;
        }
        if (n >= 989 && n <= 1011 && result.seed == 26061948) {
            graphSeek = true;
            continue;
        }
        if (n == 2001 && result.seed == 26061948) {
            require(!(result.rows[n - 2].input.hazards & freeze) &&
                        (result.rows.back().input.hazards & freeze),
                    "event navigation missed the freeze boundary");
            eventFound = true;
            continue;
        }
        if (n == 2002 && result.seed == 26061948) {
            const auto& row = result.rows.back();
            require(row.frame.terrain && (row.input.hazards & weather) &&
                    !result.rows[n-2].frame.terrain, "field switches did not reach the new tick");
            field = true;
            continue;
        }
        if (n > 1100 && result.seed == 26061948) {
            require(result.rows[1050].input.command.roll == -.40, "held left did not reach flight");
            require(result.rows.back().input.command.roll == 0., "roll remained stuck after release");
            flown = true;
            continue;
        }
        require(n >= 1990 && n <= 2010, "scrub, branch or manual step failed");
        require(result.rows[n - 2].input.hazards == 0 && result.rows.back().input.hazards == gust,
                "fault switch failed or changed history");
        require(result.rows.back().input.command.roll == .40, "right arrow did not reach flight");
        require(!branched, "duplicate autosave");
        branched = true;
    }
    require(autosaved && branched && graphSeek && flown, "missing autosave, branch, flight or graph seek");
    require(eventFound, "failed to jump to the freeze event");
    require(field, "missing terrain / wind flight");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
