#include "stdafx.h"

#include <Color.h>

#include <Modules/Resources.h>
#include <Modules/ToolboxTheme.h>

#include "GWToolbox.h"
#include <ImGuiAddons.h>

constexpr auto IniFilename = L"Theme.ini"; // legacy, read-only fallback
constexpr auto ThemeJsonFilename = L"Theme.json";
// @Enhancement: Allow users to save different layouts by changing this variable in settings
constexpr auto WindowPositionsFilename = L"Layout.ini"; // legacy, read-only fallback
constexpr auto LayoutJsonFilename = L"Layout.json";
constexpr auto IniSection = "Theme";
// OpenGW: the default theme is drawn to look like the stock client's own windows ("level 3"). A Theme.json written before that
// (no ThemeVersion key, or a lower one) is kept beside itself as a backup and replaced by the new default once.
constexpr int ThemeVersionStockLook = 3;
constexpr auto ThemeBackupFilename = L"Theme.pre-stock-look.json";

namespace {
    const char* GetWindowSaveId(const char* name)
    {
        const char* triple = strstr(name, "###");
        if (triple) return triple + 3;
        const char* dbl = strstr(name, "##");
        if (dbl) return dbl + 2;
        return name;
    }

    ToolboxIni* LoadIni(ToolboxIni** out, const wchar_t* filename, bool reload_from_disk = false)
    {
        if (!*out) {
            *out = new ToolboxIni(false, false, false);
            reload_from_disk = true;
        }
        // Theme.ini / Layout.ini are read-only legacy fallbacks; they only exist in the old layout
        const auto path = Resources::GetLegacySettingFile(filename);
        if (!reload_from_disk && !GWToolbox::SettingsFolderChanged()) {
            return *out;
        }
        if (!exists(path)) {
            Log::LogW(L"File %s doesn't exist.", path.c_str());
            return *out;
        }
        const auto tmp = new ToolboxIni(false, false, false);
        ASSERT(tmp->LoadIfExists(path) == SI_OK);
        delete *out;
        *out = tmp;
        return *out;
    }

