#include "stdafx.h"

#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/ChatMgr.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/UIMgr.h>
#include <GWCA/Utilities/Hooker.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/StoCMgr.h>
#include <GWCA/Packets/StoC.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>

#include <set>

#include <Logger.h>
#include <Modules/Resources.h>
#include <Utils/FontLoader.h>

#include "Kit.h"
#include "KitDraw.h"
#include "OpenGWControls.h"
#include "OpenGWKit.h"

namespace {
    using namespace OpenGWKitLogic;
    using namespace OpenGWKitDraw;

    constexpr const char* face_files[FACES] = {"cinzel-700.ttf", "baskerville.ttf", "baskerville-italic.ttf", "barlow-600.ttf", "plexmono.ttf", "roman.otf", "roman-italic.otf"};
    ImFont* faces[FACES] = {};
    std::map<std::string, ImFont*> fonts; // every file of kit/fonts, by its name without the extension

    std::vector<Feature*>& Features()
    {
        static std::vector<Feature*> all;
        return all;
    }

    struct Playing {
        Cue cue;
        double start = 0.0;
    };

    std::filesystem::path kit_dir;
    std::map<std::string, std::unique_ptr<Tex>> textures;
    std::vector<Cue> reel;       // sorted by time
    size_t reel_next = 0;
    double reel_clock = -1.0;    // < 0: not playing (/kit reel starts it)
    double clock_s = 0.0;
    std::vector<Playing> playing;
    std::mutex inbox_mutex;
    std::vector<Cue> inbox;      // cues typed as /kit ... or fed by the engine (OnFeed), taken by Draw
    bool replay = false;
    bool map_was = false;        // a map was loaded at the last Draw
    GW::Constants::MapID last_map_id = GW::Constants::MapID::None;
    GW::Constants::InstanceType last_inst_type = GW::Constants::InstanceType::Loading;
    uint32_t last_inst_time = 0;
    bool hello_due = false;      // this load's "/knob overlay 1" has not gone yet
    StandingState standing_state; // latest #kit|s|v=1|... standing state, cleared on !map_now
    GW::HookEntry feed_entry;

    std::filesystem::path KitDir()
    {
        HMODULE self = nullptr;
        wchar_t path[MAX_PATH * 2] = {};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&KitDir), &self)) return {};
        const auto length = GetModuleFileNameW(self, path, _countof(path));
        if (length == 0 || length >= _countof(path)) return {};
        return std::filesystem::path(path).parent_path() / L"kit";
    }


}
namespace OpenGWKitDraw {
    const std::filesystem::path& Dir() { return kit_dir; }
    void Register(Feature* feature) { Features().push_back(feature); }

    Tex* Texture(const std::string& rel)
    {
        auto& slot = textures[rel];
        if (!slot) slot = std::make_unique<Tex>();
        if (!slot->asked) {
            slot->asked = true;
            const auto path = kit_dir / rel;
            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) {
                Log::Log("OpenGW kit: no %s\n", rel.c_str());
            }
            else {
                Resources::LoadTexture(&slot->tex, path, [rel](const bool ok, const std::wstring&) {
                    if (!ok) Log::Log("OpenGW kit: %s did not load as a texture\n", rel.c_str());
                });
            }
        }
        if (slot->tex && slot->w == 0.f) {
            D3DSURFACE_DESC desc{};
            if (SUCCEEDED(slot->tex->GetLevelDesc(0, &desc))) {
                slot->w = static_cast<float>(desc.Width);
                slot->h = static_cast<float>(desc.Height);
            }
        }
        return slot->tex && slot->w > 0.f ? slot.get() : nullptr;
    }
}
namespace {

    std::string FrameName(const std::string& dir, const int i)
    {
        char name[16];
        snprintf(name, sizeof(name), "/%03d.png", i);
        return dir + name;
    }

    constexpr const char* button_names[] = {"begin-run", "kneel", "btn-go", "abandon-run"};

    // Ask for everything a cue will draw, so it is loaded before the cue plays.
    void Preload(const Cue& cue)
    {
        if (cue.kind == "image") Texture(Arg(cue, "file"));
        if (cue.kind == "seq") {
            const int n = static_cast<int>(ArgF(cue, "n", 0.f));
            for (int i = 0; i < n; i++) Texture(FrameName(Arg(cue, "dir"), i));
        }
        if (cue.kind == "buttons") {
            for (const auto* name : button_names) {
                for (const auto* state : {"rest", "hover", "pressed"}) Texture(std::string("buttons/") + name + "-" + state + ".png");
            }
            for (const auto* state : {"running", "running-hover", "running-pressed", "paused", "paused-hover", "paused-pressed"}) Texture(std::string("buttons/pause-toggle-") + state + ".png");
        }
    }

