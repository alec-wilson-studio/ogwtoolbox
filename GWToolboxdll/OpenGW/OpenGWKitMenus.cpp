#include "stdafx.h"

// OpenGW Toolbox: the kit's two menus, drawn over the game: the run map (/kit map) and the party sheet (/kit sheet).
// Look: level 3 (KitP3.h), the stock client's own windows: an olive glass window in a silver line frame, Palatino headings, sans text,
// hollow cells, the control gradient for what is selected; with the kit's tints back as gentle washes (the map steel, the sheet violet,
// a stage by its type, Drive steel, Leave wine). Layout: the video kit's 09-menus lane (map concept 3, sheet design 1); every control
// sits where it did. A stage's type is its shape and glyph; its state is a small mark (a green tick: cleared; lit in a pale outline: you are
// here; a dashed line: locked). The map's ground is drawn in code (img/menus/atlas-plate.png is no longer used).
// What they show is KitMenus.h's model, read from kit/menus.txt each time a menu opens: PLACEHOLDER state until the engine
// feeds the run. Each menu is one ImGui window over the whole screen, so the mouse is its own; while one is open the keyboard is too
// (Esc closes, Tab swaps). Nothing here sends anything: a stage click is logged; Drive and Leave are logged and answered with a toast
// (OpenGWControls has no public drive request to call).
#include <GWCA/Managers/MapMgr.h>

#include <atomic>
#include <fstream>
#include <mutex>
#include <sstream>

#include <Logger.h>

#include "KitDraw.h"
#include "KitMenus.h"
#include "KitP3.h"

namespace {
    using namespace OpenGWKitDraw;
    using namespace OpenGWKitMenus;
    namespace P3 = OpenGWKitP3;

    // A stage type is a shape and a glyph, so it reads without its label.
    struct Look {
        const char* name;
        float r;       // on the 1080 canvas
        uint32_t tint; // its wash (the kit's tints, muted)
    };
    constexpr Look LookOf(const StageType t)
    {
        switch (t) {
            case StageType::Fight: return {"Fight", 40.f, P3::WINE};
            case StageType::Elite: return {"Elite", 43.f, P3::OCHRE};
            case StageType::Shrine: return {"Shrine", 40.f, P3::STEEL};
            case StageType::Outpost: return {"Outpost", 36.f, P3::GREEN};
            default: return {"Act boss", 54.f, P3::VIOLET};
        }
    }
    constexpr const char* StateLine(const StageState s) { return s == StageState::Done ? "Cleared" : s == StageState::Here ? "You are here" : s == StageState::Next ? "Open" : "Locked"; }
    constexpr const char* StateTail(const StageState s) { return s == StageState::Done ? "cleared" : s == StageState::Here ? "you are here" : s == StageState::Next ? "open" : "locked"; }
    const char* const DOT = "  \xC2\xB7  ";

    float fade = 1.f;          // the open menu's fade-in, in every colour below
    uint32_t theme = P3::VIOLET; // the open menu's tint: the map is steel, the sheet violet (plain cells and selected rows take it)
    ImU32 C(const uint32_t rgb, const float a = 1.f) { return Col(rgb, a * fade); }

    // The kit's 1920x1080 canvas, with the part of its width this screen shows (a 16:10 client shows 1728 of it).
    struct Pen {
        Frame f;
        float L, R; // the canvas x between which the layout sits
        bool log;   // the first frame of an opening: each control's place goes to the log, for a test to click
        [[nodiscard]] ImVec2 P(const float x, const float y) const { return {std::round(f.X(x)), std::round(f.Y(y))}; }
        [[nodiscard]] float S(const float u) const { return u * f.s; }
        [[nodiscard]] float Line(const float u = 1.f) const { return std::max(1.f, std::round(u * f.s)); }
        void Fill(const float x0, const float y0, const float x1, const float y1, const ImU32 col) const { f.dl->AddRectFilled(P(x0, y0), P(x1, y1), col); }
        void Box(const float x0, const float y0, const float x1, const float y1, const ImU32 col, const float thick = 1.f) const { f.dl->AddRect(P(x0, y0), P(x1, y1), col, 0.f, 0, Line(thick)); }
        // text: the sans for everything, the Palatino for headings; both with the client's drop shadow
        void Sans(const float size, const float x, const float y, const uint32_t rgb, const std::string& t, const float align = 0.f, const float a = 1.f) const
        {
            P3::Label(f.dl, P3::SansFont(), S(size), ImVec2(f.X(x), f.Y(y)), rgb, t, a * fade, align);
        }
        void Head(const float size, const float x, const float y, const uint32_t rgb, const std::string& t, const float align = 0.f, const float a = 1.f) const
        {
            P3::Label(f.dl, P3::HeadFont(), S(size), ImVec2(f.X(x), f.Y(y)), rgb, t, a * fade, align);
        }
        [[nodiscard]] float WS(const float size, const std::string& t) const { return P3::Width(P3::SansFont(), S(size), t) / f.s; }
        [[nodiscard]] float WH(const float size, const std::string& t) const { return P3::Width(P3::HeadFont(), S(size), t) / f.s; }
        void Window(const float x0, const float y0, const float x1, const float y1) const { P3::Window(f.dl, P(x0, y0), P(x1, y1), f.s, fade, theme); }
        void Cell(const float x0, const float y0, const float x1, const float y1, const P3::State state = P3::State::Rest, const uint32_t tint = theme) const { P3::Cell(f.dl, P(x0, y0), P(x1, y1), f.s, state, fade, tint); }
        void Blue(const float x0, const float y0, const float x1, const float y1) const { P3::Blue(f.dl, P(x0, y0), P(x1, y1), fade, true, theme); }
        void Groove(const float x0, const float y0, const float x1, const float y1, const float fill = 0.5f) const { P3::Groove(f.dl, P(x0, y0), P(x1, y1), fade, fill); }
        void Divider(const float x0, const float y0, const float x1, const float y1) const { P3::Divider(f.dl, P(x0, y0), P(x1, y1), fade); }
    };
    constexpr P3::State CellState(const bool hot, const bool down) { return down ? P3::State::Pressed : hot ? P3::State::Hover : P3::State::Rest; }


    // A control: an invisible ImGui button over what is drawn for it. True on the click.
    bool Hit(const Pen& p, const std::string& id, const float x0, const float y0, const float x1, const float y1, bool& hot, bool& down)
    {
        const ImVec2 a = p.P(x0, y0), b = p.P(x1, y1);
        ImGui::SetCursorScreenPos(a);
        const bool clicked = ImGui::InvisibleButton(id.c_str(), ImVec2(std::max(4.f, b.x - a.x), std::max(4.f, b.y - a.y)));
        hot = ImGui::IsItemHovered();
        down = ImGui::IsItemActive();
        if (p.log) Log::Log("OpenGW kit: menus: place %s at %d,%d\n", id.c_str(), static_cast<int>((a.x + b.x) * 0.5f), static_cast<int>((a.y + b.y) * 0.5f));
        return clicked;
    }