    template <typename T>
    bool ReadJsonFile(const std::filesystem::path& path, T& value)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return false;
        }
        const std::string buffer{std::istreambuf_iterator(file), {}};
        return !glz::read<glz::opts{.error_on_unknown_keys = false}>(value, buffer);
    }

    template <typename T>
    bool WriteJsonFile(const std::filesystem::path& path, const T& value)
    {
        std::string buffer;
        if (glz::write<glz::opts{.prettify = true}>(value, buffer)) {
            return false;
        }
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file) {
            return false;
        }
        file.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        return file.good();
    }

    ToolboxTheme::ThemeSettings ThemeFromStyle(const ImGuiStyle& style, const float font_scale)
    {
        ToolboxTheme::ThemeSettings theme;
        theme.ThemeVersion = ThemeVersionStockLook;
        theme.FontGlobalScale = font_scale;
        theme.GlobalAlpha = style.Alpha;
        theme.WindowPadding = {style.WindowPadding.x, style.WindowPadding.y};
        theme.WindowRounding = style.WindowRounding;
        theme.FramePadding = {style.FramePadding.x, style.FramePadding.y};
        theme.FrameRounding = style.FrameRounding;
        theme.ItemSpacing = {style.ItemSpacing.x, style.ItemSpacing.y};
        theme.ItemInnerSpacing = {style.ItemInnerSpacing.x, style.ItemInnerSpacing.y};
        theme.IndentSpacing = style.IndentSpacing;
        theme.ScrollbarSize = style.ScrollbarSize;
        theme.ScrollbarRounding = style.ScrollbarRounding;
        theme.GrabMinSize = style.GrabMinSize;
        theme.GrabRounding = style.GrabRounding;
        theme.WindowTitleAlign = {style.WindowTitleAlign.x, style.WindowTitleAlign.y};
        theme.ButtonTextAlign = {style.ButtonTextAlign.x, style.ButtonTextAlign.y};
        for (auto i = 0; i < ImGuiCol_COUNT; i++) {
            const Color color = ImColor(style.Colors[i]);
            theme.Colors[ImGui::GetStyleColorName(i)] = color;
        }
        return theme;
    }

    void ApplyThemeToStyle(const ToolboxTheme::ThemeSettings& theme, ImGuiStyle& style)
    {
        style.Alpha = theme.GlobalAlpha;
        style.WindowPadding = {theme.WindowPadding[0], theme.WindowPadding[1]};
        style.WindowRounding = theme.WindowRounding;
        style.FramePadding = {theme.FramePadding[0], theme.FramePadding[1]};
        style.FrameRounding = theme.FrameRounding;
        style.ItemSpacing = {theme.ItemSpacing[0], theme.ItemSpacing[1]};
        style.ItemInnerSpacing = {theme.ItemInnerSpacing[0], theme.ItemInnerSpacing[1]};
        style.IndentSpacing = theme.IndentSpacing;
        style.ScrollbarSize = theme.ScrollbarSize;
        style.ScrollbarRounding = theme.ScrollbarRounding;
        style.GrabMinSize = theme.GrabMinSize;
        style.GrabRounding = theme.GrabRounding;
        style.WindowTitleAlign = {theme.WindowTitleAlign[0], theme.WindowTitleAlign[1]};
        style.ButtonTextAlign = {theme.ButtonTextAlign[0], theme.ButtonTextAlign[1]};
        for (auto i = 0; i < ImGuiCol_COUNT; i++) {
            const auto found = theme.Colors.find(ImGui::GetStyleColorName(i));
            if (found != theme.Colors.end()) {
                style.Colors[i] = ImColor(found->second.value);
            }
        }
    }

    // ---- OpenGW: the stock-client look, the parts ImGui's style cannot express ----
    // One pass at the end of the frame over every window ImGui drew (no window's own code is touched, ImGui is not patched):
    //  1. Shade: fills ImGui drew flat in a style colour get a vertical gradient (title bar, the blue value fields and selected rows,
    //     buttons, tabs, slider grabs) and frame borders get the stock bevel (light above, dark below) around hollow buttons. Found by
    //     colour: a run of vertices in exactly a style colour. A widget drawn in a pushed colour is not matched and stays flat.
    //  2. Frame: each top-level window, popup and tooltip that drew a background gets the stock frame on its own draw list (so it
    //     stacks with the window): pale halo, black line, the light frame line, black line inside, a line under the title bar.
    enum Kind : uint8_t { K_Title, K_Blue, K_Row, K_Button, K_ButtonHot, K_ButtonDown, K_Tab, K_Grab, K_Border };
    struct Rule {
        ImU32 col;
        Kind kind;
    };
    struct Run {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        Kind kind = K_Border;
        bool set = false;
    };

    ImU32 Mix(const ImU32 c, const int target, const float t) // towards black (0) or white (255), alpha kept
    {
        const auto ch = [&](const int shift) {
            const int v = static_cast<int>(c >> shift) & 0xFF;
            return static_cast<ImU32>(std::clamp(static_cast<int>(v + (target - v) * t), 0, 255)) << shift;
        };
        return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (c & IM_COL32_A_MASK);
    }

    bool Near(const float a, const float b) { return fabsf(a - b) <= 2.5f; }

    void ShadeList(ImDrawList* dl, const Rule* rules, const int rule_count)
    {
        ImDrawVert* v = dl->VtxBuffer.Data;
        const int n = dl->VtxBuffer.Size;
        Run blue, button;
        for (int i = 0; i < n;) {
            const ImU32 c = v[i].col;
            const Rule* rule = nullptr;
            for (int r = 0; r < rule_count; r++) {
                if (rules[r].col == c) {
                    rule = &rules[r];
                    break;
                }
            }
            if (!rule) {
                i++;
                continue;
            }
            const ImU32 fringe = c & ~IM_COL32_A_MASK; // the anti-aliased edge: the same colour at alpha 0
            Run run;
            run.x0 = run.y0 = FLT_MAX;
            run.x1 = run.y1 = -FLT_MAX;
            int j = i;
            for (; j < n && (v[j].col == c || v[j].col == fringe); j++) {
                run.x0 = std::min(run.x0, v[j].pos.x);
                run.x1 = std::max(run.x1, v[j].pos.x);
                run.y0 = std::min(run.y0, v[j].pos.y);
                run.y1 = std::max(run.y1, v[j].pos.y);
            }
            run.kind = rule->kind;
            run.set = true;
            ImU32 top = c, bottom = c;
            switch (rule->kind) {
                case K_Title: top = Mix(c, 255, 0.11f), bottom = Mix(c, 0, 0.28f); break;
                case K_Blue:
                case K_Row: top = Mix(c, 255, 0.13f), bottom = Mix(c, 0, 0.42f), blue = run; break;
                case K_Button: top = Mix(c, 255, 0.10f), button = run; break;
                case K_ButtonHot: top = Mix(c, 255, 0.10f), button = run; break;
                case K_ButtonDown: top = Mix(c, 0, 0.30f), button = run; break;
                case K_Tab: top = Mix(c, 255, 0.22f), bottom = Mix(c, 0, 0.60f); break;
                case K_Grab: top = Mix(c, 255, 0.25f), bottom = Mix(c, 0, 0.35f); break;
                case K_Border:
                    if (blue.set && Near(run.x0, blue.x0) && Near(run.y0, blue.y0) && Near(run.y1, blue.y1)) {
                        if (blue.kind == K_Row) top = bottom = Mix(c, 0, 0.50f); // a header bar or selected row: a quiet outline
                        break; // the border of a blue value field: the light line as it is
                    }
                    if (button.set && Near(run.x0, button.x0) && Near(run.x1, button.x1) && Near(run.y0, button.y0) && Near(run.y1, button.y1)) {
                        if (button.kind == K_ButtonHot) top = bottom = Mix(c, 255, 0.47f);
                        else if (button.kind == K_ButtonDown) top = Mix(c, 0, 0.79f), bottom = Mix(c, 0, 0.45f);
                        else top = Mix(c, 0, 0.24f), bottom = Mix(c, 0, 0.79f);
                    }
                    else if (run.y1 - run.y0 < 48.f) {
                        top = Mix(c, 0, 0.24f), bottom = Mix(c, 0, 0.79f); // a hollow cell with no fill (a transparent button)
                    }
                    else {
                        top = bottom = Mix(c, 0, 0.45f); // a panel's outline
                    }
                    break;
            }
            if ((top != c || bottom != c) && run.y1 - run.y0 >= 2.f) {
                ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, i, j, {0.f, run.y0}, {0.f, run.y1}, top, bottom);
            }
            i = j;
        }
    }

    // Did ImGui draw this window's background this frame? (A widget with SetNextWindowBgAlpha(0) or a clear WindowBg did not.)
    bool DrewBackground(const ImGuiWindow* w)
    {
        if (w->Flags & ImGuiWindowFlags_NoBackground) return false;
        if (w->Collapsed) return !(w->Flags & ImGuiWindowFlags_NoTitleBar);
        if (w->DrawList->VtxBuffer.Size == 0) return false;
        const ImDrawVert& v = w->DrawList->VtxBuffer.Data[0]; // the background is the first thing Begin() draws
        const float y = w->Pos.y + w->TitleBarHeight;
        return (v.col >> IM_COL32_A_SHIFT) >= 0x40 && fabsf(v.pos.x - w->Pos.x) <= 2.f && v.pos.y >= y - 1.f && v.pos.y <= y + w->WindowRounding + 2.f;
    }

    void FrameWindow(const ImGuiWindow* w, const ImU32 line)
    {
        ImDrawList* dl = w->DrawList;
        const ImVec2 a = w->Pos, b = {w->Pos.x + w->Size.x, w->Pos.y + w->Size.y};
        const float r = w->WindowRounding;
        const auto ring = [&](const float out, const ImU32 col, const float thickness) {
            dl->AddRect({a.x - out, a.y - out}, {b.x + out, b.y + out}, col, std::max(r + out, 0.f), 0, thickness);
        };
        const float alpha = ImGui::GetStyle().Alpha;
        const auto A = [&](const float x) { return static_cast<int>(255.f * x * alpha); };
        dl->PushClipRectFullScreen();
        ring(6.f, IM_COL32(214, 206, 170, A(0.07f)), 2.f); // the pale halo, fading out
        ring(4.5f, IM_COL32(214, 206, 170, A(0.18f)), 2.f);
        ring(3.f, IM_COL32(214, 206, 170, A(0.36f)), 2.f);
        ring(2.f, IM_COL32(0, 0, 0, A(0.80f)), 1.f);
        ring(1.f, line, 2.f); // the frame line: the window's edge and one pixel outside it
        ring(-1.f, IM_COL32(0, 0, 0, A(0.75f)), 1.f);
        if (!(w->Flags & ImGuiWindowFlags_NoTitleBar)) {
            dl->AddLine({a.x + r, a.y + 2.5f}, {b.x - r, a.y + 2.5f}, IM_COL32(255, 255, 255, A(0.20f))); // the title bar's light top line
            if (!w->Collapsed) {
                const float y = a.y + w->TitleBarHeight - 0.5f;
                dl->AddLine({a.x + 2.f, y}, {b.x - 2.f, y}, IM_COL32(0, 0, 0, A(0.85f)));
                dl->AddLine({a.x + 2.f, y + 1.f}, {b.x - 2.f, y + 1.f}, (line & ~IM_COL32_A_MASK) | (static_cast<ImU32>(A(0.30f)) << IM_COL32_A_SHIFT));
            }
        }
        dl->PopClipRect();
    }
}