    // ---- drawing -------------------------------------------------------------------------------------------------------
}
namespace OpenGWKitDraw {
    ImU32 Col(const uint32_t rgb, const float alpha) { return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, static_cast<int>(Clamp01(alpha) * 255.f + 0.5f)); }

    ImFont* FontOf(const Face face) { return faces[face] ? faces[face] : ImGui::GetFont(); }
    ImFont* Font(const std::string& stem, const Face fallback)
    {
        const auto it = fonts.find(stem);
        return it != fonts.end() && it->second ? it->second : FontOf(fallback);
    }

    float TextWidth(const Face face, const float size, const std::string& text, const float tracking) { return TextWidth(FontOf(face), size, text, tracking); }
    float TextWidth(ImFont* font, const float size, const std::string& text, const float tracking)
    {
        if (text.empty()) return 0.f;
        const float w = font->CalcTextSizeA(size, FLT_MAX, 0.f, text.c_str(), text.c_str() + text.size()).x;
        return w + tracking * static_cast<float>(Letters(text).size() - 2);
    }

    // align: 0 from x, 0.5 centred on x, 1 ending at x. y is the top of the line.
    void Text(const Frame& f, const Face face, const float size, const float x, const float y, const ImU32 col, const std::string& text, const float align, const float tracking) { Text(f, FontOf(face), size, x, y, col, text, align, tracking); }
    void Text(const Frame& f, ImFont* font, const float size, float x, const float y, const ImU32 col, const std::string& text, const float align, const float tracking)
    {
        if (text.empty() || (col >> IM_COL32_A_SHIFT) == 0) return;
        x -= TextWidth(font, size, text, tracking) * align;
        if (tracking == 0.f) {
            f.dl->AddText(font, size, ImVec2(std::round(x), std::round(y)), col, text.c_str(), text.c_str() + text.size());
            return;
        }
        const auto at = Letters(text);
        for (size_t i = 0; i + 1 < at.size(); i++) {
            const char* a = text.c_str() + at[i];
            const char* b = text.c_str() + at[i + 1];
            f.dl->AddText(font, size, ImVec2(std::round(x), std::round(y)), col, a, b);
            x += font->CalcTextSizeA(size, FLT_MAX, 0.f, a, b).x + tracking;
        }
    }

    void Diamond(const Frame& f, const float cx, const float cy, const float r, const ImU32 col, const bool filled, const float thick)
    {
        const ImVec2 a(cx, cy - r), b(cx + r, cy), c(cx, cy + r), d(cx - r, cy);
        if (filled) f.dl->AddQuadFilled(a, b, c, d, col);
        else f.dl->AddQuad(a, b, c, d, col, thick);
    }

    // The chapter rule: a hairline drawn out from a centre diamond; p is how much of it is drawn.
    void RuleDiamond(const Frame& f, const float cx, const float y, const float half, const float p, const float alpha)
    {
        const float gap = 16.f * f.s, reach = gap + (half - gap) * EaseOut(p);
        const float line = std::max(1.f, std::round(f.s));
        f.dl->AddLine(ImVec2(cx - reach, y), ImVec2(cx - gap, y), Col(GOLD, alpha * 0.6f), line);
        f.dl->AddLine(ImVec2(cx + gap, y), ImVec2(cx + reach, y), Col(GOLD, alpha * 0.6f), line);
        Diamond(f, cx, y, 5.f * f.s, Col(GOLD, alpha * Span(p, 0.f, 0.3f)));
    }

    // The page behind a full-screen card: the night ground and the tint washing in from the top.
    void Ground(const Frame& f, const uint32_t tint, const float alpha)
    {
        f.dl->AddRectFilled(ImVec2(0, 0), ImVec2(f.w, f.h), Col(NIGHT, alpha));
        f.dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(f.w, f.h * 0.62f), Col(tint, alpha * 0.85f), Col(tint, alpha * 0.55f), Col(tint, 0.f), Col(tint, 0.f));
    }
}
namespace {

    // The party wipe (the kit's wipe-5-grenth): the page goes dark, two rules are drawn, the line is set a letter at a time.
    bool DrawWipe(const Frame& f, const Cue& cue, const float t)
    {
        const std::string title = Arg(cue, "title", "All fall to me, in time."), sub = Arg(cue, "sub", "Rise. The act begins again."), by = Upper(Arg(cue, "by", "Grenth"));
        const Tint tint = TintOf(Arg(cue, "tint", "steel"));
        const auto letters = Letters(title);
        const float set_from = 1.0f, set_step = 0.055f, set_end = set_from + set_step * static_cast<float>(letters.size());
        const float hold = ArgF(cue, "hold", 3.0f), out_at = set_end + 1.5f + hold, out_len = 0.9f;
        const float out = 1.f - Span(t, out_at, out_len);
        Ground(f, tint.mid, EaseOut(Span(t, 0.f, 0.9f)) * 0.97f * out);
        const float cx = f.w * 0.5f, a = out;
        RuleDiamond(f, cx, f.Y(238.f), 620.f * f.s, Span(t, 0.35f, 0.9f), a);
        RuleDiamond(f, cx, f.Y(842.f), 620.f * f.s, Span(t, 0.5f, 0.9f), a);
        const float size = 92.f * f.s;
        float x = cx - TextWidth(ROMAN, size, title) * 0.5f;
        auto* font = FontOf(ROMAN);
        for (size_t i = 0; i + 1 < letters.size(); i++) {
            const char* b = title.c_str() + letters[i];
            const char* e = title.c_str() + letters[i + 1];
            const float p = EaseOut(Span(t, set_from + set_step * static_cast<float>(i), 0.3f));
            f.dl->AddText(font, size, ImVec2(std::round(x), std::round(f.Y(408.f) + (1.f - p) * 8.f * f.s)), Col(tint.ink, p * a), b, e);
            x += font->CalcTextSizeA(size, FLT_MAX, 0.f, b, e).x;
        }
        const float ps = EaseOut(Span(t, set_end + 0.3f, 0.7f));
        Text(f, ROMAN_ITALIC, 44.f * f.s, cx, f.Y(540.f) + (1.f - ps) * 10.f * f.s, Col(CREAM, ps * a), sub, 0.5f);
        Text(f, BARLOW, 22.f * f.s, cx, f.Y(636.f), Col(GOLD, Span(t, set_end + 0.9f, 0.6f) * a), by, 0.5f, 6.f * f.s);
        return t < out_at + out_len;
    }

