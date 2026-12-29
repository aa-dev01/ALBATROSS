#include "instruments.hpp"

namespace albatross::panel {
std::string stamp(size_t tick) {
    return std::format("{:02}:{:02}.{:03}", tick / hz / 60, tick / hz % 60, tick % hz * 5);
}

Hit target(const Canvas& c, Rect r, const char* id, bool enabled, const char* help) {
    c.at(r.x, r.y);
    ImGui::BeginDisabled(!enabled);
    bool pressed = ImGui::InvisibleButton(id, c.p(r.w, r.h), ImGuiButtonFlags_EnableNav);
    ImGui::EndDisabled();
    if (help && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", help);
    return {enabled && pressed, enabled && ImGui::IsItemHovered(), enabled && ImGui::IsItemActive(),
            enabled && ImGui::IsItemFocused() && ImGui::GetIO().NavVisible};
}

bool button(const Canvas& c, Rect r, const char* id, Icon icon, const char* name, Style style, bool enabled,
            const char* help) {
    auto state = target(c, r, id, enabled, help);
    Color fill = 0, fg = enabled ? label : rgb(0x707987);
    if (style == Style::filled || style == Style::outlined) fill = soft;
    if (style == Style::selected) {
        fill = raised;
        fg = ink;
    }
    if (style == Style::glass) {
        fill = glass;
        fg = ink;
    }
    if (state.over || state.holding) {
        fill = state.holding ? raised : hover;
        fg = ink;
    }
    if (style == Style::primary) {
        fill = enabled ? (state.holding ? rgb(0xe77338) : state.over ? rgb(0xffa36e) : orange) : soft;
        if (enabled) fg = background;
    }
    if (fill) c.box(r, fill, 7);
    if (style == Style::outlined) c.outline(r, raised, 7);
    float textWidth = *name ? c.width(name, 17, c.bold) : 0;
    float symbol = icon == Icon::none ? 0 : 20;
    float start = r.cx() - (symbol + textWidth + (symbol && textWidth ? 8 : 0)) * .5f;
    if (symbol) c.icon(icon, start + 10, r.cy(), 20, fg);
    if (*name) c.title(start + (symbol ? 28 : 0), r.cy(), name, 17, fg);
    state.focus(c, r);
    return state.click;
}

void Canvas::icon(Icon shape, float x, float y, float size, Color color) const {
    // All glyphs share the same 24-unit optical grid.
    using enum Icon;
    const float s = size / 24;
    auto q = [&](float a, float b) { return p(x + (a - 12) * s, y + (b - 12) * s); };
    auto l = [&](float a, float b, float u, float v, float width = 1.85f) {
        d->AddLine(q(a, b), q(u, v), color, width * k * s);
    };
    auto o = [&](float a, float b, float r) { d->AddCircle(q(a, b), r * k * s, color, 22, 1.8f * k * s); };
    auto b = [&](float a, float z, float u, float v, float r = 2) {
        d->AddRect(q(a, z), q(u, v), color, r * k * s, 0, 1.8f * k * s);
    };
    auto t = [&](float a, float z, float u, float v, float i, float j) {
        d->AddTriangleFilled(q(a, z), q(u, v), q(i, j), color);
    };
    auto curve = [&](float a, float v, float u, float z, float i, float j, float m, float n) {
        d->AddBezierCubic(q(a, v), q(u, z), q(i, j), q(m, n), color, 1.8f * k * s);
    };
    switch (shape) {
    case camera:
        b(2, 7, 17, 18);
        l(17, 11, 22, 8);
        l(22, 8, 22, 17);
        l(22, 17, 17, 14);
        break;
    case horizon:
        o(12, 12, 9);
        l(3, 12, 9, 12);
        l(15, 12, 21, 12);
        l(9, 12, 12, 15);
        l(12, 15, 15, 12);
        l(10, 8, 14, 8);
        break;
    case map:
        l(2, 5, 9, 3);
        l(9, 3, 15, 6);
        l(15, 6, 22, 3);
        l(2, 5, 2, 20);
        l(22, 3, 22, 18);
        l(2, 20, 9, 18);
        l(9, 18, 15, 21);
        l(15, 21, 22, 18);
        l(9, 3, 9, 18);
        l(15, 6, 15, 21);
        break;
    case keys:
        b(1, 5, 23, 19, 3);
        for (int i = 5; i <= 19; i += 3) {
            l(i, 9, i + 1, 9);
            l(i, 12, i + 1, 12);
        }
        l(8, 15.5, 16, 15.5);
        break;
    case maximize:
    case minimize:
        for (int a : {-1, 1})
            for (int z : {-1, 1}) {
                int m = shape == maximize ? 9 : 3;
                l(12 + a * m, 12 + z * m, 12 + a * (12 - m), 12 + z * m);
                l(12 + a * m, 12 + z * m, 12 + a * m, 12 + z * (12 - m));
            }
        break;
    case reset:
        curve(5, 9, 9, -2, 25, 5, 20, 16);
        curve(20, 16, 17, 23, 7, 22, 4, 15);
        l(4, 3, 4, 10);
        l(4, 10, 11, 10);
        break;
    case pin:
        curve(12, 22, 10, 20, 4, 14, 4, 10);
        curve(4, 10, 4, 0, 20, 0, 20, 10);
        curve(20, 10, 20, 14, 14, 20, 12, 22);
        o(12, 10, 2.4);
        break;
    case back:
        l(5, 5, 5, 19, 2.3);
        t(19, 5, 9, 12, 19, 19);
        break;
    case rewind:
        t(12, 5, 2, 12, 12, 19);
        t(22, 5, 12, 12, 22, 19);
        break;
    case step:
        l(19, 5, 19, 19, 2.3);
        t(5, 5, 15, 12, 5, 19);
        break;
    case play: t(6, 3, 20, 12, 6, 21); break;
    case pause:
        l(8, 4, 8, 20, 4.4);
        l(16, 4, 16, 20, 4.4);
        break;
    case save:
        l(12, 2, 12, 15);
        l(6, 10, 12, 16);
        l(12, 16, 18, 10);
        l(3, 15, 3, 21);
        l(3, 21, 21, 21);
        l(21, 21, 21, 15);
        break;
    case add:
        l(4, 12, 20, 12, 2);
        l(12, 4, 12, 20, 2);
        break;
    case branch:
        o(6, 5, 2.5);
        o(18, 6, 2.5);
        o(6, 19, 2.5);
        l(6, 7, 6, 16);
        curve(6, 16, 6, 10, 18, 16, 18, 9);
        break;
    case lock:
        b(4, 10, 20, 21, 2);
        curve(7, 10, 7, 0, 17, 0, 17, 10);
        l(12, 14, 12, 17);
        break;
    case wind:
        l(2, 8, 12, 8);
        curve(12, 8, 16, 8, 16, 1, 11, 4);
        l(2, 12, 19, 12);
        curve(19, 12, 23, 12, 23, 6, 19, 7);
        l(4, 16, 14, 16);
        curve(14, 16, 19, 16, 18, 23, 13, 20);
        break;
    case wave:
        for (int i = 0; i < 5; ++i) {
            int h1 = std::array{3, 7, 4, 9, 4}[i];
            l(4 + i * 4, 12 - h1, 4 + i * 4, 12 + h1);
        }
        break;
    case drift:
        l(2, 18, 8, 11);
        l(8, 11, 13, 14);
        l(13, 14, 21, 5);
        l(14, 5, 21, 5);
        l(21, 5, 21, 12);
        break;
    case delay:
        o(12, 12, 9);
        l(12, 6, 12, 12);
        l(12, 12, 16, 14);
        break;
    case loss:
        l(2, 3, 22, 21);
        curve(4, 9, 9, 4, 16, 4, 22, 9);
        curve(6, 14, 9, 11, 14, 10, 18, 14);
        o(12, 18, 1);
        break;
    case ice:
        for (int i = 0; i < 6; ++i) {
            float a = i * rad * 60, u = std::sin(a), v = std::cos(a);
            l(12, 12, 12 + u * 11, 12 + v * 11, 1.6f);
            for (int sgn : {-1, 1})
                l(12 + u * 6, 12 + v * 6, 12 + u * 8 + sgn * v * 3, 12 + v * 8 - sgn * u * 3, 1.6f);
        }
        break;
    case snail:
        curve(3, 18, -2, -1, 26, -1, 21, 18);
        l(12, 15, 18, 9);
        o(12, 15, 1.5);
        l(5, 19, 19, 19);
        break;
    case jam:
        o(12, 12, 9);
        l(5.5, 5.5, 18.5, 18.5);
        break;
    case chart:
        l(1, 12, 6, 12);
        l(6, 12, 10, 3);
        l(10, 3, 14, 21);
        l(14, 21, 18, 12);
        l(18, 12, 23, 12);
        break;
    case sliders:
        l(3, 7, 7, 7);
        o(10, 7, 2.6);
        l(13, 7, 21, 7);
        l(3, 17, 12, 17);
        o(15, 17, 2.6);
        l(18, 17, 21, 17);
        break;
    case stick:
        o(12, 6, 3);
        l(12, 9, 12, 15);
        l(6, 13, 3, 20);
        l(3, 20, 21, 20);
        l(21, 20, 18, 13);
        l(6, 13, 9, 13);
        l(15, 13, 18, 13);
        break;
    case board:
        b(5, 5, 19, 19);
        b(9, 9, 15, 15, 1);
        for (int i : {8, 12, 16}) {
            l(2, i, 5, i);
            l(19, i, 22, i);
            l(i, 2, i, 5);
            l(i, 19, i, 22);
        }
        break;
    case close:
        l(5, 5, 19, 19);
        l(5, 19, 19, 5);
        break;
    case check:
        l(3, 12, 9, 18);
        l(9, 18, 21, 6);
        break;
    case plane:
        l(12, 2, 12, 22, 2.6);
        l(1, 14, 12, 8, 2.5);
        l(12, 8, 23, 14, 2.5);
        l(7, 21, 12, 18);
        l(12, 18, 17, 21);
        break;
    case chevron:
        l(5, 9, 12, 16);
        l(12, 16, 19, 9);
        break;
    case folder:
        l(2, 5, 9, 5);
        l(9, 5, 12, 8);
        l(12, 8, 22, 8);
        l(22, 8, 22, 20);
        l(22, 20, 2, 20);
        l(2, 20, 2, 5);
        l(2, 11, 22, 11);
        break;
    case none: break;
    }
}
} // namespace albatross::panel