ToolboxTheme::ToolboxTheme()
{
    ini_style = DefaultTheme();
}

ImGuiStyle ToolboxTheme::DefaultTheme()
{
    // OpenGW: the stock client's own window look ("level 3"): olive-black body, light grey frame, dark grey title bar, hollow
    // buttons, the blue value fields. Values read off takes of the stock client (see DrawWindowChrome for what style cannot do).
    auto style = ImGuiStyle();
    style.WindowBorderSize = 0.f; // the frame line is DrawWindowChrome's: a style border would also outline the clear widgets
    style.WindowRounding = 7.0f;
    style.ChildRounding = 4.0f;
    style.PopupRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.FrameBorderSize = 1.0f;
    style.TabRounding = 7.0f;
    style.ScrollbarSize = 16.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabMinSize = 17.0f;
    style.GrabRounding = 2.0f;
    const auto rgb = [](const unsigned hex, const float a = 1.f) {
        return ImVec4(((hex >> 16) & 0xFF) / 255.f, ((hex >> 8) & 0xFF) / 255.f, (hex & 0xFF) / 255.f, a);
    };
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = rgb(0xeeeeee);
    c[ImGuiCol_TextDisabled] = rgb(0x9c9a8e);
    c[ImGuiCol_WindowBg] = rgb(0x1b180e, 0.90f);
    c[ImGuiCol_ChildBg] = rgb(0x000000, 0.f);
    c[ImGuiCol_PopupBg] = rgb(0x1b180e, 0.96f);
    c[ImGuiCol_Border] = rgb(0xa5a5a5);
    c[ImGuiCol_BorderShadow] = rgb(0x000000, 0.f);
    c[ImGuiCol_FrameBg] = rgb(0x233e65);
    c[ImGuiCol_FrameBgHovered] = rgb(0x2f5080);
    c[ImGuiCol_FrameBgActive] = rgb(0x1a2f4f);
    c[ImGuiCol_TitleBg] = rgb(0x464442, 0.96f);
    c[ImGuiCol_TitleBgActive] = rgb(0x4a4846, 0.98f);
    c[ImGuiCol_TitleBgCollapsed] = rgb(0x424040, 0.90f);
    c[ImGuiCol_MenuBarBg] = rgb(0x24211a);
    c[ImGuiCol_ScrollbarBg] = rgb(0x080701, 0.80f);
    c[ImGuiCol_ScrollbarGrab] = rgb(0x575f6a);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(0x7a828c);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(0x969da4);
    c[ImGuiCol_CheckMark] = rgb(0xf6f2e2);
    c[ImGuiCol_SliderGrab] = rgb(0x7385a0);
    c[ImGuiCol_SliderGrabActive] = rgb(0xa9b6c8);
    c[ImGuiCol_Button] = rgb(0x1f1c11, 0.60f);
    c[ImGuiCol_ButtonHovered] = rgb(0x4a4c4e, 0.58f);
    c[ImGuiCol_ButtonActive] = rgb(0x080806, 0.82f);
    c[ImGuiCol_Header] = rgb(0x213a5e, 0.80f);
    c[ImGuiCol_HeaderHovered] = rgb(0x2f5081);
    c[ImGuiCol_HeaderActive] = rgb(0x1b3050);
    c[ImGuiCol_Separator] = rgb(0x5d5545);
    c[ImGuiCol_SeparatorHovered] = rgb(0x8a8068);
    c[ImGuiCol_SeparatorActive] = rgb(0xb4b2ad);
    c[ImGuiCol_ResizeGrip] = rgb(0xb4b2ad, 0.22f);
    c[ImGuiCol_ResizeGripHovered] = rgb(0xb4b2ad, 0.60f);
    c[ImGuiCol_ResizeGripActive] = rgb(0xf0f0f0, 0.90f);
    c[ImGuiCol_Tab] = rgb(0x2a2c32);
    c[ImGuiCol_TabHovered] = rgb(0x5a5d68);
    c[ImGuiCol_TabSelected] = rgb(0x474a54);
    c[ImGuiCol_TabSelectedOverline] = rgb(0xf0f0f0);
    c[ImGuiCol_TabDimmed] = rgb(0x222327);
    c[ImGuiCol_TabDimmedSelected] = rgb(0x3a3c44);
    c[ImGuiCol_TabDimmedSelectedOverline] = rgb(0x959595);
    c[ImGuiCol_TableHeaderBg] = rgb(0x2b2a26);
    c[ImGuiCol_TableBorderStrong] = rgb(0x5d5545);
    c[ImGuiCol_TableBorderLight] = rgb(0x3a3528);
    c[ImGuiCol_TableRowBgAlt] = rgb(0xffffff, 0.03f);
    c[ImGuiCol_TextLink] = rgb(0x8fb4e8);
    c[ImGuiCol_TextSelectedBg] = rgb(0x3f5f8c, 0.80f);
    c[ImGuiCol_DragDropTarget] = rgb(0xffeebb);
    c[ImGuiCol_NavCursor] = rgb(0xcfcfca);
    c[ImGuiCol_ModalWindowDimBg] = rgb(0x000000, 0.50f);
    return style;
}