    // A full-screen ruled card (the kit's zone-complete-ruled): page frame, a tick lozenge, kicker, title, chapter rule, one line.
    bool DrawCard(const Frame& f, const Cue& cue, const float t)
    {
        const Tint tint = TintOf(Arg(cue, "tint", "green"));
        const float hold = ArgF(cue, "hold", 2.6f), out_at = 1.9f + hold, out_len = 0.7f, a = 1.f - Span(t, out_at, out_len);
        Ground(f, tint.mid, EaseOut(Span(t, 0.f, 0.7f)) * 0.95f * a);
        const float cx = f.w * 0.5f, line = std::max(1.f, std::round(f.s));
        const float pf = EaseOut(Span(t, 0.2f, 0.8f)), inset = 44.f * f.s;
        // the page frame is ruled in from the middle of each side
        const float hw = (f.w * 0.5f - inset) * pf, hh = (f.h * 0.5f - inset) * pf, cy = f.h * 0.5f;
        const ImU32 gold = Col(GOLD, 0.75f * a * Span(t, 0.2f, 0.2f)), gold2 = Col(GOLD, 0.3f * a * Span(t, 0.7f, 0.4f));
        f.dl->AddLine(ImVec2(cx - hw, inset), ImVec2(cx + hw, inset), gold, line);
        f.dl->AddLine(ImVec2(cx - hw, f.h - inset), ImVec2(cx + hw, f.h - inset), gold, line);
        f.dl->AddLine(ImVec2(inset, cy - hh), ImVec2(inset, cy + hh), gold, line);
        f.dl->AddLine(ImVec2(f.w - inset, cy - hh), ImVec2(f.w - inset, cy + hh), gold, line);
        f.dl->AddRect(ImVec2(inset + 8.f * f.s, inset + 8.f * f.s), ImVec2(f.w - inset - 8.f * f.s, f.h - inset - 8.f * f.s), gold2, 0.f, 0, line);
        // the lozenge and its tick
        const float ly = f.Y(372.f), r = 26.f * f.s, pl = EaseOut(Span(t, 0.6f, 0.5f));
        Diamond(f, cx, ly, r * (0.6f + 0.4f * pl), Col(GOLD, pl * a), false, line * 1.5f);
        const float pt = Span(t, 0.95f, 0.35f);
        if (pt > 0.f) {
            const ImVec2 p0(cx - 10.f * f.s, ly), p1(cx - 3.f * f.s, ly + 7.f * f.s), p2(cx + 11.f * f.s, ly - 8.f * f.s);
            const float k1 = Clamp01(pt / 0.4f), k2 = Clamp01((pt - 0.4f) / 0.6f);
            f.dl->AddLine(p0, ImVec2(p0.x + (p1.x - p0.x) * k1, p0.y + (p1.y - p0.y) * k1), Col(tint.ink, a), line * 2.f);
            if (k2 > 0.f) f.dl->AddLine(p1, ImVec2(p1.x + (p2.x - p1.x) * k2, p1.y + (p2.y - p1.y) * k2), Col(tint.ink, a), line * 2.f);
        }
        Text(f, BARLOW, 24.f * f.s, cx, f.Y(430.f), Col(tint.ink, Span(t, 0.8f, 0.5f) * a), Upper(Arg(cue, "kicker", "Zone complete")), 0.5f, 5.f * f.s);
        const float pt2 = EaseOut(Span(t, 0.9f, 0.7f));
        Text(f, CINZEL, 96.f * f.s, cx, f.Y(470.f) + (1.f - pt2) * 12.f * f.s, Col(CREAM, pt2 * a), Arg(cue, "title", "Lakeside County"), 0.5f);
        RuleDiamond(f, cx, f.Y(612.f), 260.f * f.s, Span(t, 1.2f, 0.7f), a);
        Text(f, BASK_ITALIC, 32.f * f.s, cx, f.Y(642.f), Col(tint.ink, Span(t, 1.5f, 0.6f) * a), Arg(cue, "sub", "The stage boss has fallen."), 0.5f);
        return t < out_at + out_len;
    }

    // The largest size up to `size` at which the text fits the width (never under 60% of it).
    float FitSize(ImFont* font, float size, const std::string& text, const float width)
    {
        const float least = size * 0.6f;
        while (size > least && TextWidth(font, size, text) > width) size *= 0.95f;
        return size;
    }

    // The stage band, level 3 (a notification: one of the client's own windows): a wide shallow window centred where the band sat,
    // the fight visible all round it. A label, the heading, one line; its tint is the corner's wash and the label's ink.
    bool DrawBand(const Frame& f, const Cue& cue, const float t)
    {
        const std::string tint_name = Arg(cue, "tint", "green");
        const Tint tint = TintOf(tint_name);
        const float in = 0.5f, hold = ArgF(cue, "hold", 2.8f), out = 0.45f, s = f.s;
        const float a = Envelope(t, 0.3f, in + hold - 0.3f, out), rise = (1.f - EaseOut(Span(t, 0.f, in))) * 14.f * s;
        const std::string label = Arg(cue, "label", "Stage cleared"), title = Arg(cue, "title", "Lakeside County"), sub = Arg(cue, "sub", "A tome skill awaits.");
        auto* sans = L3::Sans();
        auto* head = L3::Head();
        const float pad = 70.f * s, most = 1300.f * s, room = most - 2.f * pad;
        const float label_size = FitSize(sans, 22.f * s, label, room), title_size = FitSize(head, 56.f * s, title, room), sub_size = FitSize(sans, 24.f * s, sub, room);
        const float want = std::max({TextWidth(sans, label_size, label), TextWidth(head, title_size, title), TextWidth(sans, sub_size, sub)});
        const float w = std::clamp(want + 2.f * pad, 760.f * s, most), h = 168.f * s, cx = std::round(f.w * 0.5f);
        const ImVec2 p0(std::round(f.w * 0.5f - w * 0.5f), std::round(f.Y(ArgF(cue, "y", 470.f)) - h * 0.5f + rise)), p1(p0.x + std::round(w), p0.y + std::round(h));
        L3::Window(f.dl, p0, p1, s, a, L3::Wash(tint_name));
        const float pt = Span(t, 0.25f, 0.35f);
        L3::Label(f, sans, label_size, cx, p0.y + 20.f * s, L3::SoftInk(tint.ink), a * pt, label, 0.5f);
        L3::Label(f, head, title_size, cx, p0.y + 48.f * s + (56.f * s - title_size) * 0.5f, L3::HEAD, a * pt, title, 0.5f);
        L3::Label(f, sans, sub_size, cx, p0.y + 116.f * s, L3::INK, a * Span(t, 0.4f, 0.4f), sub, 0.5f);
        return !Over(t, in, hold, out);
    }

