#pragma once
#include "session.hpp"
#include <imgui.h>
#include <format>
#include <cmath>

namespace albatross::panel {
using Color = ImU32;
constexpr Color rgb(unsigned hex, unsigned alpha = 255) {
    return IM_COL32(hex >> 16, (hex >> 8) & 255, hex & 255, alpha);
}
constexpr Color background = rgb(0x0b0e12), surface = rgb(0x14181e), soft = rgb(0x1d232c);
constexpr Color edge = rgb(0x2a3039), raised = rgb(0x303844), hover = rgb(0x272e38);
constexpr Color ink = rgb(0xf4f6f9), label = rgb(0xb4bdc9), muted = rgb(0x96a1b1);
constexpr Color orange = rgb(0xff8745), amber = rgb(0xffba70), cyan = rgb(0x6ad7ee);
constexpr Color ghost = rgb(0xc4a2ff), good = rgb(0x7adbb0), alert = rgb(0xff8774);
constexpr Color glass = rgb(0x0b111a, 174), veil = rgb(0x0b111a, 72);
constexpr float rad = 3.14159265f / 180.f;
constexpr float radius = 10;
enum class Icon {
    camera,
    horizon,
    map,
    keys,
    maximize,
    minimize,
    reset,
    pin,
    back,
    step,
    play,
    pause,
    save,
    add,
    branch,
    lock,
    wind,
    wave,
    drift,
    delay,
    loss,
    ice,
    snail,
    jam,
    chart,
    sliders,
    stick,
    board,
    close,
    check,
    plane,
    rewind,
    chevron,
    folder,
    none
};
struct Rect {
    float x, y, w, h;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
};
struct Canvas {
    ImDrawList* d;
    ImFont *sans, *mono, *bold;
    float k, w, h;
    ImVec2 p(float x, float y) const { return {x * k, y * k}; }
    void at(float x, float y) const { ImGui::SetCursorScreenPos(p(x, y)); }
    void box(Rect r, Color color, float round = 0) const {
        d->AddRectFilled(p(r.x, r.y), p(r.right(), r.bottom()), color, k * round);
    }
    void outline(Rect r, Color color, float round = 0, float thick = 1) const {
        d->AddRect(p(r.x, r.y), p(r.right(), r.bottom()), color, k * round, 0, k * thick);
    }
    void card(Rect r) const {
        box(r, surface, radius);
        outline(r, edge, radius);
    }
    void line(float x, float y, float x2, float y2, Color color, float thick = 1) const {
        d->AddLine(p(x, y), p(x2, y2), color, k * thick);
    }
    void dot(float x, float y, float radius, Color color) const {
        d->AddCircleFilled(p(x, y), radius * k, color, 24);
    }
    void ring(float x, float y, float radius, Color color, float width = 1.5f) const {
        d->AddCircle(p(x, y), radius * k, color, 40, width * k);
    }
    void gradient(Rect r, Color a, Color b) const {
        d->AddRectFilledMultiColor(p(r.x, r.y), p(r.right(), r.bottom()), a, a, b, b);
    }
    void clip(Rect r) const { d->PushClipRect(p(r.x, r.y), p(r.right(), r.bottom()), true); }
    void unclip() const { d->PopClipRect(); }
    float width(const std::string& value, float size, ImFont* font = nullptr) const {
        return (font ? font : sans)->CalcTextSizeA(k * size, FLT_MAX, 0, value.c_str()).x / k;
    }
    // Text positions are anchored to their vertical centre.
    void text(float x, float y, const std::string& value, float size = 17, Color color = ink, float align = 0,
              ImFont* face = nullptr) const {
        if (align) x -= width(value, size, face) * align;
        d->AddText(face ? face : sans, k * size, p(x, y - size * .5f), color, value.c_str());
    }
    void title(float x, float y, const std::string& value, float size = 20, Color color = ink,
               float align = 0) const {
        text(x, y, value, size, color, align, bold);
    }
    void num(float x, float y, const std::string& value, float size = 16, Color color = ink,
             float align = 0) const {
        text(x, y, value, size, color, align, mono);
    }
    void icon(Icon shape, float x, float y, float size = 20, Color color = ink) const;
};
struct Hit {
    bool click, over, holding, focused;
    void focus(const Canvas& c, Rect r, float round = 6) const {
        if (focused) c.outline(r, cyan, round, 2);
    }
};
Hit target(const Canvas&, Rect, const char* id, bool enabled = true, const char* help = nullptr);
enum class Style { plain, outlined, filled, primary, glass, selected };
bool button(const Canvas&, Rect, const char* id, Icon, const char* name = "", Style = Style::plain,
            bool enabled = true, const char* help = nullptr);
std::string stamp(size_t tick);
void overlay(const Canvas&, const Session&, Rect, bool track, bool chase);
void attitude(const Canvas&, const Frame&, Rect);
void groundTrack(const Canvas&, const Session&, Rect, unsigned aerial, float zoomFactor);
void history(const Canvas&, Session&, Rect, int& page);
} // namespace albatross::panel