// See the note above ShadeList. Called once a frame after every Toolbox window is drawn, before ImGui::EndFrame().
void ToolboxTheme::DrawWindowChrome() const
{
    if (!stock_frames || !ImGui::GetCurrentContext()) {
        return;
    }
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    static constexpr std::pair<ImGuiCol, Kind> kinds[] = {
        {ImGuiCol_TitleBg, K_Title}, {ImGuiCol_TitleBgActive, K_Title}, {ImGuiCol_TitleBgCollapsed, K_Title},
        {ImGuiCol_FrameBg, K_Blue}, {ImGuiCol_FrameBgHovered, K_Blue}, {ImGuiCol_FrameBgActive, K_Blue},
        {ImGuiCol_Header, K_Row}, {ImGuiCol_HeaderHovered, K_Row}, {ImGuiCol_HeaderActive, K_Row},
        {ImGuiCol_Button, K_Button}, {ImGuiCol_ButtonHovered, K_ButtonHot}, {ImGuiCol_ButtonActive, K_ButtonDown},
        {ImGuiCol_Tab, K_Tab}, {ImGuiCol_TabHovered, K_Tab}, {ImGuiCol_TabSelected, K_Tab}, {ImGuiCol_TabDimmed, K_Tab}, {ImGuiCol_TabDimmedSelected, K_Tab},
        {ImGuiCol_SliderGrab, K_Grab}, {ImGuiCol_SliderGrabActive, K_Grab},
        {ImGuiCol_Border, K_Border},
    };
    Rule rules[std::size(kinds)];
    int rule_count = 0;
    const ImU32 body = ImGui::GetColorU32(ImGuiCol_WindowBg), popup = ImGui::GetColorU32(ImGuiCol_PopupBg);
    for (const auto& [idx, kind] : kinds) {
        const ImU32 col = ImGui::GetColorU32(idx);
        bool taken = (col & IM_COL32_A_MASK) == 0 || col == body || col == popup; // never shade a window's own ground
        for (int r = 0; r < rule_count && !taken; r++) {
            taken = rules[r].col == col;
        }
        if (!taken) {
            rules[rule_count++] = {col, kind};
        }
    }
    const ImU32 line = Mix(ImGui::GetColorU32(ImGuiCol_Border), 255, 0.17f); // #a5a5a5 -> the frame's #b4b2ad
    for (const ImGuiWindow* w : g.Windows) {
        if (!w || !w->Active || w->Hidden || (w->Flags & ImGuiWindowFlags_NoBackground)) {
            continue; // NoBackground: the kit's own drawn pieces, not Toolbox windows
        }
        ShadeList(w->DrawList, rules, rule_count);
        const bool top_level = !(w->Flags & ImGuiWindowFlags_ChildWindow) || (w->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_ChildMenu));
        if (top_level && DrewBackground(w)) {
            FrameWindow(w, line);
        }
    }
}