    // A corner toast, level 3: a small window of the client's own kind, a marker cell in its tint (dark), a label, a name and one line.
    bool DrawToast(const Frame& f, const Cue& cue, const float t)
    {
        const std::string tint_name = Arg(cue, "tint", "violet");
        const Tint tint = TintOf(tint_name);
        const uint32_t wash = L3::Wash(tint_name);
        const float in = 0.45f, hold = ArgF(cue, "hold", 3.2f), out = 0.35f, a = Envelope(t, in, hold, out), s = f.s;
        const std::string label = Arg(cue, "label", "Skill learned"), title = Arg(cue, "title", "Sever Artery"), sub = Arg(cue, "sub", "Sword attack");
        auto* sans = L3::Sans();
        auto* head = L3::Head();
        const float pad = 22.f * s, cell = std::round(86.f * s), text_x = cell + 20.f * s, most = 620.f * s, room = most - text_x - pad;
        const float label_size = FitSize(sans, 21.f * s, label, room), title_size = FitSize(head, 34.f * s, title, room), sub_size = FitSize(sans, 22.f * s, sub, room);
        const float want = std::max({TextWidth(sans, label_size, label), TextWidth(head, title_size, title), TextWidth(sans, sub_size, sub)});
        const float w = std::clamp(want + text_x + pad, 400.f * s, most), h = 124.f * s;
        const float x = f.Y(ArgF(cue, "x", 56.f)) - (1.f - EaseOut(Span(t, 0.f, in))) * 30.f * s;
        const float y = f.Y(ArgF(cue, "y", 300.f)) - Span(t, in + hold, out) * 14.f * s;
        const ImVec2 p0(std::round(x), std::round(y)), p1(std::round(x + w), std::round(y + h));
        L3::Window(f.dl, p0, p1, s, a, wash);
        // the marker cell: the tint, dark, inside the frame's left end; a line parts it from the text
        const float edge = std::max(2.f, std::round(2.f * s)) + 1.f, r = std::max(0.f, std::round(9.f * s) - edge);
        const ImVec2 c0(p0.x + edge, p0.y + edge), c1(p0.x + cell, p1.y - edge);
        const ImU32 dark = Col(L3::Mix(wash, 0x000000, 0.45f), 0.96f * a), lit = Col(L3::Mix(wash, 0xffffff, 0.1f), 0.96f * a);
        const float my = c0.y + (c1.y - c0.y) * 0.5f;
        f.dl->AddRectFilled(c0, c1, dark, r, ImDrawFlags_RoundCornersLeft);
        f.dl->AddRectFilledMultiColor(ImVec2(c0.x, c0.y + r), ImVec2(c1.x, my), dark, dark, lit, lit);
        f.dl->AddRectFilledMultiColor(ImVec2(c0.x, my), ImVec2(c1.x, c1.y - r), lit, lit, dark, dark);
        f.dl->AddLine(ImVec2(c1.x, c0.y), ImVec2(c1.x, c1.y), Col(L3::SILVER, 0.55f * a), 1.f);
        f.dl->AddLine(ImVec2(c1.x + 1.f, c0.y), ImVec2(c1.x + 1.f, c1.y), Col(0x000000, 0.6f * a), 1.f);
        const ImVec2 g(std::round((c0.x + c1.x) * 0.5f), std::round(my));
        const float gp = EaseOut(Span(t, 0.2f, 0.5f));
        f.dl->AddCircle(g, 15.f * s * gp, Col(tint.ink, 0.9f * a), 0, std::max(1.5f, 2.f * s));
        f.dl->AddCircleFilled(g, 4.5f * s * gp, Col(tint.ink, 0.9f * a));
        const float tx = p0.x + text_x, pt = Span(t, 0.2f, 0.35f);
        L3::Label(f, sans, label_size, tx, p0.y + 15.f * s, L3::SoftInk(tint.ink), a * pt, label);
        L3::Label(f, head, title_size, tx, p0.y + 40.f * s + (34.f * s - title_size) * 0.5f, L3::HEAD, a * pt, title);
        L3::Label(f, sans, sub_size, tx, p0.y + 84.f * s, L3::INK, a * Span(t, 0.3f, 0.35f), sub);
        return !Over(t, in, hold, out);
    }

    // One of the kit's own PNGs, brought in the kit's way. motion: fade, rise, stamp (pressed on from larger, with one flash).
    bool DrawImage(const Frame& f, const Cue& cue, const float t)
    {
        const float in = ArgF(cue, "in", 0.5f), hold = ArgF(cue, "hold", 3.f), out = ArgF(cue, "out", 0.5f);
        const auto* tex = Texture(Arg(cue, "file"));
        if (!tex) return !Over(t, in, hold, out);
        const std::string motion = Arg(cue, "motion", "fade");
        const float p = EaseOut(Span(t, 0.f, in)), a = Envelope(t, in, hold, out);
        float scale = ArgF(cue, "scale", 1.f) * f.s, dy = 0.f;
        if (motion == "stamp") scale *= 1.f + 0.22f * (1.f - p);
        if (motion == "rise") dy = (1.f - p) * 26.f * f.s;
        const float cx = f.X(ArgF(cue, "cx", 960.f)), cy = f.Y(ArgF(cue, "cy", 540.f)) + dy, hw = tex->w * scale * 0.5f, hh = tex->h * scale * 0.5f;
        f.dl->AddImage(reinterpret_cast<ImTextureID>(tex->tex), ImVec2(cx - hw, cy - hh), ImVec2(cx + hw, cy + hh), ImVec2(0, 0), ImVec2(1, 1), Col(0xffffff, a));
        if (motion == "stamp") {
            const float flash = Span(t, in * 0.8f, 0.06f) * (1.f - Span(t, in * 0.8f + 0.06f, 0.18f));
            if (flash > 0.f) f.dl->AddRectFilled(ImVec2(cx - hw, cy - hh), ImVec2(cx + hw, cy + hh), Col(0xfff3c4, 0.16f * flash));
        }
        return !Over(t, in, hold, out);
    }

