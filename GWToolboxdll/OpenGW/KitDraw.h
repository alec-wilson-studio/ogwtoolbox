#pragma once
// OpenGW Toolbox: what the kit player's features share (OpenGWKit.cpp holds the bodies): the kit folder, its fonts and textures, the drawing
// helpers on the kit's 1920x1080 canvas, and the Feature a .cpp of its own registers to be initialized, drawn and given /kit lines.
#include <d3d9.h>
#include <filesystem>
#include <string>

#include <imgui.h>

#include "Kit.h"

namespace OpenGWKitDraw {
    using namespace OpenGWKitLogic;

    enum Face { CINZEL, BASK, BASK_ITALIC, BARLOW, MONO, ROMAN, ROMAN_ITALIC, FACES };

    struct Tex {
        IDirect3DTexture9* tex = nullptr;
        bool asked = false;
        float w = 0.f, h = 0.f;
    };

    struct Frame {
        ImDrawList* dl;
        float w, h, s; // the client's size, and the scale from the kit's 1080-high canvas
        [[nodiscard]] float X(const float u) const { return w * 0.5f + (u - 960.f) * s; } // a 1920-wide canvas kept centred
        [[nodiscard]] float Y(const float u) const { return u * s; }
    };

    const std::filesystem::path& Dir();   // the kit folder in use; empty when there is none (then nothing is drawn)
    Tex* Texture(const std::string& rel); // a PNG under the kit folder, asked for on first use; nullptr until it is loaded
    ImFont* FontOf(Face face);
    ImFont* Font(const std::string& stem, Face fallback = BASK); // any file in kit/fonts by its name without the extension ("pelagiad")
    ImU32 Col(uint32_t rgb, float alpha);
    float TextWidth(ImFont* font, float size, const std::string& text, float tracking = 0.f);
    float TextWidth(Face face, float size, const std::string& text, float tracking = 0.f);
    // align: 0 from x, 0.5 centred on x, 1 ending at x. y is the top of the line.
    void Text(const Frame& f, ImFont* font, float size, float x, float y, ImU32 col, const std::string& text, float align = 0.f, float tracking = 0.f);
    void Text(const Frame& f, Face face, float size, float x, float y, ImU32 col, const std::string& text, float align = 0.f, float tracking = 0.f);
    void Diamond(const Frame& f, float cx, float cy, float r, ImU32 col, bool filled = true, float thick = 1.f);
    void RuleDiamond(const Frame& f, float cx, float y, float half, float p, float alpha); // the chapter rule, p of it drawn
    void Ground(const Frame& f, uint32_t tint, float alpha);                               // the page behind a full-screen card
    void Play(const Cue& cue);                                                             // as /kit <cue>: from any thread
    void Line(const std::string& line);                                                    // as typing /kit <line>: a cue, or a feature's command (map, sheet, dialog sample ..., workbench, director on)
    const StandingState& State();                                                          // latest #kit|s|v=1|... standing state (cleared on map unload)

    // A part of the kit player in a .cpp of its own. A static object of it registers itself; the player then calls it: Initialize and Terminate
    // with the module's (only when there is a kit folder), Draw every frame, Command with each /kit line first (true: the line was its own),
    // WndProc with each window message the Toolbox hands its modules.
    struct Feature {
        virtual ~Feature() = default;
        virtual void Initialize() {}
        virtual void Terminate() {}
        virtual void Draw(const Frame& /*screen: the foreground draw list*/, IDirect3DDevice9*) {}
        virtual bool Command(const std::string& /*line*/) { return false; }
        virtual bool WndProc(UINT, WPARAM, LPARAM) { return false; } // the module's own (keys, the mouse): true takes the message from the client
    };
    void Register(Feature* feature);

    // "Level 3": a notification or control drawn as one of the client's own windows (PARITY3: olive glass, a silver line, a pale halo;
    // Palatino headings, a plain sans; buttons as hollow cells whose meaning is their icon's colour). Drawn, never cut from the client's
    // textures. Everything takes screen pixels and the frame's scale s; a is the piece's fade (0..1).
    // The amendment ("more like 2.8"): shapes, lines, faces and inks stay the client's, the fills take a piece's role colour back, gently:
    // a window a faint wash of its tint from the top-left corner, a button's cell its role's tint at half strength over the glass.
    namespace L3 {
        // a toward b by k (0..1), a channel at a time
        constexpr uint32_t Mix(const uint32_t a, const uint32_t b, const float k)
        {
            const auto ch = [&](const int shift) { return static_cast<uint32_t>(static_cast<float>((a >> shift) & 255) * (1.f - k) + static_cast<float>((b >> shift) & 255) * k + 0.5f); };
            return ch(16) << 16 | ch(8) << 8 | ch(0);
        }
        // The kit's tints, muted (each pulled 30% toward the client's navy). 0: no tint at all.
        constexpr uint32_t VIOLET = 0x28224f, GREEN = 0x1f3a2c, WINE = 0x422031, OCHRE = 0x3e3724, STEEL = 0x18324d, TEAL = 0x1d1b2f;
        inline uint32_t Wash(const std::string& name) { return name == "green" ? GREEN : name == "wine" ? WINE : name == "ochre" ? OCHRE : name == "steel" ? STEEL : name == "teal" ? TEAL : VIOLET; }
        // A tint's light ink for a small label line, softened toward the secondary text.
        constexpr uint32_t SoftInk(const uint32_t tint_ink) { return Mix(tint_ink, 0xcfcfc8, 0.5f); }