void ToolboxTheme::Terminate()
{
    ToolboxUIElement::Terminate();
    delete layout_ini;
    delete theme_ini;
    layout_ini = theme_ini = nullptr;
}

// Theme values live in Theme.json (a separate, shareable file), not in the SettingsDoc
void ToolboxTheme::LoadSettings(SettingsDoc& doc, ToolboxIni* legacy)
{
    ToolboxUIElement::LoadSettings(doc, legacy);

    const auto json_path = Resources::GetSettingFile(ThemeJsonFilename);
    if (std::filesystem::exists(json_path)) {
        // Seed from the current style so keys missing from the file keep their values
        auto theme = ThemeFromStyle(ini_style, font_scale_main);
        theme.ThemeVersion = 0; // a file from before the stock look has no such key
        if (ReadJsonFile(json_path, theme)) {
            font_scale_main = theme.FontGlobalScale;
            if (theme.ThemeVersion < ThemeVersionStockLook) {
                // Written by a build whose default was the old flat look (every save writes the whole theme, so the file cannot
                // tell a chosen colour from an old default): keep it as a backup, start from the stock look, keep scale and alpha.
                std::error_code ec;
                const auto backup = Resources::GetSettingFile(ThemeBackupFilename);
                if (!std::filesystem::exists(backup, ec)) {
                    std::filesystem::copy_file(json_path, backup, ec);
                }
                Log::Log("OpenGW theme: Theme.json is from before the stock-client look (version %d); kept as Theme.pre-stock-look.json, default applied\n", theme.ThemeVersion);
                ini_style = DefaultTheme();
                stock_frames = true;
                ini_style.Alpha = theme.GlobalAlpha;
            }
            else {
                ApplyThemeToStyle(theme, ini_style);
                stock_frames = theme.StockClientFrames;
            }
            ini_style.Alpha = std::min(std::max(ini_style.Alpha, 0.2f), 1.0f); // clamp to [0.2, 1.0]
            layout_dirty = true;
            return;
        }
    }

    ini_style = DefaultTheme();
    const auto inifile = GetThemeIni();
    if (!inifile) {
        return;
    }
    // OpenGW: a legacy Theme.ini predates the stock look as well: only its scale and alpha are taken.
    font_scale_main = static_cast<float>(inifile->GetDoubleValue(IniSection, "FontGlobalScale", font_scale_main));
    ini_style.Alpha = static_cast<float>(inifile->GetDoubleValue(IniSection, "GlobalAlpha", ini_style.Alpha));
    ini_style.Alpha = std::min(std::max(ini_style.Alpha, 0.2f), 1.0f); // clamp to [0.2, 1.0]

    layout_dirty = true;
}

