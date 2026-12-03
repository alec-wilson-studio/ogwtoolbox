#pragma once
// OpenGW Toolbox: "level 3", the look of the stock client's own windows and controls, for everything the kit draws that is not a
// full-screen card (values: the video kit's 12-parity milestone 08-game-ui/buttons/src/ui-parity.css, read off our takes of the client).
// Nothing is cut from the client's textures: every piece is rects, rounded rects, gradients and lines on an ImGui draw list.
// Every helper takes screen pixels (a = top left, b = bottom right), `s` = the scale from the kit's 1080-high canvas (lines and radii
// are given at 1080 and never go under 1 px), and `alpha` (a fade). Header only; it needs KitDraw.h for Col and Font, nothing else.
#include <algorithm>
#include <cmath>
#include <string>

#include <imgui.h>

#include "KitDraw.h"

namespace OpenGWKitP3 {
    using OpenGWKitDraw::Col;

    // 0xRRGGBB
    constexpr uint32_t BODY = 0x1b180e, FRAME = 0xb4b2ad, HALO = 0xd6ceaa, INK = 0x000000, WHITE = 0xffffff;
    constexpr uint32_t HEAD = 0xffeebb, TEXT = 0xeeeeee, TEXT2 = 0xcfcfc8, OFF = 0x77756c;                 // heading, body, secondary, disabled
    constexpr uint32_t CELL = 0x1f1c11, CELL_HOT = 0x4a4c4e, CELL_DOWN = 0x080806;                         // the hollow cell's fills
    constexpr uint32_t EDGE_TOP = 0x7e7e7b, EDGE_SIDE = 0x5a5850, EDGE_LOW = 0x23211a, EDGE_HOT = 0xcfcfca; // and its border
    constexpr uint32_t BLUE0 = 0x142438, BLUE1 = 0x344b65, BLUE2 = 0x233e65, BLUE3 = 0x16253d, BLUE_EDGE = 0xa5a5a5; // control blue, top to bottom
    constexpr uint32_t CHECK = 0x373d45, CHECK_LIGHT = 0x8d9cb0, THUMB = 0x23324a, THUMB_LIGHT = 0x959daa, BEVEL_DARK = 0x10141b;
    constexpr uint32_t GROOVE = 0x080701, GROOVE_EDGE = 0x5d5545;
    constexpr uint32_t DANGER = 0xe0483e, GO = 0x58c04e; // icon inks
    // The kit's tints, muted (each pulled 30% toward the client's navy): a gentle wash over the level 3 pieces, never a plate.
    // A button's role: go = GREEN, danger = WINE, engine/system = STEEL, Grenth's own = VIOLET, the one main action = OCHRE, plain = the
    // screen's theme tint (VIOLET by default). 0 = no wash.
    constexpr uint32_t VIOLET = 0x28224f, GREEN = 0x1f3a2c, WINE = 0x422031, OCHRE = 0x3e3724, STEEL = 0x18324d;
    constexpr uint32_t Mix(const uint32_t c0, const uint32_t c1, const float t)
    {
        const auto ch = [&](const int shift) { return static_cast<uint32_t>(static_cast<float>((c0 >> shift) & 255) * (1.f - t) + static_cast<float>((c1 >> shift) & 255) * t + 0.5f) << shift; };
        return ch(16) | ch(8) | ch(0);
    }
    constexpr uint32_t Lighter(const uint32_t tint, const float t = 0.22f) { return Mix(tint, 0xffffff, t); }

    enum class State { Rest, Hover, Pressed, Selected, Off };

    inline float Px(const float u, const float s) { return std::max(1.f, std::round(u * s)); }
    inline ImFont* HeadFont() { return OpenGWKitDraw::Font("roman", OpenGWKitDraw::ROMAN); }      // the heading face (Palatino's stand-in)
    inline ImFont* SansFont() { return OpenGWKitDraw::Font("inter-400", OpenGWKitDraw::BARLOW); } // body and labels