    // A kit clip as its rendered frames (dir/000.png ...), played at its own rate; it holds its last frame, then fades.
    bool DrawSeq(const Frame& f, const Cue& cue, const float t)
    {
        const int n = static_cast<int>(ArgF(cue, "n", 0.f));
        const float fps = ArgF(cue, "fps", 30.f), run = static_cast<float>(n) / fps, hold = ArgF(cue, "hold", 1.2f), out = ArgF(cue, "out", 0.4f);
        const Tex* tex = nullptr;
        for (int i = FrameAt(t, fps, n); i >= 0 && !tex; i--) tex = Texture(FrameName(Arg(cue, "dir"), i)); // a frame not loaded yet shows the one before it
        if (tex) {
            const float scale = ArgF(cue, "scale", 1.f) * f.s, a = 1.f - Span(t, run + hold, out);
            const float cx = f.X(ArgF(cue, "cx", 960.f)), cy = f.Y(ArgF(cue, "cy", 540.f)), hw = tex->w * scale * 0.5f, hh = tex->h * scale * 0.5f;
            f.dl->AddImage(reinterpret_cast<ImTextureID>(tex->tex), ImVec2(cx - hw, cy - hh), ImVec2(cx + hw, cy + hh), ImVec2(0, 0), ImVec2(1, 1), Col(0xffffff, a));
        }
        return t < run + hold + out;
    }