void ToolboxTheme::SaveUILayout()
{
    if (!ImGui::GetCurrentContext() || !imgui_style_loaded) {
        return;
    }

    // Flags that mark windows not worth persisting (child widgets, popups, tooltips, etc.)
    constexpr ImGuiWindowFlags skip_flags =
        ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Popup |
        ImGuiWindowFlags_Modal | ImGuiWindowFlags_Tooltip |
        ImGuiWindowFlags_NoSavedSettings;

    ImVector<ImGuiWindow*>& windows = ImGui::GetCurrentContext()->Windows;
    for (const ImGuiWindow* window : windows) {
        if (!window)
            continue;
        if (window->Flags & skip_flags)
            continue;

        // Use only the stable ID (part after ### or ##) so renaming a window doesn't
        // orphan old entries. E.g. "My Build###teambuild_1" → key "teambuild_1".
        const char* save_id = GetWindowSaveId(window->Name);

        layout[save_id] = {
            .pos = {window->Pos.x, window->Pos.y},
            .size = {window->SizeFull.x, window->SizeFull.y},
            .collapsed = window->Collapsed
        };
    }
    ASSERT(WriteJsonFile(Resources::GetSettingFile(LayoutJsonFilename), layout));
}

ToolboxIni* ToolboxTheme::GetLayoutIni(const bool reload)
{
    return LoadIni(&layout_ini, WindowPositionsFilename, reload);
}

ToolboxIni* ToolboxTheme::GetThemeIni(const bool reload)
{
    return LoadIni(&theme_ini, IniFilename, reload);
}