        constexpr uint32_t BODY = 0x1b180e, SILVER = 0xb4b2ad, HALO = 0xd6ceaa, HEAD = 0xffeebb, INK = 0xeeeeee, INK2 = 0xcfcfc8, OFF = 0x77756c;
        constexpr uint32_t GLYPH = 0xdcdcd6, DANGER = 0xe0483e, GO = 0x58c04e, PRESSED_INK = 0xd9d0a6;

        inline ImFont* Head() { return Font("roman", ROMAN); }      // headings
        inline ImFont* Sans() { return Font("inter-400", BARLOW); } // body, labels, buttons

        // A line of text with the client's 1 px black drop shadow. align as Text's.
        inline void Label(const Frame& f, ImFont* font, const float size, const float x, const float y, const uint32_t rgb, const float a, const std::string& text, const float align = 0.f)
        {
            Text(f, font, size, x, y + 1.f, Col(0x000000, a * 0.9f), text, align);
            Text(f, font, size, x, y, Col(rgb, a), text, align);
        }

        // The window: the body, darker over its top, the 2 px silver line with a black line each side of it, the halo outside.
        // wash (one of the muted tints; 0 for none): a radial fade of it from the top-left corner, gone by two thirds across.
        inline void Window(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const float s, const float a, const uint32_t wash = 0)
        {
            p0 = ImVec2(std::round(p0.x), std::round(p0.y));
            p1 = ImVec2(std::round(p1.x), std::round(p1.y));
            const float r = std::round(9.f * s), halo = std::max(3.f, std::round(7.f * s)), t = std::max(2.f, std::round(2.f * s));
            for (float i = halo; i >= 1.f; i -= 1.f) {
                const float k = 1.f - (i - 1.f) / halo;
                dl->AddRect(ImVec2(p0.x - i - 1.f, p0.y - i - 1.f), ImVec2(p1.x + i + 1.f, p1.y + i + 1.f), Col(HALO, 0.4f * a * k * k), r + i + 1.f, 0, 1.5f);
            }
            dl->AddRectFilled(p0, p1, Col(BODY, 0.9f * a), r);
            if (wash) { // a quarter fan from the corner: full at the centre, 40% of it half way out, nothing at the rim
                constexpr int N = 12;
                const float reach = (p1.x - p0.x) * 0.667f;
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel(), c(p0.x + 2.f, p0.y + 2.f);
                const ImU32 full = Col(Mix(wash, 0xffffff, 0.12f), 0.5f * a), mid = Col(wash, 0.2f * a), none = Col(wash, 0.f);
                dl->PushClipRect(ImVec2(p0.x + 2.f, p0.y + 2.f), ImVec2(p1.x - 2.f, p1.y - 2.f), true);
                dl->PrimReserve(N * 9, 2 * N + 3);
                const auto base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                dl->PrimWriteVtx(c, uv, full);
                for (int i = 0; i <= N; i++) {
                    const float ang = 1.5708f * static_cast<float>(i) / static_cast<float>(N), cx = std::cos(ang), sy = std::sin(ang);
                    dl->PrimWriteVtx(ImVec2(c.x + cx * reach * 0.5f, c.y + sy * reach * 0.5f), uv, mid);
                    dl->PrimWriteVtx(ImVec2(c.x + cx * reach, c.y + sy * reach), uv, none);
                }
                for (int i = 0; i < N; i++) {
                    const auto m0 = static_cast<ImDrawIdx>(base + 1 + 2 * i), o0 = static_cast<ImDrawIdx>(m0 + 1), m1 = static_cast<ImDrawIdx>(m0 + 2), o1 = static_cast<ImDrawIdx>(m0 + 3);
                    for (const ImDrawIdx idx : {base, m0, m1, m0, o0, o1, m0, o1, m1}) dl->PrimWriteIdx(idx);
                }
                dl->PopClipRect();
            }
            const float shade = std::min(46.f * s, p1.y - p0.y - r);
            for (float y = 0.f; y < shade; y += 1.f) { // a row at a time, so the shade keeps to the rounded corners
                const float inset = y < r ? r - std::sqrt(r * r - (r - y) * (r - y)) : 0.f;
                dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + y), ImVec2(p1.x - inset, p0.y + y + 1.f), Col(0x000000, 0.38f * a * (1.f - y / shade)));
            }
            dl->AddRect(ImVec2(p0.x - 1.f, p0.y - 1.f), ImVec2(p1.x + 1.f, p1.y + 1.f), Col(0x000000, 0.7f * a), r + 1.f, 0, 1.f);
            const float c = t * 0.5f - 0.5f; // AddRect strokes on the half pixel: this puts a t px line exactly on the window's edge
            dl->AddRect(ImVec2(p0.x + c, p0.y + c), ImVec2(p1.x - c, p1.y - c), Col(SILVER, a), r, 0, t);
            dl->AddRect(ImVec2(p0.x + t, p0.y + t), ImVec2(p1.x - t, p1.y - t), Col(0x000000, 0.75f * a), std::max(0.f, r - t), 0, 1.f);
        }

        // A button's hollow cell. Pressed, it sits 1 px lower: set the cell's own text and icon 1 px lower too.
        // tint (one of the muted tints; 0 for none) is the button's role: it washes the fill, lighter under the mouse; a selected cell's
        // gradient is built from it (none, or steel: the client's control blue).
        inline void Cell(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const float s, const float a, const bool hot, const bool down, const bool selected = false, const bool disabled = false, const uint32_t tint = 0)
        {
            p0 = ImVec2(std::round(p0.x), std::round(p0.y) + (down ? 1.f : 0.f));
            p1 = ImVec2(std::round(p1.x), std::round(p1.y) + (down ? 1.f : 0.f));
            const float r = std::round(7.f * s);
            uint32_t top = 0x7e7e7b, side = 0x5a5850, bottom = 0x23211a, fill = 0x1f1c11;
            float fill_a = 0.6f;
            if (disabled) top = 0x4a4943, side = 0x3a3933, bottom = 0x1a1914, fill = 0x14120c, fill_a = 0.5f;
            else if (down) top = 0x23211a, side = 0x4a4840, bottom = 0x7e7e7b, fill = 0x080806, fill_a = 0.82f;
            else if (selected) top = 0xdbdbdb, side = 0xa5a5a5, bottom = 0x84837f;
            else if (hot) top = 0xcfcfca, side = 0x9a9892, bottom = 0x55534c, fill = 0x4a4c4e, fill_a = 0.58f;
            dl->AddRect(ImVec2(p0.x - 1.f, p0.y - 1.f), ImVec2(p1.x + 1.f, p1.y + 1.f), Col(0x000000, 0.72f * a), r + 1.f, 0, 1.f);
            if (selected && !down && !disabled) { // the control blue
                const float h = p1.y - p0.y, y1 = p0.y + h * 0.28f, y2 = p0.y + h * 0.55f;
                const bool blue = tint == 0 || tint == STEEL;
                const ImU32 c0 = Col(blue ? 0x142438 : Mix(tint, 0x000000, 0.35f), a), c1 = Col(blue ? 0x344b65 : Mix(tint, 0xffffff, 0.2f), a), c2 = Col(blue ? 0x233e65 : Mix(tint, 0xffffff, 0.06f), a), c3 = Col(blue ? 0x16253d : Mix(tint, 0x000000, 0.3f), a);
                dl->AddRectFilled(p0, p1, c3, r);
                dl->AddRectFilledMultiColor(ImVec2(p0.x + 1.f, p0.y + r * 0.5f), ImVec2(p1.x - 1.f, y1), c0, c0, c1, c1);
                dl->AddRectFilledMultiColor(ImVec2(p0.x + 1.f, y1), ImVec2(p1.x - 1.f, y2), c1, c1, c2, c2);
                dl->AddRectFilledMultiColor(ImVec2(p0.x + 1.f, y2), ImVec2(p1.x - 1.f, p1.y - r * 0.5f), c2, c2, c3, c3);
            }
            else {
                dl->AddRectFilled(p0, p1, Col(fill, fill_a * a), r);
                if (tint && !disabled) dl->AddRectFilled(p0, p1, Col(hot && !down ? Mix(tint, 0xffffff, 0.22f) : tint, (down ? 0.25f : hot ? 0.6f : 0.5f) * a), r);
            }
            if (!down && !disabled && !selected) {
                const ImU32 hi = Col(0xffffff, 0.055f * a), none = Col(0xffffff, 0.f);
                dl->AddRectFilledMultiColor(ImVec2(p0.x + r * 0.5f, p0.y + 1.f), ImVec2(p1.x - r * 0.5f, p0.y + (p1.y - p0.y) * 0.42f), hi, hi, none, none);
            }
            dl->AddRect(p0, p1, Col(side, a), r, 0, 1.f);
            dl->AddLine(ImVec2(p0.x + r, p0.y), ImVec2(p1.x - r, p0.y), Col(top, a), 1.f);
            dl->AddLine(ImVec2(p0.x + r, p1.y - 1.f), ImVec2(p1.x - r, p1.y - 1.f), Col(bottom, a), 1.f);
        }
        // The colour of a cell's text in that state.
        constexpr uint32_t CellInk(const bool hot, const bool down, const bool selected = false, const bool disabled = false) { return disabled ? OFF : down ? PRESSED_INK : hot || selected ? 0xffffff : HEAD; }
    }
}