    // The kit's buttons as real controls: each is its rest, hover or pressed PNG by what the mouse is doing. Pause is wired to the
    // engine's own /pause through OpenGW Controls; the others answer with a toast. states=1 lays the three states out side by side.
    bool DrawButtons(const Frame& f, const Cue& cue, const float t, std::vector<Cue>& spawn)
    {
        const float life = ArgF(cue, "hold", 8.f), a = Envelope(t, 0.3f, life, 0.3f), scale = ArgF(cue, "scale", 0.8f) * f.s;
        const bool states = ArgF(cue, "states", 0.f) > 0.f;
        const float x0 = f.Y(ArgF(cue, "x", 60.f)), y0 = f.Y(ArgF(cue, "y", 300.f));
        if (states) {
            float y = y0;
            for (const auto* name : button_names) {
                float x = x0, row = 0.f;
                for (const auto* state : {"rest", "hover", "pressed"}) {
                    if (const auto* tex = Texture(std::string("buttons/") + name + "-" + state + ".png")) {
                        f.dl->AddImage(reinterpret_cast<ImTextureID>(tex->tex), ImVec2(x, y), ImVec2(x + tex->w * scale, y + tex->h * scale), ImVec2(0, 0), ImVec2(1, 1), Col(0xffffff, a));
                        x += tex->w * scale;
                        row = std::max(row, tex->h * scale);
                    }
                }
                y += row - 30.f * scale;
            }
            return !Over(t, 0.3f, life, 0.3f);
        }
        ImGui::SetNextWindowPos(ImVec2(x0, y0), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        if (ImGui::Begin("##OpenGWKitButtons", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
            auto* dl = ImGui::GetWindowDrawList();
            const auto button = [&](const std::string& id, const std::string& base) {
                const auto* rest = Texture("buttons/" + base + (base.find("pause-toggle") == 0 ? "" : "-rest") + ".png");
                if (!rest) return false;
                const ImVec2 size(rest->w * scale, rest->h * scale - 30.f * scale); // the PNGs carry a margin; rows overlap it
                const bool clicked = ImGui::InvisibleButton(id.c_str(), size);
                const auto* tex = ImGui::IsItemActive() ? Texture("buttons/" + base + "-pressed.png") : ImGui::IsItemHovered() ? Texture("buttons/" + base + "-hover.png") : rest;
                if (!tex) tex = rest;
                const ImVec2 p = ImGui::GetItemRectMin();
                dl->AddImage(reinterpret_cast<ImTextureID>(tex->tex), p, ImVec2(p.x + tex->w * scale, p.y + tex->h * scale), ImVec2(0, 0), ImVec2(1, 1), Col(0xffffff, a));
                return clicked;
            };
            auto& controls = OpenGWControls::Instance();
            if (button("pause", controls.IsPaused() ? "pause-toggle-paused" : "pause-toggle-running")) {
                controls.RequestPause();
                Log::Log("OpenGW kit: button pause pressed (sent as /pause)\n");
            }
            for (const auto* name : button_names) {
                if (!button(name, name)) continue;
                Log::Log("OpenGW kit: button %s pressed\n", name);
                Cue toast;
                toast.kind = "toast";
                toast.arg = {{"label", "Button pressed"}, {"title", name}, {"sub", "The click reached the Toolbox."}, {"tint", std::string(name) == "abandon-run" ? "wine" : std::string(name) == "btn-go" ? "green" : "violet"}, {"x", "700"}, {"y", "330"}, {"hold", "2.2"}};
                spawn.push_back(toast);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        return !Over(t, 0.3f, life, 0.3f);
    }

    // ---- dev: the textures the client draws with, saved with the hash a texture pack names them by ---------------------------
    // /kit dump on: every 2D texture the client sets from then is saved once as <toolbox folder>/texdump/<CRC32>_<w>x<h>.dds. The hash is the
    // CRC-32 (reflected 0xEDB88320, start 0xFFFFFFFF, no final xor) of level 0's first bits-per-pixel * w * h / 8 bytes: what uMod-style packs key on.
    std::atomic<bool> dump_on = false;
    using SetTexture_t = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
    SetTexture_t set_texture_real = nullptr;
    void* set_texture_target = nullptr;
    std::mutex dump_mutex;
    std::set<IDirect3DBaseTexture9*> dump_seen;
    std::vector<IDirect3DTexture9*> dump_todo;
    uint32_t dump_saved = 0, dump_skipped = 0;

    HRESULT __stdcall OnSetTexture(IDirect3DDevice9* device, const DWORD stage, IDirect3DBaseTexture9* tex)
    {
        if (dump_on && tex && tex->GetType() == D3DRTYPE_TEXTURE) {
            const std::lock_guard lock(dump_mutex);
            if (dump_seen.size() < 6000 && dump_seen.insert(tex).second) {
                tex->AddRef();
                dump_todo.push_back(static_cast<IDirect3DTexture9*>(tex));
            }
        }
        return set_texture_real(device, stage, tex);
    }

    struct DdsFormat {
        uint32_t bits, flags, fourcc, r, g, b, a;
    };
    bool DdsOf(const D3DFORMAT format, DdsFormat& d)
    {
        switch (format) {
            case D3DFMT_A8R8G8B8: d = {32, 0x41, 0, 0xff0000, 0xff00, 0xff, 0xff000000}; return true;
            case D3DFMT_X8R8G8B8: d = {32, 0x40, 0, 0xff0000, 0xff00, 0xff, 0}; return true;
            case D3DFMT_R5G6B5: d = {16, 0x40, 0, 0xf800, 0x7e0, 0x1f, 0}; return true;
            case D3DFMT_A1R5G5B5: d = {16, 0x41, 0, 0x7c00, 0x3e0, 0x1f, 0x8000}; return true;
            case D3DFMT_A4R4G4B4: d = {16, 0x41, 0, 0xf00, 0xf0, 0xf, 0xf000}; return true;
            case D3DFMT_A8: d = {8, 0x2, 0, 0, 0, 0, 0xff}; return true;
            case D3DFMT_L8: d = {8, 0x20000, 0, 0xff, 0, 0, 0}; return true;
            case D3DFMT_A8L8: d = {16, 0x20001, 0, 0xff, 0, 0, 0xff00}; return true;
            case D3DFMT_DXT1: d = {4, 0x4, static_cast<uint32_t>(format), 0, 0, 0, 0}; return true;
            case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: d = {8, 0x4, static_cast<uint32_t>(format), 0, 0, 0, 0}; return true;
            default: return false;
        }
    }

    void DumpTextures()
    {
        std::vector<IDirect3DTexture9*> todo;
        {
            const std::lock_guard lock(dump_mutex);
            todo.swap(dump_todo);
        }
        if (todo.empty()) return;
        const auto dir = Resources::GetPath("texdump");
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        for (auto* tex : todo) {
            D3DSURFACE_DESC desc{};
            D3DLOCKED_RECT lr{};
            DdsFormat d{};
            if (tex->GetLevelDesc(0, &desc) == D3D_OK && DdsOf(desc.Format, d) && desc.Pool != D3DPOOL_DEFAULT && tex->LockRect(0, &lr, nullptr, D3DLOCK_READONLY) == D3D_OK) {
                const size_t size = static_cast<size_t>(d.bits) * desc.Width * desc.Height / 8;
                const auto* bytes = static_cast<const uint8_t*>(lr.pBits);
                uint32_t crc = 0xffffffff;
                for (size_t i = 0; i < size; i++) {
                    uint32_t data = static_cast<uint32_t>(static_cast<int>(static_cast<signed char>(bytes[i]))); // the packs' hash reads each byte as a signed char
                    for (int bit = 0; bit < 8; bit++, data >>= 1) crc = (crc >> 1) ^ (((crc ^ data) & 1) ? 0xEDB88320u : 0u);
                }
                uint32_t head[32] = {0x20534444, 124, 0x1007u | (d.fourcc ? 0x80000u : 0x8u), desc.Height, desc.Width, d.fourcc ? static_cast<uint32_t>(size) : desc.Width * d.bits / 8};
                head[19] = 32, head[20] = d.flags, head[21] = d.fourcc, head[22] = d.fourcc ? 0 : d.bits, head[23] = d.r, head[24] = d.g, head[25] = d.b, head[26] = d.a, head[27] = 0x1000;
                char name[64];
                snprintf(name, sizeof(name), "%08X_%ux%u.dds", crc, desc.Width, desc.Height);
                if (std::ofstream out(dir / name, std::ios::binary); out) {
                    out.write(reinterpret_cast<const char*>(head), sizeof(head));
                    if (d.fourcc) out.write(reinterpret_cast<const char*>(bytes), static_cast<std::streamsize>(size));
                    else {
                        const size_t line = static_cast<size_t>(desc.Width) * d.bits / 8;
                        for (UINT y = 0; y < desc.Height; y++) out.write(reinterpret_cast<const char*>(bytes) + static_cast<size_t>(y) * lr.Pitch, static_cast<std::streamsize>(line));
                    }
                    dump_saved++;
                }
                tex->UnlockRect(0);
            }
            else dump_skipped++;
            tex->Release();
        }
        Log::Log("OpenGW kit: texture dump: %u saved, %u skipped (a format or pool it does not read)\n", dump_saved, dump_skipped);
    }

    // ---- gMod, when the kit carries one ---------------------------------------------------------------------------------
    // kit/gmod/gMod.dll (not ours: its own licence, never built in) is loaded once, given the device, then every .zip and .tpf beside it.
    bool gmod_tried = false;
    void LoadGmod(IDirect3DDevice9* device)
    {
        gmod_tried = true;
        const auto dir = kit_dir / "gmod";
        std::error_code ec;
        if (!std::filesystem::exists(dir / "gMod.dll", ec)) return;
        const HMODULE dll = LoadLibraryW((dir / "gMod.dll").wstring().c_str());
        const auto set_device = dll ? reinterpret_cast<int (*)(IDirect3DDevice9*)>(GetProcAddress(dll, "SetDevice")) : nullptr;
        const auto add_file = dll ? reinterpret_cast<int (*)(const wchar_t*)>(GetProcAddress(dll, "AddFile")) : nullptr;
        if (!set_device || !add_file) {
            Log::Log("OpenGW kit: gMod.dll %s (error %lu)\n", dll ? "has no SetDevice/AddFile" : "did not load", GetLastError());
            return;
        }
        Log::Log("OpenGW kit: gMod loaded, SetDevice %d\n", set_device(device));
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            const auto ext = entry.path().extension().string();
            if (ext != ".zip" && ext != ".tpf") continue;
            Log::Log("OpenGW kit: gMod AddFile %s: %d\n", entry.path().filename().string().c_str(), add_file(entry.path().wstring().c_str()));
        }
    }

    // One /kit line, however it came (typed, or a Dev button): a feature's own command, the reel, the texture dump, else a cue.
    void RunLine(const std::string& raw)
    {
        const std::string line = Trim(raw);
        for (auto* feature : Features()) {
            if (feature->Command(line)) return;
        }
        const std::lock_guard lock(inbox_mutex);
        if (line == "reel") {
            replay = true;
            return;
        }
        if (line == "dump on" || line == "dump off") {
            dump_on = line == "dump on";
            Log::Log("OpenGW kit: texture dump %s\n", dump_on ? "on" : "off");
            return;
        }
        Cue cue;
        if (ParseCue("0|" + line, cue)) inbox.push_back(cue);
    }

    void OnKitCommand(GW::HookStatus*, const wchar_t*, const int argc, const LPWSTR* argv)
    {
        std::wstring wide;
        for (int i = 1; i < argc; i++) wide += (i > 1 ? L" " : L"") + std::wstring(argv[i]);
        std::string line(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), line.data(), static_cast<int>(line.size()), nullptr, nullptr);
        RunLine(line);
    }

    std::vector<std::string> feed_allow; // the kit's feed.txt (Kit.h FeedShows)
    bool feed_listed = false;

    // The engine's event feed: a chat text starting "#kit|" is a cue for us, not a line for the chat window. Blocked before the client
    // reads it (the engine sends no delivery after it, so nothing of it stays in the chat buffer). Any other text goes on untouched.
    void OnFeed(GW::HookStatus* status, GW::Packet::StoC::MessageCore* packet)
    {
        static_assert(sizeof(wchar_t) == sizeof(uint16_t));
        Cue cue;
        if (!FeedCue(reinterpret_cast<const uint16_t*>(packet->message), std::size(packet->message), cue)) return;
        status->blocked = true; // shown or not, it is never a chat line
        if (!FeedShows(cue, feed_allow, feed_listed)) return;
        const std::lock_guard lock(inbox_mutex);
        inbox.push_back(cue);
    }
}

void OpenGWKitDraw::Line(const std::string& line)
{
    RunLine(line);
}

void OpenGWKitDraw::Play(const Cue& cue)
{
    const std::lock_guard lock(inbox_mutex);
    inbox.push_back(cue);
}

const OpenGWKitLogic::StandingState& OpenGWKitDraw::State()
{
    return standing_state;
}

// The kit's fonts go into the atlas only after the Toolbox's own are in: its default font stays the first, and its icon font merges into
// its own text font, not into one of ours (FontLoader merges into the font added last).
static void LoadKitFonts()
{
    Resources::EnqueueDxTask([](IDirect3DDevice9*) {
        int loaded = 0;
        std::error_code dir_ec;
        for (const auto& entry : std::filesystem::directory_iterator(kit_dir / "fonts", dir_ec)) {
            const auto ext = entry.path().extension().string();
            if (ext != ".ttf" && ext != ".otf") continue;
            ImFontConfig cfg;
            snprintf(cfg.Name, sizeof(cfg.Name), "kit %s", entry.path().filename().string().c_str());
            auto* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(entry.path().string().c_str(), 16.f, &cfg);
            fonts[entry.path().stem().string()] = font;
            loaded += font != nullptr;
        }
        for (int i = 0; i < FACES; i++) {
            const auto it = fonts.find(std::filesystem::path(face_files[i]).stem().string());
            faces[i] = it == fonts.end() ? nullptr : it->second;
        }
        Log::Log("OpenGW kit: %d fonts loaded of %u files\n", loaded, static_cast<uint32_t>(fonts.size()));
    });
}

void OpenGWKit::Initialize()
{
    ToolboxModule::Initialize();
    kit_dir = KitDir();
    std::error_code ec;
    if (kit_dir.empty() || !std::filesystem::is_directory(kit_dir, ec)) {
        Log::Log("OpenGW kit: no kit folder beside the DLL: nothing to play\n");
        kit_dir.clear();
        return;
    }
    feed_allow.clear();
    feed_listed = false;
    if (std::ifstream feed(kit_dir / "feed.txt"); feed) {
        feed_listed = true;
        std::string row;
        while (std::getline(feed, row)) {
            row = Trim(row);
            if (!row.empty() && row[0] != '#') feed_allow.push_back(row);
        }
        Log::Log("OpenGW kit: feed.txt: %zu of the engine's events are shown\n", feed_allow.size());
    }
    std::ifstream file(kit_dir / "reel.txt");
    std::string line;
    while (file && std::getline(file, line)) {
        Cue cue;
        if (ParseCue(line, cue)) reel.push_back(cue);
    }
    std::stable_sort(reel.begin(), reel.end(), [](const Cue& a, const Cue& b) { return a.at < b.at; });
    for (const auto& cue : reel) Preload(cue);
    Log::Log("OpenGW kit: %u cues in the reel, %u textures asked for\n", static_cast<uint32_t>(reel.size()), static_cast<uint32_t>(textures.size()));
    GW::Chat::CreateCommand(&command_entry, L"kit", OnKitCommand);
    GW::StoC::RegisterPacketCallback<GW::Packet::StoC::MessageCore>(&feed_entry, OnFeed);
    for (auto* feature : Features()) feature->Initialize();
}

void OpenGWKit::Terminate()
{
    ToolboxModule::Terminate();
    if (kit_dir.empty()) return;
    for (auto* feature : Features()) feature->Terminate();
    GW::Chat::DeleteCommand(&command_entry);
    GW::StoC::RemoveCallbacks(&feed_entry);
    if (set_texture_target) {
        GW::Hook::DisableHooks(set_texture_target);
        GW::Hook::RemoveHook(set_texture_target);
        set_texture_target = nullptr;
        set_texture_real = nullptr;
    }
    for (auto* t : dump_todo) {
        if (t) t->Release();
    }
    dump_todo.clear();
    for (auto& [name, tex] : textures) {
        if (tex && tex->tex) tex->tex->Release();
    }
    textures.clear();
    playing.clear();
    standing_state = {};
    map_was = false;
    last_map_id = GW::Constants::MapID::None;
    last_inst_type = GW::Constants::InstanceType::Loading;
    last_inst_time = 0;
}

bool OpenGWKit::WndProc(const UINT msg, const WPARAM wparam, const LPARAM lparam)
{
    if (kit_dir.empty()) return false;
    bool taken = false;
    for (auto* feature : Features()) taken = feature->WndProc(msg, wparam, lparam) || taken;
    return taken;
}

void OpenGWKit::Draw(IDirect3DDevice9* device)
{
    if (kit_dir.empty()) return;
    const auto& io = ImGui::GetIO();
    if (static bool fonts_asked = false; !fonts_asked && FontLoader::FontsLoaded()) {
        fonts_asked = true;
        LoadKitFonts();
    }
    if (!gmod_tried && device) LoadGmod(device);
    if (dump_on && !set_texture_target && device) {
        set_texture_target = (*reinterpret_cast<void***>(device))[65]; // IDirect3DDevice9::SetTexture
        GW::Hook::CreateHook(&set_texture_target, OnSetTexture, reinterpret_cast<void**>(&set_texture_real));
        GW::Hook::EnableHooks(set_texture_target);
        Log::Log("OpenGW kit: texture dump hooked\n");
    }
    DumpTextures();
    // Detect load/unload AND zone-to-zone transitions (including while minimized) BEFORE draining inbox or drawing features.
    const bool map_now = GW::Map::GetIsMapLoaded() && GW::Agents::GetControlledCharacterId() != 0;
    const auto cur_map_id = map_now ? GW::Map::GetMapID() : GW::Constants::MapID::None;
    const auto cur_inst_type = map_now ? GW::Map::GetInstanceType() : GW::Constants::InstanceType::Loading;
    const uint32_t cur_inst_time = map_now ? GW::Map::GetInstanceTime() : 0;
    const bool zone_changed = map_now && map_was && (cur_map_id != last_map_id || cur_inst_type != last_inst_type || cur_inst_time < last_inst_time);
    if (map_now != map_was || zone_changed) {
        map_was = map_now;
        hello_due = map_now;
        if (!map_now || zone_changed) {
            playing.clear(); // a load screen or zone switch: the last map's cards do not stay over it
            standing_state = {};
        }
    }
    last_map_id = cur_map_id;
    last_inst_type = cur_inst_type;
    last_inst_time = cur_inst_time;
    if (hello_due && OpenGWControls::Instance().RequestHello()) hello_due = false;
    clock_s += io.DeltaTime;
    {
        const std::lock_guard lock(inbox_mutex);
        for (auto& cue : inbox) {
            if (cue.kind == "s") {
                StandingState next;
                if (ParseStandingState(cue, next)) standing_state = std::move(next);
                continue;
            }
            if (cue.kind == "toast" && !cue.arg.count("y")) { // no place given (the engine's): the first free slot down the left edge
                std::vector<int> held;
                for (const auto& p : playing) {
                    if (p.cue.arg.count("slot")) held.push_back(static_cast<int>(ArgF(p.cue, "slot", 0.f)));
                }
                const int slot = FreeSlot(held);
                cue.arg["slot"] = std::to_string(slot);
                cue.arg["y"] = std::to_string(ToastY(slot));
            }
            Preload(cue);
            playing.push_back({cue, clock_s});
            Log::Log("OpenGW kit: cue %s%s%s\n", cue.kind.c_str(), cue.arg.count("title") ? ": " : "", Arg(cue, "title").c_str());
        }
        inbox.clear();
        if (replay) {
            replay = false;
            reel_next = 0;
            reel_clock = 0.0;
            Log::Log("OpenGW kit: the reel starts\n");
        }
    }
    const Frame screen{ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, io.DisplaySize.y / 1080.f};
    for (auto* feature : Features()) feature->Draw(screen, device);
    if (reel_clock >= 0.0) {
        reel_clock += io.DeltaTime;
        while (reel_next < reel.size() && reel[reel_next].at <= reel_clock) {
            const auto& cue = reel[reel_next++];
            playing.push_back({cue, clock_s});
            Log::Log("OpenGW kit: %.1f s, %s%s%s\n", cue.at, cue.kind.c_str(), cue.arg.count("title") ? ": " : "", Arg(cue, "title", Arg(cue, "file", Arg(cue, "dir").c_str()).c_str()).c_str());
        }
    }
    if (playing.empty()) return;
    const Frame frame{ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, io.DisplaySize.y / 1080.f};
    std::vector<Cue> spawn;
    const Frame under{ImGui::GetBackgroundDrawList(), frame.w, frame.h, frame.s}; // toasts go under every window (a dialog, a menu), over the game
    std::erase_if(playing, [&](const Playing& p) {
        const float t = static_cast<float>(clock_s - p.start);
        const auto& kind = p.cue.kind;
        const bool alive = kind == "wipe" ? DrawWipe(frame, p.cue, t)
                         : kind == "card" ? DrawCard(frame, p.cue, t)
                         : kind == "band" ? DrawBand(frame, p.cue, t)
                         : kind == "toast" ? DrawToast(under, p.cue, t)
                         : kind == "image" ? DrawImage(frame, p.cue, t)
                         : kind == "seq" ? DrawSeq(frame, p.cue, t)
                         : kind == "buttons" ? DrawButtons(frame, p.cue, t, spawn)
                         : false;
        if (!alive) Log::Log("OpenGW kit: %s ended after %.1f s\n", kind.c_str(), t);
        return !alive;
    });
    for (const auto& cue : spawn) playing.push_back({cue, clock_s});
}