void ToolboxTheme::LoadUILayout()
{
    if (!ImGui::GetCurrentContext()) {
        return;
    }
    ImGui::GetStyle() = ini_style;
    ImGui::GetStyle().FontScaleMain = font_scale_main;

    layout.clear();
    const auto json_path = Resources::GetSettingFile(LayoutJsonFilename);
    const bool json_loaded = std::filesystem::exists(json_path) && ReadJsonFile(json_path, layout);
    if (json_loaded) {
        // Repair entries an earlier fallback keyed by full window name; stable-id entries are newer and win
        std::map<std::string, WindowLayout> normalized;
        for (const auto& [name, entry] : layout) {
            if (GetWindowSaveId(name.c_str()) == name) {
                normalized[name] = entry;
            }
        }
        for (const auto& [name, entry] : layout) {
            const std::string save_id = GetWindowSaveId(name.c_str());
            if (save_id != name && !save_id.empty()) {
                normalized.try_emplace(save_id, entry);
            }
        }
        layout = std::move(normalized);
    }
    if (!json_loaded) {
        // Legacy fallback: convert Layout.ini's _<save_id>_X/_Y/_W/_H/_Collapsed keys.
        // save_id is the stable identifier (part after ### or ## in the window name, or the full name).
        const auto ini = GetLayoutIni();
        const auto window_ini_section = "Windows";

        TNamesDepend keys;
        ini->GetAllKeys(window_ini_section, keys);

        for (const auto& key : keys) {
            const char* k = key.pItem;
            if (k[0] != '_') continue;

            // Only process _X keys to avoid visiting each window 5 times.
            const size_t klen = strlen(k);
            if (klen < 3 || k[klen - 2] != '_' || k[klen - 1] != 'X') continue;

            // Extract window name: strip leading _ and trailing _X
            const std::string window_name(k + 1, klen - 3);
            if (window_name.empty()) continue;

            // Old versions keyed entries by full window name (e.g. "My Build###teambuild_1");
            // normalise to the stable save id so lookups and re-saves use the same key.
            const std::string save_id = GetWindowSaveId(window_name.c_str());
            if (save_id.empty()) continue;

            WindowLayout entry;
            char key_buf[128];
            snprintf(key_buf, sizeof(key_buf), "_%s_X", window_name.c_str());
            entry.pos[0] = static_cast<float>(ini->GetDoubleValue(window_ini_section, key_buf, 0.0f));
            snprintf(key_buf, sizeof(key_buf), "_%s_Y", window_name.c_str());
            entry.pos[1] = static_cast<float>(ini->GetDoubleValue(window_ini_section, key_buf, 0.0f));
            snprintf(key_buf, sizeof(key_buf), "_%s_W", window_name.c_str());
            entry.size[0] = static_cast<float>(ini->GetDoubleValue(window_ini_section, key_buf, 0.0f));
            snprintf(key_buf, sizeof(key_buf), "_%s_H", window_name.c_str());
            entry.size[1] = static_cast<float>(ini->GetDoubleValue(window_ini_section, key_buf, 0.0f));
            snprintf(key_buf, sizeof(key_buf), "_%s_Collapsed", window_name.c_str());
            entry.collapsed = ini->GetBoolValue(window_ini_section, key_buf, false);

            layout[save_id] = entry;
        }
    }

    // First, handle existing windows
    ImVector<ImGuiWindow*>& windows = ImGui::GetCurrentContext()->Windows;
    for (ImGuiWindow* window : windows) {
        if (!window) {
            continue;
        }
        ApplyWindowSettings(window);
    }

    // Second, pre-populate ImGui's internal settings for windows not yet open.
    for (const auto& [save_id, entry] : layout) {
        // Check if a window with this stable ID already exists (handled above).
        bool exists = false;
        for (ImGuiWindow* window : windows) {
            if (window && strcmp(GetWindowSaveId(window->Name), save_id.c_str()) == 0) {
                exists = true;
                break;
            }
        }
        if (exists) {
            continue;
        }

        const ImGuiID window_id = ImHashStr(save_id.c_str());
        ImGuiWindowSettings* settings = ImGui::FindWindowSettingsByID(window_id);
        if (!settings) {
            settings = ImGui::CreateNewWindowSettings(save_id.c_str());
        }
        if (settings) {
            settings->Pos.x = static_cast<short>(entry.pos[0]);
            settings->Pos.y = static_cast<short>(entry.pos[1]);
            settings->Size.x = static_cast<short>(entry.size[0]);
            settings->Size.y = static_cast<short>(entry.size[1]);
            settings->Collapsed = entry.collapsed;
            settings->WantApply = true;
        }
    }

    layout_dirty = false;
    imgui_style_loaded = true;
}

void ToolboxTheme::ApplyWindowSettings(ImGuiWindow* window) const
{
    const auto found = layout.find(GetWindowSaveId(window->Name));
    if (found == layout.end()) {
        return;
    }
    const WindowLayout& entry = found->second;
    ImGui::SetWindowPos(window, {entry.pos[0], entry.pos[1]});
    ImGui::SetWindowSize(window, {entry.size[0], entry.size[1]});
    ImGui::SetWindowCollapsed(window, entry.collapsed);
}