    // ---- line work ----------------------------------------------------------------------------------------------------------
    using Pts = std::vector<ImVec2>;

    void Dashed(ImDrawList* dl, const Pts& pts, const bool closed, const ImU32 col, const float thick, const float dash, const float gap)
    {
        float left = dash;
        bool on = true;
        const size_t n = pts.size();
        for (size_t i = 0; i + 1 < n + (closed ? 1 : 0); i++) {
            ImVec2 a = pts[i];
            const ImVec2 b = pts[(i + 1) % n];
            float len = std::hypot(b.x - a.x, b.y - a.y);
            if (len <= 0.f) continue;
            const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
            while (len > 0.f) {
                const float step = std::min(left, len);
                const ImVec2 to(a.x + d.x * step, a.y + d.y * step);
                if (on) dl->AddLine(a, to, col, thick);
                a = to;
                len -= step;
                left -= step;
                if (left <= 0.f) {
                    on = !on;
                    left = on ? dash : gap;
                }
            }
        }
    }

    // The point a fraction of the way along a line of legs, and which way the line runs there.
    ImVec2 Along(const Pts& pts, const float frac, ImVec2& dir)
    {
        float total = 0.f;
        for (size_t i = 0; i + 1 < pts.size(); i++) total += std::hypot(pts[i + 1].x - pts[i].x, pts[i + 1].y - pts[i].y);
        float want = total * frac;
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            const float len = std::hypot(pts[i + 1].x - pts[i].x, pts[i + 1].y - pts[i].y);
            if (len <= 0.f) continue;
            dir = ImVec2((pts[i + 1].x - pts[i].x) / len, (pts[i + 1].y - pts[i].y) / len);
            if (want <= len || i + 2 == pts.size()) return {pts[i].x + dir.x * want, pts[i].y + dir.y * want};
            want -= len;
        }
        dir = ImVec2(1.f, 0.f);
        return pts.empty() ? ImVec2() : pts[0];
    }

    void Chevron(ImDrawList* dl, const ImVec2 at, const ImVec2 dir, const float z, const ImU32 col)
    {
        const auto turn = [&](const float x, const float y) { return ImVec2(at.x + dir.x * x - dir.y * y, at.y + dir.y * x + dir.x * y); };
        const ImVec2 pts[3] = {turn(-z, -z), turn(z * 0.5f, 0.f), turn(-z, z)};
        dl->AddPolyline(pts, 3, col, 0, std::max(1.5f, z * 0.36f));
    }

    // A stage type's outline about (cx, cy), r in pixels.
    Pts Shape(const StageType t, const float cx, const float cy, const float r)
    {
        Pts out;
        const auto add = [&](const float x, const float y) { out.emplace_back(cx + x * r, cy + y * r); };
        switch (t) {
            case StageType::Fight:
                for (int i = 0; i < 40; i++) add(std::cos(static_cast<float>(i) * 0.15708f), std::sin(static_cast<float>(i) * 0.15708f));
                break;
            case StageType::Elite:
                for (int i = 0; i < 6; i++) add(1.06f * std::cos(static_cast<float>(i) * 1.0472f - 1.5708f), 1.06f * std::sin(static_cast<float>(i) * 1.0472f - 1.5708f));
                break;
            case StageType::Shrine: // an arch
                add(-0.84f, 0.92f);
                for (int i = 0; i <= 16; i++) add(0.84f * std::cos(3.14159f + static_cast<float>(i) * 0.19635f), -0.12f + 0.84f * std::sin(3.14159f + static_cast<float>(i) * 0.19635f));
                add(0.84f, 0.92f);
                break;
            case StageType::Outpost: // a house
                add(0.f, -1.f), add(0.98f, -0.22f), add(0.98f, 0.82f), add(-0.98f, 0.82f), add(-0.98f, -0.22f);
                break;
            default: add(0.f, -1.f), add(1.f, 0.f), add(0.f, 1.f), add(-1.f, 0.f);
        }
        return out;
    }

    // Our own glyphs, each a few strokes in a unit box (a stroke that ends where it began is closed).
    struct V {
        float x, y;
    };
    using Strokes = std::vector<std::vector<V>>;
    const Strokes& GlyphOf(const StageType t)
    {
        static const Strokes fight = {{{-.6f, .6f}, {.6f, -.6f}}, {{.6f, .6f}, {-.6f, -.6f}}, {{-.62f, .22f}, {-.22f, .62f}}, {{.62f, .22f}, {.22f, .62f}}}; // crossed blades
        static const Strokes elite = {{{-.64f, .42f}, {-.64f, -.42f}, {-.32f, .0f}, {0.f, -.58f}, {.32f, .0f}, {.64f, -.42f}, {.64f, .42f}, {-.64f, .42f}}, {{-.64f, .68f}, {.64f, .68f}}}; // a crown
        static const Strokes shrine = {{{0.f, -.74f}, {.2f, -.4f}, {.36f, -.1f}, {.36f, .14f}, {.22f, .34f}, {0.f, .42f}, {-.22f, .34f}, {-.36f, .14f}, {-.36f, -.1f}, {-.2f, -.4f}, {0.f, -.74f}},
                                       {{0.f, .1f}, {0.f, .42f}}, {{-.56f, .7f}, {.56f, .7f}}}; // a flame on its stone
        static const Strokes outpost = {{{-.75f, .55f}, {0.f, -.62f}, {.75f, .55f}, {-.75f, .55f}}, {{0.f, -.62f}, {0.f, -.9f}}, {{0.f, .55f}, {0.f, .05f}}, {{-.95f, .55f}, {.95f, .55f}}}; // a tent
        static const Strokes boss = {{{0.f, -.8f}, {.24f, -.24f}, {.8f, 0.f}, {.24f, .24f}, {0.f, .8f}, {-.24f, .24f}, {-.8f, 0.f}, {-.24f, -.24f}, {0.f, -.8f}},
                                     {{0.f, -.3f}, {.3f, 0.f}, {0.f, .3f}, {-.3f, 0.f}, {0.f, -.3f}}}; // a star
        return t == StageType::Fight ? fight : t == StageType::Elite ? elite : t == StageType::Shrine ? shrine : t == StageType::Outpost ? outpost : boss;
    }
    void Glyph(ImDrawList* dl, const StageType t, const float cx, const float cy, const float r, const ImU32 col, const float thick)
    {
        for (const auto& stroke : GlyphOf(t)) {
            const bool closed = stroke.size() > 2 && stroke.front().x == stroke.back().x && stroke.front().y == stroke.back().y;
            for (size_t i = 0; i + (closed ? 1 : 0) < stroke.size(); i++) dl->PathLineTo(ImVec2(cx + stroke[i].x * r, cy + stroke[i].y * r));
            dl->PathStroke(col, closed ? ImDrawFlags_Closed : 0, thick);
        }
    }


    // The small mark of a cleared stage: a green tick on a dark dot.
    void Tick(const Pen& p, const float cx, const float cy, const float r) // screen pixels
    {
        p.f.dl->AddCircleFilled(ImVec2(cx, cy), r, C(P3::GROOVE), 24);
        p.f.dl->AddCircle(ImVec2(cx, cy), r, C(P3::EDGE_SIDE), 24, 1.f);
        const ImVec2 pts[3] = {{cx - r * 0.48f, cy + r * 0.02f}, {cx - r * 0.1f, cy + r * 0.4f}, {cx + r * 0.52f, cy - r * 0.36f}};
        p.f.dl->AddPolyline(pts, 3, C(P3::GO), 0, std::max(1.5f, r * 0.26f));
    }

    // A stage's icon: a hollow cell in the type's shape, washed with the type's tint, with its glyph; the state is the treatment (the tint
    // lit, in a pale outline: here; a tick: cleared; the button's own pale text colour: open; dashed and greyed: locked). (x, y) on the canvas; k scales it (the legend's are small).
    void Icon(const Pen& p, const StageType type, const StageState state, const float x, const float y, const float k, const bool hot = false)
    {
        const Look look = LookOf(type);
        auto* dl = p.f.dl;
        const ImVec2 c = p.P(x, y);
        const float r = p.S(look.r * k), sk = std::max(k, 0.7f);
        const bool locked = state == StageState::Locked, here = state == StageState::Here, open = state == StageState::Next;
        const Pts shape = Shape(type, c.x, c.y, r);
        const int n = static_cast<int>(shape.size());
        dl->AddConvexPolyFilled(shape.data(), n, C(P3::GROOVE));
        dl->AddConvexPolyFilled(shape.data(), n, C(P3::CELL, locked ? 0.4f : 0.9f));
        dl->AddConvexPolyFilled(shape.data(), n, C(hot || here ? P3::Lighter(look.tint, here && hot ? 0.34f : 0.22f) : look.tint, here ? 0.95f : hot ? 0.8f : locked ? 0.22f : open ? 0.5f : 0.7f));
        if (locked && !hot) Dashed(dl, shape, true, C(P3::OFF), std::max(1.f, p.S(2.f * sk)), p.S(7.f * sk), p.S(5.f * sk));
        else dl->AddPolyline(shape.data(), n, C(hot || here ? 0xf0f0f0 : open ? P3::EDGE_TOP : P3::FRAME), ImDrawFlags_Closed, std::max(1.f, p.S((here ? 3.f : 2.f) * sk)));
        Glyph(dl, type, c.x, c.y + (type == StageType::Outpost ? r * 0.14f : type == StageType::Shrine ? r * 0.06f : 0.f), r * (type == StageType::Boss ? 0.5f : 0.54f),
              C(locked ? P3::OFF : hot || here ? P3::WHITE : open ? P3::HEAD : P3::TEXT2), std::max(1.25f, p.S(2.6f * sk)));
        if (state == StageState::Done) {
            const float o = type == StageType::Fight || type == StageType::Boss ? 0.74f : 0.9f;
            Tick(p, c.x + r * o, c.y - r * o, p.S(13.f * sk));
        }
    }

    // A sunken panel under its heading.
    void Panel(const Pen& p, const float x0, const float y0, const float x1, const float y1, const std::string& title)
    {
        p.Head(27.f, x0, y0 - 38.f, P3::HEAD, title);
        p.Groove(x0, y0, x1, y1);
    }

    // A key cap and what the key does, as one control. Returns its click; `x` moves past it.
    bool Key(const Pen& p, const std::string& id, float& x, const float y, const std::string& key, const std::string& what)
    {
        const float kw = p.WS(20.f, key) + 24.f, w = kw + 12.f + p.WS(21.f, what);
        bool hot = false, down = false;
        const bool clicked = Hit(p, id, x - 6.f, y - 6.f, x + w + 6.f, y + 40.f, hot, down);
        p.Cell(x, y, x + kw, y + 34.f, CellState(hot, down));
        p.Sans(20.f, x + kw * 0.5f, y + 5.f + (down ? 1.f : 0.f), hot ? P3::WHITE : P3::HEAD, key, 0.5f);
        p.Sans(21.f, x + kw + 12.f, y + 4.f, hot ? P3::WHITE : P3::TEXT, what);
        x += w + 44.f;
        return clicked;
    }

    // The X in the corner. True on the click.
    bool CloseBox(const Pen& p, const float x, const float y)
    {
        bool hot = false, down = false;
        const bool clicked = Hit(p, "close", x, y, x + 40.f, y + 40.f, hot, down);
        p.Cell(x + 4.f, y + 4.f, x + 36.f, y + 36.f, CellState(hot, down));
        const ImVec2 c = p.P(x + 20.f, y + 20.f + (down ? 1.f : 0.f));
        const float d = p.S(7.f), thick = std::max(1.5f, p.S(2.2f));
        p.f.dl->AddLine(ImVec2(c.x - d, c.y - d), ImVec2(c.x + d, c.y + d), C(hot ? P3::WHITE : P3::TEXT2), thick);
        p.f.dl->AddLine(ImVec2(c.x + d, c.y - d), ImVec2(c.x - d, c.y + d), C(hot ? P3::WHITE : P3::TEXT2), thick);
        return clicked;
    }

    // ---- state --------------------------------------------------------------------------------------------------------------
    Menus model;
    bool have_file = false;
    std::string file_name = "menus.txt";
    std::mutex name_mutex;            // file_name: set by a chat line, read at an opening
    std::atomic<int> asked = 0;       // a Menu a chat line asked for (taken by Draw)
    Menu shown = Menu::None;
    float open_t = 0.f;               // seconds since it opened
    bool first_frame = false;
    enum class Act_ { None, Close, Swap };

    void Load()
    {
        std::string name;
        {
            const std::lock_guard lock(name_mutex);
            name = file_name;
        }
        std::ifstream file(Dir() / name);
        have_file = static_cast<bool>(file);
        std::stringstream text;
        if (file) text << file.rdbuf();
        model = Parse(text.str());
        const Act* act = Current(model.run);
        Log::Log("OpenGW kit: menus: %s %s: %u acts, %u stages in act %d, %u of %d members, %u lines not read\n", name.c_str(), have_file ? "read" : "is not there", static_cast<uint32_t>(model.run.acts.size()),
                 static_cast<uint32_t>(act ? act->stages.size() : 0), model.run.act, static_cast<uint32_t>(model.party.members.size()), model.party.max, static_cast<uint32_t>(model.errors.size()));
        for (const auto& e : model.errors) Log::Log("OpenGW kit: menus: %s\n", e.c_str());
    }

    void Toast(const Frame& f, const std::string& label, const std::string& title, const std::string& sub, const char* tint)
    {
        Cue toast;
        toast.kind = "toast";
        toast.arg = {{"label", label}, {"title", title}, {"sub", sub}, {"tint", tint}, {"x", std::to_string((f.w / f.s - 620.f) * 0.5f)}, {"y", "22"}, {"hold", "2.4"}};
        Play(toast);
    }


    void Empty(const Pen& p, const std::string& what)
    {
        p.Head(40.f, 960.f, 470.f, P3::HEAD, what, 0.5f);
        p.Sans(24.f, 960.f, 530.f, P3::TEXT2, have_file ? "kit/menus.txt names none." : "There is no kit/menus.txt beside the DLL.", 0.5f);
    }

    // ---- the run map --------------------------------------------------------------------------------------------------------
    Act_ DrawMap(const Pen& p)
    {
        auto* dl = p.f.dl;
        Act_ act_out = Act_::None;
        theme = P3::STEEL;
        const float L = p.L, R = p.R;
        p.Window(L - 24.f, 24.f, R + 24.f, 1056.f);

        // the heading and the way out
        p.Head(34.f, L, 40.f, P3::HEAD, "Run map");
        p.Sans(21.f, L + p.WH(34.f, "Run map") + 24.f, 50.f, P3::TEXT2, std::string("Grenth's Gauntlet") + DOT + "placeholder data");
        if (CloseBox(p, R - 40.f, 40.f)) act_out = Act_::Close;

        const Act* act = Current(model.run);
        if (!act || act->stages.empty()) {
            Empty(p, "No run to map");
            return act_out;
        }
        const size_t n = act->stages.size();
        const Stage* here = Here(*act);
        const int done = Count(*act, StageState::Done);

        // the left column: the act, where the party is, the campaign
        p.Head(48.f, L, 108.f, P3::HEAD, "Act " + Roman(model.run.act));
        p.Sans(23.f, L, 170.f, P3::TEXT, act->name);
        p.Sans(21.f, L, 220.f, P3::TEXT, here ? "At " + here->name : "Between stages");
        p.Sans(21.f, L, 250.f, P3::TEXT2, std::to_string(done) + " of " + std::to_string(n) + " stages cleared");
        const size_t acts = model.run.acts.size();
        p.Head(27.f, L, 302.f, P3::HEAD, "Campaign");
        p.Sans(20.f, L + 340.f, 309.f, P3::TEXT2, "Act " + std::to_string(model.run.act) + " of " + std::to_string(acts), 1.f);
        const float step = std::min(52.f, 400.f / static_cast<float>(std::max<size_t>(acts, 1))), box = std::min(42.f, step - 8.f);
        for (size_t i = 0; i < acts; i++) {
            const float y = 352.f + step * static_cast<float>(i);
            const int num = static_cast<int>(i) + 1;
            const bool cur = num == model.run.act, past = num < model.run.act;
            if (cur) p.Blue(L, y, L + 340.f, y + box);
            const uint32_t ink = cur ? P3::WHITE : past ? P3::TEXT : P3::OFF;
            p.Sans(20.f, L + box * 0.5f, y + (box - 25.f) * 0.5f, cur ? P3::WHITE : past ? P3::TEXT2 : P3::OFF, Roman(num), 0.5f);
            p.Sans(21.f, L + box + 12.f, y + (box - 26.f) * 0.5f, ink, model.run.acts[i].name);
            if (past) {
                const ImVec2 t = p.P(L + 322.f, y + box * 0.5f);
                Tick(p, t.x, t.y, p.S(11.f));
            }
        }

        // the map's ground: a sunken panel, drawn here (no image)
        const float px0 = L + 380.f, px1 = R, py0 = 96.f, py1 = 726.f, pw = px1 - px0, ph = py1 - py0;
        p.Groove(px0, py0, px1, py1, 0.55f);

        // where each stage sits: a column per step along the route, rows where the road forks; lone stages step up and down so it reads as a road
        const auto spots = Layout(*act);
        const int cols = Columns(spots);
        std::vector<ImVec2> at(n); // canvas
        std::vector<bool> above(n);
        const float mx = 150.f, cy = (py0 + py1) * 0.5f;
        for (size_t i = 0; i < n; i++) {
            const auto& s = spots[i];
            const float x = cols > 1 ? px0 + mx + (pw - 2.f * mx) * static_cast<float>(s.col) / static_cast<float>(cols - 1) : (px0 + px1) * 0.5f;
            const float spread = std::min(250.f, (ph - 260.f) / static_cast<float>(std::max(1, s.rows - 1)));
            const bool up = s.col % 2 == 0;
            at[i] = ImVec2(x, s.rows > 1 ? cy + (static_cast<float>(s.row) - static_cast<float>(s.rows - 1) * 0.5f) * spread : cy + (up ? -44.f : 44.f));
            above[i] = s.rows > 1 ? s.row == 0 : up;
        }

        // the roads, under the stages: the way behind a solid line, the ways open now in pale dashes, the rest in grey dashes
        for (size_t i = 0; i < n; i++) {
            const Stage& from = act->stages[i];
            for (const auto& id : from.to) {
                const Stage* to = Find(*act, id);
                if (!to) continue;
                const size_t j = static_cast<size_t>(to - act->stages.data());
                const ImVec2 a = p.P(at[i].x, at[i].y), b = p.P(at[j].x, at[j].y);
                const float dx = b.x - a.x, dy = b.y - a.y, ax = std::fabs(dx), ay = std::fabs(dy), sx = dx < 0.f ? -1.f : 1.f, sy = dy < 0.f ? -1.f : 1.f;
                Pts road = {a};
                if (ax > ay && ay > 1.f) { // a 45 degree leg and a level one; the slant leaves the stage unless its name is that way
                    const bool up = dy < 0.f, at_from = above[i] != up, at_to = above[j] == up;
                    if (at_from || !at_to) road.emplace_back(a.x + sx * ay, b.y);
                    else road.emplace_back(b.x - sx * ay, a.y);
                }
                else if (ay > ax && ax > 1.f) road.emplace_back(a.x, b.y - sy * ax);
                road.push_back(b);
                const bool walked = from.state == StageState::Done && (to->state == StageState::Done || to->state == StageState::Here);
                const bool offered = from.state == StageState::Here && to->state == StageState::Next;
                if (walked) dl->AddPolyline(road.data(), static_cast<int>(road.size()), C(P3::FRAME), 0, std::max(2.f, p.S(5.f)));
                else Dashed(dl, road, false, C(offered ? P3::HEAD : P3::OFF), std::max(1.5f, p.S(3.f)), p.S(14.f), p.S(9.f));
                // the chevron at the middle of what shows between the two icons
                float total = 0.f;
                for (size_t k = 0; k + 1 < road.size(); k++) total += std::hypot(road[k + 1].x - road[k].x, road[k + 1].y - road[k].y);
                const float r0 = p.S(LookOf(from.type).r), r1 = p.S(LookOf(to->type).r);
                ImVec2 dir;
                const ImVec2 mid = Along(road, total > 0.f ? (r0 + (total - r0 - r1) * 0.5f) / total : 0.5f, dir);
                Chevron(dl, mid, dir, p.S(walked ? 7.f : 9.f), C(walked ? P3::GROOVE : offered ? P3::HEAD : P3::OFF));
            }
        }

        // the stages
        int hovered = -1;
        for (size_t i = 0; i < n; i++) {
            const Stage& s = act->stages[i];
            const float r = LookOf(s.type).r;
            bool hot = false, down = false;
            if (Hit(p, "stage:" + s.id, at[i].x - r - 6.f, at[i].y - r - 6.f, at[i].x + r + 6.f, at[i].y + r + 6.f, hot, down)) {
                Log::Log("OpenGW kit: menus: stage %s clicked (%s, %s, %s): nothing is sent yet\n", s.id.c_str(), s.name.c_str(), TypeWord(s.type), StateWord(s.state));
            }
            if (hot) hovered = static_cast<int>(i);
            Icon(p, s.type, s.state, at[i].x, at[i].y + (down ? 1.f : 0.f), 1.f, hot);
        }
        // their names, over the roads
        const auto sub_of = [](const Stage& s) {
            const Look look = LookOf(s.type);
            return s.name == look.name ? std::string(StateLine(s.state)) : std::string(look.name) + DOT + StateTail(s.state);
        };
        for (size_t i = 0; i < n; i++) {
            const Stage& s = act->stages[i];
            const Look look = LookOf(s.type);
            const bool is_here = s.state == StageState::Here, locked = s.state == StageState::Locked;
            const std::string sub = sub_of(s);
            const float w = std::max(p.WS(24.f, s.name), p.WS(20.f, sub)) + 24.f, reach = look.r + 14.f;
            const float x = std::clamp(at[i].x, px0 + 14.f + w * 0.5f, px1 - 14.f - w * 0.5f), y0 = above[i] ? at[i].y - reach - 66.f : at[i].y + reach;
            p.Fill(x - w * 0.5f, y0, x + w * 0.5f, y0 + 66.f, C(P3::GROOVE, 0.7f));
            p.Sans(24.f, x, y0 + 3.f, locked ? P3::OFF : P3::TEXT, s.name, 0.5f);
            p.Sans(20.f, x, y0 + 36.f, is_here ? P3::HEAD : locked ? P3::OFF : P3::TEXT2, sub, 0.5f);
        }

        // under the map: the run so far, the legend
        Panel(p, L, 778.f, L + 356.f, 984.f, "This run");
        p.Sans(20.f, L + 22.f, 800.f, P3::TEXT2, "Cleared");
        p.Sans(22.f, L + 334.f, 798.f, P3::TEXT, std::to_string(done) + " of " + std::to_string(n), 1.f);
        const float pip = std::min(34.f, 312.f / static_cast<float>(n));
        for (size_t i = 0; i < n; i++) {
            const auto st = act->stages[i].state;
            const float x = L + 22.f + pip * static_cast<float>(i);
            if (st == StageState::Done) p.Blue(x, 846.f, x + pip - 6.f, 860.f);
            else {
                p.Fill(x, 846.f, x + pip - 6.f, 860.f, C(P3::GROOVE, 0.7f));
                p.Box(x, 846.f, x + pip - 6.f, 860.f, C(st == StageState::Here ? 0xf0f0f0 : P3::EDGE_SIDE));
            }
        }
        std::string next;
        for (const auto& s : act->stages) {
            if (s.state == StageState::Next) next += (next.empty() ? "" : " or ") + s.name;
        }
        p.Sans(20.f, L + 22.f, 884.f, P3::TEXT2, "Next");
        p.Sans(22.f, L + 22.f, 914.f, P3::TEXT, next.empty() ? "Nothing open" : next);

        const float gx0 = px0, gx1 = R;
        Panel(p, gx0, 778.f, gx1, 984.f, "Legend");
        const float cell = (gx1 - gx0 - 40.f) / 5.f;
        int k = 0;
        for (const auto t : {StageType::Fight, StageType::Elite, StageType::Shrine, StageType::Outpost, StageType::Boss}) {
            const float x = gx0 + 28.f + cell * static_cast<float>(k++);
            Icon(p, t, StageState::Next, x + 26.f, 830.f, t == StageType::Boss ? 0.44f : 0.56f);
            p.Sans(21.f, x + 62.f, 817.f, P3::TEXT, LookOf(t).name);
        }
        p.Divider(gx0 + 22.f, 876.f, gx1 - 22.f, 876.f);
        const float cell2 = (gx1 - gx0 - 40.f) / 6.f;
        const auto slot = [&](const int i) { return gx0 + 28.f + cell2 * static_cast<float>(i); };
        const auto word = [&](const int i, const char* w) { p.Sans(20.f, slot(i) + 50.f, 918.f, P3::TEXT2, w); };
        const ImVec2 t0 = p.P(slot(0) + 22.f, 930.f);
        Tick(p, t0.x, t0.y, p.S(13.f));
        word(0, "Cleared");
        Icon(p, StageType::Fight, StageState::Here, slot(1) + 22.f, 930.f, 0.4f);
        word(1, "You are here");
        Icon(p, StageType::Fight, StageState::Next, slot(2) + 22.f, 930.f, 0.4f);
        word(2, "Open");
        Icon(p, StageType::Fight, StageState::Locked, slot(3) + 22.f, 930.f, 0.4f);
        word(3, "Locked");
        const ImVec2 l0 = p.P(slot(4), 930.f), l1 = p.P(slot(4) + 42.f, 930.f);
        dl->AddLine(l0, l1, C(P3::FRAME), std::max(2.f, p.S(5.f)));
        word(4, "Walked");
        Dashed(dl, {p.P(slot(5), 930.f), p.P(slot(5) + 42.f, 930.f)}, false, C(P3::OFF), std::max(1.5f, p.S(3.f)), p.S(11.f), p.S(7.f));
        word(5, "Ahead");

        // the foot: the keys, the run's facts
        float kx = L;
        if (Key(p, "key:close", kx, 1004.f, "Esc", "Back to the game")) act_out = Act_::Close;
        if (Key(p, "key:swap", kx, 1004.f, "Tab", "The party")) act_out = Act_::Swap;
        float fx = R;
        const auto fact = [&](const char* name, const std::string& value) {
            const float vw = p.WS(21.f, value);
            p.Sans(21.f, fx, 1008.f, P3::TEXT, value, 1.f);
            p.Sans(21.f, fx - vw - 10.f, 1008.f, P3::TEXT2, name, 1.f);
            fx -= vw + 10.f + p.WS(21.f, name) + 34.f;
        };
        fact("Gold", std::to_string(model.run.gold));
        fact("Loop", std::to_string(model.run.loop));
        fact("Seed", std::to_string(model.run.seed));

        // the tip under the mouse: what the stage is and where it leads
        if (hovered >= 0) {
            const Stage& s = act->stages[static_cast<size_t>(hovered)];
            const Look look = LookOf(s.type);
            std::string leads;
            for (const auto& id : s.to) {
                if (const Stage* to = Find(*act, id)) leads += (leads.empty() ? "" : ", ") + to->name;
            }
            const std::string sub = std::string(look.name) + DOT + StateTail(s.state), l3 = leads.empty() ? "The end of the act" : "Leads to";
            const float w3 = p.WS(20.f, l3) + (leads.empty() ? 0.f : 10.f + p.WS(20.f, leads));
            const float w = std::max({p.WH(29.f, s.name), p.WS(20.f, sub), w3}) + 44.f, h = 128.f;
            const ImVec2 c = at[static_cast<size_t>(hovered)]; // over the stage's own name (it says the same and more), so no other stage is hidden
            const float reach = look.r + 14.f;
            const float x = std::clamp(c.x - w * 0.5f, px0 + 12.f, px1 - 12.f - w), y = above[static_cast<size_t>(hovered)] ? std::max(py0 + 12.f, c.y - reach - h) : std::min(py1 - 12.f - h, c.y + reach);
            P3::Tip(dl, p.P(x, y), p.P(x + w, y + h), p.f.s, fade);
            p.Head(29.f, x + 22.f, y + 12.f, P3::HEAD, s.name);
            p.Sans(20.f, x + 22.f, y + 50.f, P3::TEXT, sub);
            p.Divider(x + 22.f, y + 84.f, x + w - 22.f, y + 84.f);
            p.Sans(20.f, x + 22.f, y + 93.f, P3::TEXT2, l3);
            if (!leads.empty()) p.Sans(20.f, x + 22.f + p.WS(20.f, l3) + 10.f, y + 93.f, P3::TEXT, leads);
        }
        return act_out;
    }

    // ---- the party sheet ----------------------------------------------------------------------------------------------------
    // A hollow-cell button, washed by its role (Drive is the engine's: steel; the way out: wine): its icon first, then its label, left aligned. True on the click.
    bool Button(const Pen& p, const std::string& id, const float x0, const float y0, const float x1, const float y1, const std::string& label, const bool go)
    {
        bool hot = false, down = false;
        const bool clicked = Hit(p, id, x0, y0, x1, y1, hot, down);
        const float size = std::min(22.f, (y1 - y0) * 0.5f), nudge = down ? 1.f : 0.f;
        p.Cell(x0, y0, x1, y1, CellState(hot, down), go ? P3::STEEL : P3::WINE);
        auto* dl = p.f.dl;
        const ImVec2 c = p.P(x0 + 30.f, (y0 + y1) * 0.5f + nudge);
        const float u = p.S(8.f), thick = std::max(1.5f, p.S(2.2f));
        if (go) { // a play mark
            const ImVec2 tri[3] = {{c.x - u * 0.7f, c.y - u}, {c.x + u, c.y}, {c.x - u * 0.7f, c.y + u}};
            dl->AddConvexPolyFilled(tri, 3, C(hot ? P3::WHITE : P3::TEXT));
        }
        else { // a way out
            const ImVec2 door[4] = {{c.x - u * 0.2f, c.y - u}, {c.x - u, c.y - u}, {c.x - u, c.y + u}, {c.x - u * 0.2f, c.y + u}};
            const ImVec2 tip[3] = {{c.x + u * 0.5f, c.y - u * 0.5f}, {c.x + u, c.y}, {c.x + u * 0.5f, c.y + u * 0.5f}};
            dl->AddPolyline(door, 4, C(P3::DANGER), 0, thick);
            dl->AddLine(ImVec2(c.x - u * 0.3f, c.y), ImVec2(c.x + u, c.y), C(P3::DANGER), thick);
            dl->AddPolyline(tip, 3, C(P3::DANGER), 0, thick);
        }
        p.Sans(size, x0 + 52.f, (y0 + y1) * 0.5f - size * 0.62f + nudge, hot ? P3::WHITE : P3::HEAD, label);
        return clicked;
    }

    struct Badge {
        const char* word;
        uint32_t ink;
    };
    constexpr Badge BadgeOf(const MemberState s)
    {
        return s == MemberState::You ? Badge{"You", P3::HEAD} : s == MemberState::Hero ? Badge{"Hero", P3::TEXT2} : s == MemberState::Henchman ? Badge{"Henchman", P3::TEXT2} : Badge{"Fallen", P3::DANGER};
    }

    void Card(const Pen& p, const Member& m, const size_t index, const float x0, const float y0, const float x1, const float y1)
    {
        auto* dl = p.f.dl;
        const float h = y1 - y0;
        const bool compact = h < 330.f, you = m.state == MemberState::You, fallen = m.state == MemberState::Fallen;
        const uint32_t ink = fallen ? P3::OFF : P3::TEXT;
        p.Groove(x0, y0, x1, y1, 0.45f);

        // who: a bevelled square with the profession's initial (no game art), the name, the professions, what the member is
        const float pad = compact ? 20.f : 24.f, crest = compact ? 64.f : 88.f, bw = 436.f, bx1 = x0 + pad + bw;
        P3::Bevel(dl, p.P(x0 + pad, y0 + pad), p.P(x0 + pad + crest, y0 + pad + crest), p.f.s, P3::CHECK, P3::CHECK_LIGHT, fade);
        if (!m.prof.empty()) p.Head(crest * 0.56f, x0 + pad + crest * 0.5f, y0 + pad + crest * 0.2f, ink, m.prof.substr(0, 1), 0.5f);
        const Badge badge = BadgeOf(m.state);
        const float gw = p.WS(20.f, badge.word);
        const float tx = x0 + pad + crest + 20.f, name_size = compact ? 32.f : 40.f, name_room = bx1 - tx - (compact ? gw + 14.f : 0.f);
        float name_set = name_size;
        while (name_set > 20.f && p.WH(name_set, m.name) > name_room) name_set -= 1.f;
        p.Head(name_set, tx, y0 + pad - 4.f + (name_size - name_set) * 0.6f, fallen ? P3::OFF : P3::HEAD, m.name);
        const float py = y0 + pad + name_size + (compact ? 4.f : 8.f), prof_size = compact ? 20.f : 22.f;
        const std::string prof = m.prof.empty() ? "No profession" : m.prof;
        p.Sans(prof_size, tx, py, ink, prof);
        float after = tx + p.WS(prof_size, prof);
        const std::string second = m.sec.empty() ? "" : "  /  " + m.sec;
        if (!second.empty()) p.Sans(prof_size, after, py, fallen ? P3::OFF : P3::TEXT2, second), after += p.WS(prof_size, second);
        if (compact) p.Sans(20.f, after + 16.f, py, P3::TEXT2, "Level " + std::to_string(m.level));
        p.Sans(20.f, bx1, compact ? y0 + pad + 2.f : py + 1.f, badge.ink, badge.word, 1.f);

        // level (a rule of twenty), health
        float y = y0 + pad + crest + (compact ? 14.f : 24.f);
        if (!compact) {
            p.Sans(20.f, x0 + pad, y + 1.f, P3::TEXT2, "Level");
            p.Sans(22.f, x0 + pad + 66.f, y, ink, std::to_string(m.level));
            const float rx = x0 + pad + 112.f, pitch = (bx1 - rx + 3.f) / 20.f;
            for (int i = 0; i < 20; i++) {
                const float cx = rx + pitch * static_cast<float>(i);
                if (i < m.level) p.Blue(cx, y + 8.f, cx + pitch - 3.f, y + 20.f);
                else {
                    p.Fill(cx, y + 8.f, cx + pitch - 3.f, y + 20.f, C(P3::GROOVE, 0.7f));
                    p.Box(cx, y + 8.f, cx + pitch - 3.f, y + 20.f, C(P3::EDGE_SIDE));
                }
            }
            y += 44.f;
        }
        const float bar_h = compact ? 30.f : 36.f, nums = 136.f, frac = m.hp_max > 0 ? Clamp01(static_cast<float>(m.hp) / static_cast<float>(m.hp_max)) : 0.f;
        p.Groove(x0 + pad, y, bx1, y + bar_h, 0.85f);
        if (frac > 0.f) { // the client's health red, lit from above
            const ImVec2 a = p.P(x0 + pad, y), b = p.P(x0 + pad + (bw - nums) * frac, y + bar_h);
            const float a8 = fallen ? 0.5f : 1.f;
            dl->AddRectFilledMultiColor(ImVec2(a.x + 1.f, a.y + 1.f), ImVec2(b.x, b.y - 1.f), C(0xc8352b, a8), C(0xc8352b, a8), C(0x6b120e, a8), C(0x6b120e, a8));
        }
        dl->AddLine(p.P(bx1 - nums, y), p.P(bx1 - nums, y + bar_h), C(P3::GROOVE_EDGE), 1.f);
        p.Sans(20.f, x0 + pad + 12.f, y + (bar_h - 26.f) * 0.5f, fallen ? P3::TEXT2 : P3::WHITE, fallen ? "Fallen" : "Health");
        p.Sans(20.f, bx1 - nums * 0.5f, y + (bar_h - 26.f) * 0.5f, ink, std::to_string(m.hp) + " / " + std::to_string(m.hp_max), 0.5f);
        y += bar_h;
        if (!compact) {
            p.Sans(20.f, x0 + pad, y + 14.f, P3::TEXT2,
                   you ? "You are playing this one." : fallen ? "Down until the party rests." : m.state == MemberState::Henchman ? "A henchman: follows, cannot be driven." : m.drive ? "Your hero. You may drive this one." : "Your hero.");
        }

        // Drive and Leave: logged and answered with a toast, nothing sent (OpenGWControls offers no public drive request)
        const float by1 = y1 - (compact ? 18.f : pad), by0 = by1 - (compact ? 40.f : 52.f);
        float bx = x0 + pad;
        if (m.drive && !fallen) {
            if (Button(p, "drive:" + std::to_string(index), bx, by0, bx + 200.f, by1, "Drive", true)) {
                Log::Log("OpenGW kit: menus: Drive clicked on %s: nothing is sent yet\n", m.name.c_str());
                Toast(p.f, "Drive", m.name, "Not wired yet: the click reached the Toolbox.", "ochre");
            }
            bx += 214.f;
        }
        if (m.state == MemberState::Hero) {
            if (Button(p, "leave:" + std::to_string(index), bx, by0, bx + 200.f, by1, "Leave", false)) {
                Log::Log("OpenGW kit: menus: Leave clicked on %s: nothing is sent yet\n", m.name.c_str());
                Toast(p.f, "Leave", m.name, "Not wired yet: the click reached the Toolbox.", "wine");
            }
        }

        // the skill bar: eight hollow cells with the skills' names (no game icons)
        const float sx0 = bx1 + 40.f, sx1 = x1 - pad, gap = 12.f, cw = (sx1 - sx0 - 3.f * gap) / 4.f;
        p.Divider(bx1 + 20.f, y0 + pad, bx1 + 20.f, y1 - pad);
        float sy = y0 + pad;
        if (!compact) {
            int filled = 0;
            for (const auto& s : m.skills) filled += !s.empty();
            p.Head(26.f, sx0, sy - 6.f, P3::HEAD, "Skill bar");
            p.Sans(20.f, sx1, sy - 1.f, P3::TEXT2, std::to_string(filled) + " of " + std::to_string(SKILLS) + " filled", 1.f);
            sy += 40.f;
        }
        const float ch = std::min(132.f, (y1 - pad - sy - gap) * 0.5f);
        for (int i = 0; i < SKILLS; i++) {
            const float cx0 = sx0 + (cw + gap) * static_cast<float>(i % 4), cy0 = sy + (ch + gap) * static_cast<float>(i / 4), cx1 = cx0 + cw, cy1 = cy0 + ch;
            const std::string& name = m.skills[static_cast<size_t>(i)];
            p.Cell(cx0, cy0, cx1, cy1, name.empty() ? P3::State::Off : P3::State::Rest);
            p.Sans(20.f, cx0 + 10.f, cy0 + 4.f, name.empty() ? P3::OFF : P3::TEXT2, std::to_string(i + 1));
            if (name.empty()) continue;
            const float size = 21.f, mid = (cy0 + cy1) * 0.5f + (ch > 90.f ? 8.f : 6.f);
            const size_t cut = BreakAt(name, cw - 20.f, [&](const std::string& s) { return p.WS(size, s); });
            if (cut == std::string::npos) p.Sans(size, (cx0 + cx1) * 0.5f, mid - 14.f, ink, name, 0.5f);
            else {
                p.Sans(size, (cx0 + cx1) * 0.5f, mid - 27.f, ink, name.substr(0, cut), 0.5f);
                p.Sans(size, (cx0 + cx1) * 0.5f, mid - 1.f, ink, name.substr(cut + 1), 0.5f);
            }
        }
    }

    Act_ DrawSheet(const Pen& p)
    {
        Act_ act_out = Act_::None;
        theme = P3::VIOLET;
        const float x0 = p.L - 20.f, x1 = p.R + 20.f, y0 = 52.f, y1 = 1028.f;
        p.Window(x0, y0, x1, y1);

        // the heading and the way out
        const Act* act = Current(model.run);
        const Stage* here = act ? Here(*act) : nullptr;
        p.Head(34.f, x0 + 26.f, y0 + 12.f, P3::HEAD, "Hero and party");
        if (act) p.Sans(21.f, x0 + 26.f + p.WH(34.f, "Hero and party") + 24.f, y0 + 22.f, P3::TEXT2, "Act " + Roman(model.run.act) + DOT + (here ? here->name : act->name));
        if (CloseBox(p, x1 - 52.f, y0 + 12.f)) act_out = Act_::Close;

        // the foot
        p.Divider(x0 + 14.f, y1 - 56.f, x1 - 14.f, y1 - 56.f);
        float kx = x0 + 24.f;
        if (Key(p, "key:close", kx, y1 - 45.f, "Esc", "Back to the game")) act_out = Act_::Close;
        if (Key(p, "key:swap", kx, y1 - 45.f, "Tab", "The run map")) act_out = Act_::Swap;
        p.Sans(20.f, x1 - 24.f, y1 - 40.f, P3::TEXT2, std::string("Placeholder data") + DOT + "kit/menus.txt", 1.f);

        // the left column: who is in the party, the run's facts
        const float lx0 = x0 + 24.f, lx1 = x0 + 340.f, top = y0 + 88.f;
        p.Divider(lx1 + 20.f, y0 + 70.f, lx1 + 20.f, y1 - 62.f);
        const auto& members = model.party.members;
        p.Head(27.f, lx0, top - 8.f, P3::HEAD, "Party");
        p.Sans(20.f, lx1, top - 2.f, P3::TEXT2, std::to_string(members.size()) + " of " + std::to_string(model.party.max), 1.f);
        float y = top + 36.f;
        for (const auto& m : members) {
            const Badge badge = BadgeOf(m.state);
            const bool you = m.state == MemberState::You, fallen = m.state == MemberState::Fallen;
            p.Cell(lx0, y, lx1, y + 46.f, you ? P3::State::Selected : P3::State::Rest);
            p.Head(24.f, lx0 + 14.f, y + 9.f, fallen ? P3::OFF : P3::HEAD, m.name);
            p.Sans(19.f, lx1 - 12.f, y + 11.f, you ? P3::WHITE : badge.ink, badge.word, 1.f);
            y += 54.f;
        }
        y += 26.f;
        p.Head(27.f, lx0, y - 8.f, P3::HEAD, "This run");
        y += 36.f;
        const auto row = [&](const char* name, const std::string& value) {
            p.Sans(20.f, lx0 + 2.f, y + 9.f, P3::TEXT2, name);
            float size = 21.f;
            while (size > 15.f && p.WS(size, value) > lx1 - lx0 - 110.f) size -= 1.f;
            p.Sans(size, lx1 - 2.f, y + (44.f - size * 1.25f) * 0.5f, P3::TEXT, value, 1.f);
            p.Divider(lx0, y + 43.f, lx1, y + 43.f);
            y += 44.f;
        };
        row("Act", act ? Roman(model.run.act) + " of " + Roman(static_cast<int>(model.run.acts.size())) : "none");
        row("Stage", here ? here->name : "none");
        if (act) row("Cleared", std::to_string(Count(*act, StageState::Done)) + " of " + std::to_string(act->stages.size()));
        row("Loop", std::to_string(model.run.loop));
        row("Gold", std::to_string(model.run.gold));
        row("Seed", std::to_string(model.run.seed));

        // the members' cards
        if (members.empty()) {
            Empty(p, "No party");
            return act_out;
        }
        const float cx0 = lx1 + 44.f, cx1 = x1 - 24.f, cy0 = y0 + 88.f, cy1 = y1 - 80.f, gap = 20.f, n = static_cast<float>(members.size());
        const float ch = std::min(400.f, (cy1 - cy0 - gap * (n - 1.f)) / n);
        for (size_t i = 0; i < members.size(); i++) {
            const float top_y = cy0 + (ch + gap) * static_cast<float>(i);
            Card(p, members[i], i, cx0, top_y, cx1, top_y + ch);
        }
        return act_out;
    }

    struct MenusFeature : Feature {
        void Initialize() override { Load(); }


        // /kit map, /kit sheet: open, close, or swap. /kit menus <file>: read that file of the kit folder instead of menus.txt (a test's).
        bool Command(const std::string& line) override
        {
            if (line == "map" || line == "sheet") {
                asked = static_cast<int>(line == "map" ? Menu::Map : Menu::Sheet);
                return true;
            }
            if (line.rfind("menus ", 0) == 0) {
                const std::string name = Trim(line.substr(6));
                const bool plain = !name.empty() && name[0] != '.' && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos;
                if (plain) {
                    const std::lock_guard lock(name_mutex);
                    file_name = name;
                }
                Log::Log("OpenGW kit: menus: %s %s\n", plain ? "the next opening reads" : "not a file name of the kit folder:", name.c_str());
                return true;
            }
            return false;
        }

        void Show(const Menu next, const char* why)
        {
            if (next == shown) return;
            Log::Log("OpenGW kit: menus: %s (%s)\n", next == Menu::Map ? "the map opens" : next == Menu::Sheet ? "the sheet opens" : "closed", why);
            shown = next;
            open_t = 0.f;
            first_frame = true;
            if (next != Menu::None) Load();
        }

        void Draw(const Frame& screen, IDirect3DDevice9*) override
        {
            if (const int want = asked.exchange(0)) Show(Toggle(shown, static_cast<Menu>(want)), "/kit");
            if (shown != Menu::None && !GW::Map::GetIsMapLoaded()) Show(Menu::None, "a load screen");
            if (shown == Menu::None) return;
            const auto& io = ImGui::GetIO();
            open_t += io.DeltaTime;
            fade = EaseOut(Span(open_t, 0.f, 0.3f));
            ImGui::SetNextFrameWantCaptureKeyboard(true); // the game gets no keys while a menu is up
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
            if (first_frame) ImGui::SetNextWindowFocus();
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
            Act_ act = Act_::None;
            if (ImGui::Begin("##OpenGWKitMenu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse)) {
                const float half = std::min(960.f, screen.w / (2.f * screen.s)); // how much of the canvas's width shows, each side of its middle
                const Pen pen{Frame{ImGui::GetWindowDrawList(), screen.w, screen.h, screen.s}, 960.f - half + 44.f, 960.f + half - 44.f, first_frame};
                act = shown == Menu::Map ? DrawMap(pen) : DrawSheet(pen);
                ImGui::SetCursorScreenPos(ImVec2(0, 0));
                ImGui::Dummy(io.DisplaySize);
            }
            ImGui::End();
            ImGui::PopStyleVar(3);
            first_frame = false;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) act = Act_::Close;
            else if (ImGui::IsKeyPressed(ImGuiKey_Tab, false)) act = Act_::Swap;
            if (act == Act_::Close) Show(Menu::None, "Esc or the close button");
            else if (act == Act_::Swap) Show(shown == Menu::Map ? Menu::Sheet : Menu::Map, "Tab");
        }
    };

    MenusFeature feature;
    const struct Registrar {
        Registrar() { OpenGWKitDraw::Register(&feature); }
    } registrar;
}