    inline float Width(ImFont* font, const float size, const std::string& text) { return text.empty() ? 0.f : font->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str(), text.c_str() + text.size()).x; }

    // A line of text with the client's black 1 px drop shadow. align: 0 from pos.x, 0.5 centred on it, 1 ending at it; pos.y is the line's top.
    inline void Label(ImDrawList* dl, ImFont* font, const float size, ImVec2 pos, const uint32_t rgb, const std::string& text, const float alpha = 1.f, const float align = 0.f)
    {
        if (text.empty() || alpha <= 0.f) return;
        pos = ImVec2(std::round(pos.x - Width(font, size, text) * align), std::round(pos.y));
        dl->AddText(font, size, ImVec2(pos.x + 1.f, pos.y + 1.f), Col(INK, 0.85f * alpha), text.c_str(), text.c_str() + text.size());
        dl->AddText(font, size, pos, Col(rgb, alpha), text.c_str(), text.c_str() + text.size());
    }

    // A window: the olive glass body (darker over its top 46), a silver line frame with rounded corners, black lines each side of it, a pale halo.
    // `tint`: a faint wash of it in the top left corner, gone by two thirds across.
    inline void Window(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float s, const float alpha = 1.f, const uint32_t tint = 0)
    {
        const float r = 9.f * s, t = std::max(1.f, std::ceil(2.f * s - 0.25f));
        const int halo = std::max(2, static_cast<int>(std::round(7.f * s)));
        for (int i = 0; i < halo; i++) {
            const float d = static_cast<float>(i) + 2.f, k = 1.f - static_cast<float>(i) / static_cast<float>(halo);
            dl->AddRect(ImVec2(a.x - d, a.y - d), ImVec2(b.x + d, b.y + d), Col(HALO, 0.4f * k * k * alpha), r + d, 0, 1.f);
        }
        dl->AddRectFilled(a, b, Col(BODY, 0.9f * alpha), r);
        const float in = std::ceil(r * 0.4f);
        if (tint) {
            const ImVec2 w0(a.x + in, a.y + in), w1(a.x + std::round((b.x - a.x) * 0.667f), a.y + std::round((b.y - a.y) * 0.667f));
            dl->AddRectFilledMultiColor(w0, w1, Col(tint, 0.45f * alpha), Col(tint, 0.f), Col(tint, 0.f), Col(tint, 0.f));
        }
        dl->AddRectFilledMultiColor(ImVec2(a.x + in, a.y + t), ImVec2(b.x - in, a.y + std::round(46.f * s)), Col(INK, 0.38f * alpha), Col(INK, 0.38f * alpha), Col(INK, 0.f), Col(INK, 0.f));
        dl->AddRect(ImVec2(a.x - 1.f, a.y - 1.f), ImVec2(b.x + 1.f, b.y + 1.f), Col(INK, alpha), r + 1.f, 0, 1.f);
        dl->AddRect(ImVec2(a.x + t * 0.5f, a.y + t * 0.5f), ImVec2(b.x - t * 0.5f, b.y - t * 0.5f), Col(FRAME, alpha), r, 0, t);
        dl->AddRect(ImVec2(a.x + t, a.y + t), ImVec2(b.x - t, b.y - t), Col(INK, 0.8f * alpha), std::max(0.f, r - t), 0, 1.f);
    }

    // A tip (what the client shows under the mouse): the body, nearly opaque, in a thin silver line.
    inline void Tip(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float s, const float alpha = 1.f)
    {
        const float r = 5.f * s;
        dl->AddRectFilled(a, b, Col(BODY, 0.96f * alpha), r);
        dl->AddRect(ImVec2(a.x - 1.f, a.y - 1.f), ImVec2(b.x + 1.f, b.y + 1.f), Col(INK, alpha), r + 1.f, 0, 1.f);
        dl->AddRect(a, b, Col(FRAME, alpha), r, 0, 1.f);
    }

    // The control gradient: a selected row, a value field, an "on" fill. Square, as the client's are. The client's navy for no tint and
    // for STEEL; any other tint builds the same gradient shape from itself.
    inline void Blue(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float alpha = 1.f, const bool border = true, const uint32_t tint = 0)
    {
        const bool navy = tint == 0 || tint == STEEL;
        const uint32_t s0 = navy ? BLUE0 : Mix(tint, INK, 0.3f), s1 = navy ? BLUE1 : Lighter(tint, 0.2f), s2 = navy ? BLUE2 : Lighter(tint, 0.08f), s3 = navy ? BLUE3 : Mix(tint, INK, 0.25f);
        const float h = b.y - a.y, y1 = a.y + std::round(h * 0.28f), y2 = a.y + std::round(h * 0.55f);
        const auto band = [&](const float top, const float low, const uint32_t c0, const uint32_t c1) {
            if (low > top) dl->AddRectFilledMultiColor(ImVec2(a.x, top), ImVec2(b.x, low), Col(c0, alpha), Col(c0, alpha), Col(c1, alpha), Col(c1, alpha));
        };
        band(a.y, y1, s0, s1);
        band(y1, y2, s1, s2);
        band(y2, b.y, s2, s3);
        if (border) dl->AddRect(a, b, Col(BLUE_EDGE, alpha), 0.f, 0, 1.f);
    }

    // The hollow cell: a button, a list row, a slot. Pressed sits 1 px lower (move its text too); Selected is the control gradient.
    // `tint`: its role's wash, about half over the olive (lighter under the mouse); the border and the text stay as they are.
    inline void Cell(ImDrawList* dl, ImVec2 a, ImVec2 b, const float s, const State state = State::Rest, const float alpha = 1.f, const uint32_t tint = 0)
    {
        if (state == State::Selected) {
            Blue(dl, a, b, alpha, true, tint);
            return;
        }
        const float r = 7.f * s;
        const bool hot = state == State::Hover, down = state == State::Pressed, off = state == State::Off;
        if (down) a.y += 1.f, b.y += 1.f;
        dl->AddRectFilled(a, b, hot ? Col(CELL_HOT, 0.58f * alpha) : down ? Col(CELL_DOWN, 0.82f * alpha) : Col(CELL, (off ? 0.3f : 0.6f) * alpha), r);
        if (tint) dl->AddRectFilled(a, b, Col(hot ? Lighter(tint) : tint, (hot ? 0.6f : down ? 0.3f : off ? 0.18f : 0.5f) * alpha), r);
        if (!down && !off) dl->AddRectFilledMultiColor(ImVec2(a.x + r, a.y + 1.f), ImVec2(b.x - r, a.y + std::round((b.y - a.y) * 0.4f)), Col(WHITE, 0.07f * alpha), Col(WHITE, 0.07f * alpha), Col(WHITE, 0.f), Col(WHITE, 0.f));
        dl->AddRect(a, b, Col(hot ? EDGE_HOT : EDGE_SIDE, (off ? 0.55f : 1.f) * alpha), r, 0, 1.f);
        if (hot || off) return;
        dl->AddLine(ImVec2(a.x + r, a.y), ImVec2(b.x - r, a.y), Col(EDGE_TOP, alpha), 1.f);
        dl->AddLine(ImVec2(a.x + r, b.y - 1.f), ImVec2(b.x - r, b.y - 1.f), Col(EDGE_LOW, alpha), 1.f);
    }

    // The bevelled square (a checkbox: CHECK, CHECK_LIGHT; a slider's thumb: THUMB, THUMB_LIGHT): light top and left, dark bottom and right.
    inline void Bevel(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float s, const uint32_t fill = CHECK, const uint32_t light = CHECK_LIGHT, const float alpha = 1.f)
    {
        const float t = Px(2.f, s);
        dl->AddRectFilled(a, b, Col(fill, alpha));
        dl->AddRectFilled(ImVec2(a.x, b.y - t), b, Col(BEVEL_DARK, alpha));
        dl->AddRectFilled(ImVec2(b.x - t, a.y), b, Col(BEVEL_DARK, alpha));
        dl->AddRectFilled(a, ImVec2(b.x - t, a.y + t), Col(light, alpha));
        dl->AddRectFilled(a, ImVec2(a.x + t, b.y - t), Col(light, alpha));
    }

    // A sunken panel inside a window (a list's ground, a bar's trough): the groove colour in its thin line.
    inline void Groove(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float alpha = 1.f, const float fill = 0.5f)
    {
        dl->AddRectFilled(a, b, Col(GROOVE, fill * alpha));
        dl->AddRect(a, b, Col(GROOVE_EDGE, alpha), 0.f, 0, 1.f);
    }

    // A thin divider from a to b (level or upright): a dark line with a lit one beside it.
    inline void Divider(ImDrawList* dl, const ImVec2 a, const ImVec2 b, const float alpha = 1.f)
    {
        const bool level = std::fabs(b.x - a.x) >= std::fabs(b.y - a.y);
        const ImVec2 o = level ? ImVec2(0.f, 1.f) : ImVec2(1.f, 0.f);
        dl->AddLine(a, b, Col(GROOVE, alpha), 1.f);
        dl->AddLine(ImVec2(a.x + o.x, a.y + o.y), ImVec2(b.x + o.x, b.y + o.y), Col(GROOVE_EDGE, 0.8f * alpha), 1.f);
    }
}