void ToolboxTheme::SaveSettings(SettingsDoc& doc)
{
    ToolboxUIElement::SaveSettings(doc);

    if (!ImGui::GetCurrentContext() || !imgui_style_loaded) {
        return; // Imgui not initialised, can happen if destructing before first draw
    }

    const ImGuiStyle& style = ImGui::GetStyle();
    auto theme = ThemeFromStyle(style, ImGui::FontScale());
    theme.StockClientFrames = stock_frames;
    ASSERT(WriteJsonFile(Resources::GetSettingFile(ThemeJsonFilename), theme));

    SaveUILayout();
}

void ToolboxTheme::Draw(IDirect3DDevice9*)
{
    if (layout_dirty) {
        LoadUILayout();
    }
}

void ToolboxTheme::DrawSettingsInternal()
{
    ImGuiStyle& style = ImGui::GetStyle();
    if (ImGui::SmallButton("Restore Default")) {
        style = DefaultTheme();
        stock_frames = true;
    }
    ImGui::Checkbox("Stock-client window frames and shading", &stock_frames);
    ImGui::ShowHelp("Draws the stock client's window frame (halo, frame line), the title bar and field gradients and the button bevel.\nOff: plain ImGui drawing in the colours below.");
    ImGui::Text("Note: window position/size is stored in 'Layout.json' in settings folder. You can share the file or parts of it with other people.");
    ImGui::Text("Note: theme is stored in 'Theme.json' in settings folder. You can share the file or parts of it with other people.");
    ImGui::DragFloat("Global Alpha", &style.Alpha, 0.005f, 0.20f, 1.0f, "%.2f");
    style.Alpha = std::clamp(style.Alpha, 0.2f, 1.f);
    ImGui::DragFloat("Global Font Scale", &ImGui::GetStyle().FontScaleMain, 0.005f, 0.3f, 2.0f, "%.2f");
    ImGui::Text("Sizes");
    ImGui::SliderFloat2("Window Padding", reinterpret_cast<float*>(&style.WindowPadding), 0.0f, 20.0f, "%.0f");
    ImGui::SliderFloat("Window Rounding", &style.WindowRounding, 0.0f, 16.0f, "%.0f");
    ImGui::SliderFloat2("Frame Padding", reinterpret_cast<float*>(&style.FramePadding), 0.0f, 20.0f, "%.0f");
    ImGui::SliderFloat("Frame Rounding", &style.FrameRounding, 0.0f, 16.0f, "%.0f");
    ImGui::SliderFloat2("Item Spacing", reinterpret_cast<float*>(&style.ItemSpacing), 0.0f, 20.0f, "%.0f");
    ImGui::SliderFloat2("Item InnerSpacing", reinterpret_cast<float*>(&style.ItemInnerSpacing), 0.0f, 20.0f, "%.0f");
    ImGui::SliderFloat("Indent Spacing", &style.IndentSpacing, 0.0f, 30.0f, "%.0f");
    ImGui::SliderFloat("Scrollbar Size", &style.ScrollbarSize, 1.0f, 20.0f, "%.0f");
    ImGui::SliderFloat("Scrollbar Rounding", &style.ScrollbarRounding, 0.0f, 16.0f, "%.0f");
    ImGui::SliderFloat("Grab MinSize", &style.GrabMinSize, 1.0f, 20.0f, "%.0f");
    ImGui::SliderFloat("Grab Rounding", &style.GrabRounding, 0.0f, 16.0f, "%.0f");
    ImGui::Text("Alignment");
    ImGui::SliderFloat2("Window Title Align", reinterpret_cast<float*>(&style.WindowTitleAlign), 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat2("Button Text Align", reinterpret_cast<float*>(&style.ButtonTextAlign), 0.0f, 1.0f, "%.2f");
    ImGui::Text("Colors");
    for (auto i = 0; i < ImGuiCol_COUNT; i++) {
        const char* name = ImGui::GetStyleColorName(i);
        ImGui::PushID(i);
        ImGui::ColorEdit4(name, reinterpret_cast<float*>(&style.Colors[i]));
        const Color cur = ImColor(style.Colors[i]);
        if (cur != ImColor(ini_style.Colors[i])) {
            ImGui::SameLine();
            if (ImGui::Button("Revert")) {
                style.Colors[i] = ini_style.Colors[i];
            }
        }
        ImGui::PopID();
    }
}
