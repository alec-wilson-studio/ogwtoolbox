#include "stdafx.h"

#include <GWCA/Constants/Constants.h>
#include <GWCA/Context/CharContext.h>
#include <GWCA/GameEntities/Agent.h>
#include <GWCA/GameEntities/Hero.h>
#include <GWCA/GameEntities/Party.h>
#include <GWCA/GameEntities/Player.h>
#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/PartyMgr.h>
#include <GWCA/Managers/PlayerMgr.h>
#include <GWCA/Managers/UIMgr.h>

#include <Color.h>
#include <Logger.h>
#include <Utils/SettingsDoc.h>
#include <Utils/SettingsRegistry.h>

#include "Controls.h"
#include "KitDraw.h"
#include "OpenGWControls.h"
#include "OpenGWGuard.h"
#include "OpenGWPartyBar.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {
    constexpr uintptr_t PREFERRED_BASE = 0x00400000;
    constexpr uintptr_t GMDOLL_PROC_VA = 0x004ec010;        // GmDoll UIInteractionCallback
    constexpr uintptr_t FACE_TILE_VA = 0x005355a0;          // the Inventory window's party face tile (it owns a GmDoll child)
    constexpr uintptr_t WINDOW_LAYER_VA = 0x004e0390;       // the frame the client's windows are children of
    constexpr uint32_t  FACE_PANEL_FLAGS = 0x2000;          // as the hero command panel makes its portrait
    constexpr uint32_t  FACE_MSG_SETUP = 0x68, FACE_MSG_AGENT = 0x64, FACE_MSG_FRAMING = 0x6a;
    constexpr uint32_t  GMDOLL_CHILD_BASE = 0x7E00;


    uintptr_t Rebased(const uintptr_t va)
    {
        return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + (va - PREFERRED_BASE);
    }

    bool StartsWith(const uintptr_t va, const std::initializer_list<uint8_t> bytes)
    {
        return std::equal(bytes.begin(), bytes.end(), reinterpret_cast<const uint8_t*>(Rebased(va)));
    }

    bool KnownDollBuild()
    {
        // Verified prologues in Gw.exe build 39112
        return StartsWith(GMDOLL_PROC_VA, {0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x83, 0xec, 0x20}) && StartsWith(FACE_TILE_VA, {0xe9, 0x0b, 0x00, 0x00, 0x00}) &&
               StartsWith(WINDOW_LAYER_VA, {0x55, 0x8b, 0xec});
    }

    struct PartyEntry {
        uint32_t agent_id = 0;
        uint32_t hero_id = 0; // GW::Constants::HeroID for heroes, 0 for player / henchman
        uint32_t hero_index = 0;
        bool is_home_player = false;
        bool is_hero = false;
        bool is_henchman = false;
        uint8_t primary = 0;
        uint8_t secondary = 0;
        uint8_t level = 1;
        float hp = 1.f;
        float energy = 1.f;
        bool has_energy = false;
        bool dead = false;
        bool casting = false;
        bool poisoned = false;
        bool deep_wounded = false;
        bool hexed = false;
        bool enchanted = false;
        std::wstring name_w;
        std::string name_a;
    };

    std::string ToAscii(const std::wstring& w)
    {
        std::string out;
        out.reserve(w.size());
        for (const wchar_t c : w) {
            if (c >= 32 && c < 127) {
                out.push_back(static_cast<char>(c));
            }
        }
        return out;
    }

    std::wstring SlotLabel(const size_t slot)
    {
        return L"OpenGWPortrait" + std::to_wstring(slot);
    }
}

void OpenGWPartyBar::Initialize()
{
    ToolboxWindow::Initialize();
    visible = true;
    show_titlebar = false;
    show_closebutton = false;
    auto_size = true;
    has_titlebar = true;
    has_closebutton = true;
    doll_build_ok = KnownDollBuild();
    Log::Log("OpenGW party bar: native GmDoll portraits %s\n", doll_build_ok ? "active (0x004ec010)" : "unavailable (build mismatch)");
    SettingsRegistry::Register(this, settings);
}

void OpenGWPartyBar::Terminate()
{
    DestroyAllDolls();
    name_cache.clear();
    ToolboxWindow::Terminate();
}

void OpenGWPartyBar::LoadSettings(SettingsDoc& doc, ToolboxIni* legacy)
{
    ToolboxWindow::LoadSettings(doc, legacy);
    doc.GetStruct(Name(), settings);
}

void OpenGWPartyBar::SaveSettings(SettingsDoc& doc)
{
    ToolboxWindow::SaveSettings(doc);
    doc.SetStruct(Name(), settings);
}

void OpenGWPartyBar::DrawSettingsInternal()
{
    ToolboxWindow::DrawSettingsInternal();
    ImGui::Checkbox("Horizontal layout", &settings.horizontal);
    ImGui::SliderFloat("Portrait size", &settings.portrait_size, 52.f, 128.f, "%.0f px");
    ImGui::Checkbox("Show energy bar", &settings.show_energy_bar);
    ImGui::Checkbox("Show names", &settings.show_names);
}

void OpenGWPartyBar::SyncDollSlot(const size_t slot, const uint32_t agent_id, const uint32_t hero_id, const float x0, const float y0, const float x1, const float y1)
{
    if (!doll_build_ok || slot >= MAX_SLOTS || !agent_id) {
        return;
    }
    auto& ds = doll_slots[slot];
    const bool rect_changed = !ds.active ||
                              std::fabs(ds.last_x0 - x0) > 0.5f ||
                              std::fabs(ds.last_y0 - y0) > 0.5f ||
                              std::fabs(ds.last_x1 - x1) > 0.5f ||
                              std::fabs(ds.last_y1 - y1) > 0.5f;
    const bool identity_changed = (ds.bound_agent != agent_id) || (ds.bound_hero_id != hero_id);

    const bool frame_missing = (ds.frame_id == 0) || (GW::UI::GetFrameById(ds.frame_id) == nullptr);
    if (!rect_changed && !identity_changed && !frame_missing) {
        return;
    }

    ds.active = true;
    ds.bound_agent = agent_id;
    ds.bound_hero_id = hero_id;
    ds.last_x0 = x0;
    ds.last_y0 = y0;
    ds.last_x1 = x1;
    ds.last_y1 = y1;

    GW::GameThread::Enqueue([this, slot, agent_id, hero_id, x0, y0, x1, y1, identity_changed] {
        if (!GW::Map::GetIsMapLoaded() || GW::Map::GetInstanceType() == GW::Constants::InstanceType::Loading) {
            return;
        }
        auto* root = GW::UI::GetRootFrame();
        if (!root) {
            return;
        }
        // The busts are the client's own face tiles: the control its Inventory window makes one of per party member (0x5355a0, which
        // makes and feeds its own doll). It takes no parameter: it reads the member from its child offset, 0x01000000 | agent id.
        // Made under the layer the client's windows live in (root > 0 > 2 > 6 on this build), as the Inventory's are; the root if that
        // chain is not there.
        GW::UI::Frame* layer = root;
        for (uint32_t id = 2; id < 64; id++) { // the window layer is the low frame whose routine is 0x004e0390 (frame 9 on this build)
            auto* f = GW::UI::GetFrameById(id);
            if (f && f->IsCreated() && f->frame_callbacks.size() && reinterpret_cast<uintptr_t>(f->frame_callbacks[0].callback) == Rebased(WINDOW_LAYER_VA)) {
                layer = f;
                break;
            }
        }
        // The bust is the portrait the client's hero command panel shows (author, 3 Dec: "thats the portrait I want in the sidebar"),
        // made the way that panel makes it (recorded on build 39112, takes port13 and port14): the face control 0x5355a0 with flags
        // 0x2000, which owns its doll; then three messages to it: 0x68 (a set-up block whose third word is 0xe), 0x64 with the party
        // member's AGENT id, 0x6a {3, 1} (the bust framing). It reads the member's body from the live agent, so it works for every
        // member, the player too. The hero-record route (0x5f/0x60) cannot: this engine's heroes have no client hero record.
        const std::wstring label = SlotLabel(slot);
        auto* frame = GW::UI::GetFrameByLabel(label.c_str());
        bool created = false;
        if (!frame) {
            const uint32_t fid = GW::UI::CreateUIComponent(
                layer->frame_id,
                FACE_PANEL_FLAGS,
                GMDOLL_CHILD_BASE + static_cast<uint32_t>(slot),
                reinterpret_cast<GW::UI::UIInteractionCallback>(Rebased(FACE_TILE_VA)),
                nullptr,
                label.c_str());
            frame = fid ? GW::UI::GetFrameById(fid) : nullptr;
            if (!frame) {
                Log::Log("OpenGW party bar: bust %zu: no portrait control made under frame %u\n", slot, layer->frame_id);
                return;
            }
            doll_slots[slot].frame_id = fid;
            created = true;
        }
        else {
            doll_slots[slot].frame_id = frame->frame_id;
        }
        if (created || identity_changed) {
            uint32_t setup[16] = {0u, 0u, 0xeu};
            GW::UI::SendFrameUIMessage(frame, static_cast<GW::UI::UIMessage>(FACE_MSG_SETUP), setup);
            GW::UI::SendFrameUIMessage(frame, static_cast<GW::UI::UIMessage>(FACE_MSG_AGENT), reinterpret_cast<void*>(static_cast<uintptr_t>(agent_id)));
            uint32_t framing[16] = {3u, 1u};
            GW::UI::SendFrameUIMessage(frame, static_cast<GW::UI::UIMessage>(FACE_MSG_FRAMING), framing);
            Log::Log("OpenGW party bar: bust %zu: portrait control %u shows agent %u (hero %u), under frame %u\n", slot, frame->frame_id, agent_id, hero_id, layer->frame_id);
        }

        // ImGui's pixels (y down, from the top-left) to the root frame's space. On the real client the root's own left/bottom/right/top are
        // all 0 and its space is its screen rectangle, y up (screen_bottom 0, screen_top the height): a child's rect is given in that.
        const auto& rp = root->position;
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const float uw = rp.screen_right - rp.screen_left;
        const float uh = rp.screen_top - rp.screen_bottom;
        if (ds.x > 1.f && ds.y > 1.f && uw > 1.f && uh > 1.f) {
            float rect[4] = {
                rp.screen_left   + (x0 / ds.x) * uw,
                rp.screen_bottom + (1.f - y1 / ds.y) * uh,
                rp.screen_left   + (x1 / ds.x) * uw,
                rp.screen_bottom + (1.f - y0 / ds.y) * uh,
            };
            GW::UI::SetFramePosition(
                frame,
                GW::UI::FrameLayoutMode_StretchWidth | GW::UI::FrameLayoutMode_StretchHeight,
                rect);
            GW::UI::TriggerFrameRedraw(frame);
        }
    });
}

void OpenGWPartyBar::DestroyDollSlot(const size_t slot)
{
    if (slot >= MAX_SLOTS) {
        return;
    }
    auto& ds = doll_slots[slot];
    if (!ds.active && ds.frame_id == 0) {
        return;
    }
    ds.active = false;
    ds.bound_agent = 0;
    ds.frame_id = 0;
    ds.last_x0 = ds.last_y0 = ds.last_x1 = ds.last_y1 = -1.f;
    GW::GameThread::Enqueue([slot] {
        const std::wstring label = SlotLabel(slot);
        if (auto* frame = GW::UI::GetFrameByLabel(label.c_str())) {
            GW::UI::DestroyUIComponent(frame);
        }
    });
}

void OpenGWPartyBar::DestroyAllDolls()
{
    for (size_t i = 0; i < MAX_SLOTS; ++i) {
        DestroyDollSlot(i);
    }
}

std::wstring OpenGWPartyBar::GetMemberNameW(const uint32_t agent_id, const bool is_home_player)
{
    if (!agent_id) {
        return {};
    }
    if (is_home_player) {
        if (const auto* c = GW::GetCharContext(); c && c->player_name[0]) {
            return c->player_name;
        }
    }
    auto& entry = name_cache[agent_id];
    entry.last_seen_frame = frame_counter;
    if (!entry.enc_name) {
        entry.enc_name = std::make_unique<GuiUtils::EncString>(nullptr, false);
    }
    std::wstring clean;
    const wchar_t* enc = GW::Agents::GetAgentEncName(agent_id);
    if (enc && enc[0]) {
        entry.enc_name->reset(enc);
        const auto& dec = entry.enc_name->wstring();
        if (!dec.empty()) {
            clean = OpenGWControlsLogic::CleanName(dec);
        }
    }
    return clean;
}

void OpenGWPartyBar::Draw(IDirect3DDevice9*)
{
    if (!visible || !OpenGWGuard::IsOn() || !GW::Map::GetIsMapLoaded() ||
        GW::Map::GetInstanceType() == GW::Constants::InstanceType::Loading) {
        DestroyAllDolls();
        return;
    }

    ++frame_counter;
    auto& controls = OpenGWControls::Instance();
    const uint32_t home_agent = controls.HomeAgentId();
    const uint32_t controlled_agent = GW::Agents::GetControlledCharacterId();
    const uint32_t driven_agent = controls.DrivenAgentId();
    const uint32_t active_agent = driven_agent ? driven_agent : (controlled_agent ? controlled_agent : home_agent);

    std::vector<PartyEntry> members;
    auto push_agent = [&](const uint32_t aid, const uint32_t hid, const bool is_home, const bool is_hero, const bool is_hench, const uint32_t hidx, const uint8_t fallback_prof, const uint8_t fallback_lvl) {
        if (!aid || members.size() >= MAX_SLOTS) return;
        for (const auto& m : members) {
            if (m.agent_id == aid) return;
        }
        PartyEntry e;
        e.agent_id = aid;
        e.hero_id = hid;
        e.hero_index = hidx;
        e.is_home_player = is_home;
        e.is_hero = is_hero;
        e.is_henchman = is_hench;
        e.primary = fallback_prof;
        e.level = fallback_lvl;
        if (const auto* a = GW::Agents::GetAgentByID(aid)) {
            if (const auto* lv = a->GetAsAgentLiving()) {
                const uint8_t p_byte = static_cast<uint8_t>(lv->primary);
                e.primary = p_byte ? p_byte : fallback_prof;
                e.secondary = static_cast<uint8_t>(lv->secondary);
                e.level = lv->level ? lv->level : fallback_lvl;
                e.hp = std::clamp(lv->hp, 0.f, 1.f);
                e.dead = lv->GetIsDead() || e.hp <= 0.f;
                e.casting = lv->GetIsCasting();
                e.poisoned = lv->GetIsPoisoned();
                e.deep_wounded = lv->GetIsDeepWounded();
                e.hexed = lv->GetIsHexed();
                e.enchanted = lv->GetIsEnchanted();
                if (lv->max_energy > 0) {
                    e.energy = std::clamp(lv->energy, 0.f, 1.f);
                    e.has_energy = true;
                }
            }
        }
        e.name_w = GetMemberNameW(aid, is_home);
        e.name_a = ToAscii(e.name_w);
        if (e.name_a.empty()) {
            e.name_a = is_home ? "Player" : (is_hero ? ("Hero " + std::to_string(hidx)) : "Ally");
        }
        members.push_back(std::move(e));
    };

    if (home_agent) {
        push_agent(home_agent, 0, true, false, false, 0, 0, 1);
    }
    if (const auto* party = GW::PartyMgr::GetPartyInfo(0)) {
        for (size_t i = 0; i < party->heroes.size(); ++i) {
            const auto& h = party->heroes[i];
            uint8_t prof = 0;
            if (const auto* hi = GW::PartyMgr::GetHeroInfo(h.hero_id)) {
                prof = static_cast<uint8_t>(hi->primary);
            }
            push_agent(h.agent_id, static_cast<uint32_t>(h.hero_id), false, true, false, static_cast<uint32_t>(i + 1), prof, static_cast<uint8_t>(h.level));
        }
        for (const auto& hn : party->henchmen) {
            push_agent(hn.agent_id, 0, false, false, true, 0, static_cast<uint8_t>(hn.profession), static_cast<uint8_t>(hn.level));
        }
    }

    if (members.empty()) {
        DestroyAllDolls();
        return;
    }

    // Tear down any unused doll slots if party shrank
    for (size_t s = members.size(); s < MAX_SLOTS; ++s) {
        DestroyDollSlot(s);
    }

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(24.f, std::max(24.f, io.DisplaySize.y - 160.f)), ImGuiCond_FirstUseEver);

    // Transparent WindowBg so native GmDoll 3D portraits rendered beneath ImGui shine right through the cutout!
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(7.f, 7.f));

    const ImGuiWindowFlags flags = GetWinFlags(ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollbar);
    if (ImGui::Begin(Name(), GetVisiblePtr(), flags)) {
        auto* dl = ImGui::GetWindowDrawList();
        const float psize = std::clamp(settings.portrait_size, 52.f, 128.f);
        const float hp_h = 9.f;
        const float en_h = settings.show_energy_bar ? 6.f : 0.f;
        const float name_h = settings.show_names ? 18.f : 0.f;
        const float card_w = psize + 8.f;
        const float card_h = psize + 10.f + hp_h + (en_h > 0.f ? en_h + 2.f : 0.f) + name_h;

        // Level 3 (the stock client's look, author 2 Dec): hollow cells, a silver line, the client's bars and inks. Shapes only: what is
        // clicked and what it sends are as before. Text is the kit's sans with the client's 1 px shadow.
        namespace L3 = OpenGWKitDraw::L3;
        using OpenGWKitDraw::Col;
        ImFont* sans = L3::Sans() ? L3::Sans() : ImGui::GetFont();
        const auto text_w = [&](const float size, const char* t) { return sans->CalcTextSizeA(size, FLT_MAX, 0.f, t).x; };
        const auto text = [&](const ImVec2 at, const float size, const uint32_t rgb, const char* t) {
            dl->AddText(sans, size, ImVec2(std::round(at.x), std::round(at.y) + 1.f), Col(0x000000, 0.9f), t);
            dl->AddText(sans, size, ImVec2(std::round(at.x), std::round(at.y)), Col(rgb, 1.f), t);
        };
        const auto bar = [&](const ImVec2 b0, const ImVec2 b1, const float fill, const uint32_t top, const uint32_t bottom) { // a client bar: black groove, a lit fill, a grey line
            dl->AddRectFilled(b0, b1, Col(0x0b0a07, 0.95f));
            if (fill > 0.f) {
                const ImVec2 f1(b0.x + (b1.x - b0.x) * std::min(1.f, fill), b1.y);
                dl->AddRectFilledMultiColor(b0, f1, Col(top, 1.f), Col(top, 1.f), Col(bottom, 1.f), Col(bottom, 1.f));
                dl->AddLine(ImVec2(b0.x, b0.y + 1.f), ImVec2(f1.x, b0.y + 1.f), Col(0xffffff, 0.22f), 1.f);
            }
            dl->AddRect(ImVec2(b0.x - 1.f, b0.y - 1.f), ImVec2(b1.x + 1.f, b1.y + 1.f), Col(0x84837f, 0.9f), 0.f, 0, 1.f);
        };

        // Portrait cards
        for (size_t i = 0; i < members.size(); ++i) {
            if (i > 0 && settings.horizontal) {
                ImGui::SameLine();
            }
            const auto& m = members[i];
            const bool is_active = (m.agent_id == active_agent);

            ImGui::PushID(static_cast<int>(m.agent_id));
            ImGui::InvisibleButton("##portrait", ImVec2(card_w, card_h));
            const bool hovered = ImGui::IsItemHovered();
            const bool pressed = ImGui::IsItemActive();
            const ImVec2 cmin = ImGui::GetItemRectMin();
            const ImVec2 cmax = ImGui::GetItemRectMax();

            // A hero's bust carries a small mark in its lower right corner: a click on it opens that hero's command panel (the client's own).
            const ImVec2 k1(cmin.x + 4.f + psize - 2.f, cmin.y + 4.f + psize - 2.f), k0(k1.x - 18.f, k1.y - 18.f);
            const bool has_panel = m.is_hero && m.hero_index >= 1 && m.hero_index <= 7;
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const bool on_mark = has_panel && hovered && mouse.x >= k0.x && mouse.x < k1.x && mouse.y >= k0.y && mouse.y < k1.y;
            if (on_mark && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                const uint32_t n = m.hero_index;
                const auto action = static_cast<GW::UI::ControlAction>(n <= 3 ? static_cast<uint32_t>(GW::UI::ControlAction_OpenHeroCommander1) + n - 1 : static_cast<uint32_t>(GW::UI::ControlAction_OpenHeroCommander4) + n - 4);
                GW::GameThread::Enqueue([action] { GW::UI::Keypress(action); });
                Log::Log("OpenGW party bar: command panel asked for hero %u\n", n);
            }
            else if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                if (m.is_home_player) {
                    if (driven_agent != 0) {
                        controls.RequestStopDrive();
                    }
                }
                else if (!m.dead && !m.name_w.empty()) {
                    controls.RequestDrive(m.agent_id, m.name_w);
                }
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                const uint32_t target_id = m.agent_id;
                GW::GameThread::Enqueue([target_id] { GW::Agents::ChangeTarget(target_id); });
            }

            const ImVec2 pmin(cmin.x + 4.f, cmin.y + 4.f);
            const ImVec2 pmax(pmin.x + psize, pmin.y + psize);

            // The client's own 3D bust is drawn by the game in pmin..pmax, under ImGui: nothing opaque may be drawn there.
            SyncDollSlot(i, m.agent_id, m.hero_id, pmin.x, pmin.y, pmax.x, pmax.y);

            // The card is a hollow cell with a hole for the bust: olive glass, the driven one washed violet (the theme's "selected").
            const float r = 5.f;
            const uint32_t glass = is_active ? L3::Mix(L3::BODY, L3::VIOLET, 0.62f) : (hovered ? 0x34332d : L3::BODY);
            const ImU32 card_bg = Col(glass, 0.93f);
            dl->AddRectFilled(cmin, ImVec2(cmax.x, pmin.y), card_bg, r, ImDrawFlags_RoundCornersTop);   // top strip
            dl->AddRectFilled(ImVec2(cmin.x, pmin.y), ImVec2(pmin.x, pmax.y), card_bg);                  // left strip
            dl->AddRectFilled(ImVec2(pmax.x, pmin.y), ImVec2(cmax.x, pmax.y), card_bg);                  // right strip
            dl->AddRectFilled(ImVec2(cmin.x, pmax.y), cmax, card_bg, r, ImDrawFlags_RoundCornersBottom); // bars and name
            if (!doll_build_ok) { // no bust on this client build: the hole is filled, with the profession's letter
                dl->AddRectFilled(pmin, pmax, Col(0x0d0c08, 0.93f));
            }

            if (m.dead) {
                dl->AddRectFilled(pmin, pmax, Col(0x180606, 0.62f));
                const char* dead_txt = "Down";
                text(ImVec2((pmin.x + pmax.x - text_w(15.f, dead_txt)) * 0.5f, (pmin.y + pmax.y - 15.f) * 0.5f), 15.f, L3::DANGER, dead_txt);
            }
            else if (pressed) {
                dl->AddRectFilled(pmin, pmax, Col(0x000000, 0.25f));
            }
            else if (hovered && !is_active) {
                dl->AddRectFilled(pmin, pmax, Col(0xffffff, 0.07f));
            }

            // The frame: a black line, then the cell's bevel (light above, dark below); the driven one a white line with the pale halo.
            dl->AddRect(ImVec2(cmin.x - 1.f, cmin.y - 1.f), ImVec2(cmax.x + 1.f, cmax.y + 1.f), Col(0x000000, 0.72f), r + 1.f, 0, 1.f);
            if (is_active) {
                for (float k = 3.f; k >= 1.f; k -= 1.f) {
                    dl->AddRect(ImVec2(cmin.x - k - 1.f, cmin.y - k - 1.f), ImVec2(cmax.x + k + 1.f, cmax.y + k + 1.f), Col(L3::HALO, 0.42f * (1.f - (k - 1.f) / 3.f)), r + k + 1.f, 0, 1.5f);
                }
                dl->AddRect(ImVec2(cmin.x + 0.5f, cmin.y + 0.5f), ImVec2(cmax.x - 0.5f, cmax.y - 0.5f), Col(0xf0f0f0, 1.f), r, 0, 2.f);
            }
            else {
                dl->AddRect(cmin, cmax, Col(hovered ? 0x9a9892 : 0x5a5850, 1.f), r, 0, 1.f);
                dl->AddLine(ImVec2(cmin.x + r, cmin.y), ImVec2(cmax.x - r, cmin.y), Col(hovered ? 0xcfcfca : 0x7e7e7b, 1.f), 1.f);
                dl->AddLine(ImVec2(cmin.x + r, cmax.y - 1.f), ImVec2(cmax.x - r, cmax.y - 1.f), Col(hovered ? 0x55534c : 0x23211a, 1.f), 1.f);
            }
            // round the bust's hole: a black line, then the groove's brass (a hexed member's is the muted wine, lit)
            dl->AddRect(ImVec2(pmin.x - 1.f, pmin.y - 1.f), ImVec2(pmax.x + 1.f, pmax.y + 1.f), Col(m.hexed ? L3::Mix(L3::WINE, 0xff80c0, 0.45f) : 0x5d5545, 1.f), 0.f, 0, 1.f);
            dl->AddRect(pmin, pmax, Col(0x000000, 0.8f), 0.f, 0, 1.f);

            // Profession and level, in the bust's top corners
            const char* p_acr = GW::Constants::GetProfessionAcronym(static_cast<GW::Constants::Profession>(m.primary));
            if (p_acr && p_acr[0]) {
                const float w = text_w(12.f, p_acr);
                const ImVec2 b0(pmin.x + 2.f, pmin.y + 2.f);
                const ImVec2 b1(b0.x + w + 7.f, b0.y + 15.f);
                dl->AddRectFilled(b0, b1, Col(0x0d0c08, 0.82f), 2.f);
                text(ImVec2(b0.x + 3.5f, b0.y + 1.f), 12.f, L3::HEAD, p_acr);
                if (!doll_build_ok) {
                    text(ImVec2((pmin.x + pmax.x - text_w(30.f, p_acr)) * 0.5f, (pmin.y + pmax.y - 30.f) * 0.5f), 30.f, L3::INK2, p_acr);
                }
            }
            {
                char lvbuf[12];
                snprintf(lvbuf, sizeof(lvbuf), "%u", static_cast<unsigned>(m.level));
                const float w = text_w(12.f, lvbuf);
                const ImVec2 b1(pmax.x - 2.f, pmin.y + 17.f);
                const ImVec2 b0(b1.x - w - 7.f, pmin.y + 2.f);
                dl->AddRectFilled(b0, b1, Col(0x0d0c08, 0.82f), 2.f);
                text(ImVec2(b0.x + 3.5f, b0.y + 1.f), 12.f, L3::INK, lvbuf);
            }
            if (m.casting) {
                dl->AddRectFilled(ImVec2(pmin.x + 1.f, pmax.y - 4.f), ImVec2(pmax.x - 1.f, pmax.y - 1.f), Col(L3::HEAD, 0.95f));
            }
            if (m.enchanted) {
                dl->AddCircleFilled(ImVec2(pmin.x + 7.f, pmax.y - 8.f), 3.5f, Col(0x000000, 0.8f));
                dl->AddCircleFilled(ImVec2(pmin.x + 7.f, pmax.y - 8.f), 2.5f, Col(0x9fc8ea, 1.f));
            }
            if (has_panel) { // the mark: a small hollow cell with three skill pips over a bar, the command panel in little
                L3::Cell(dl, k0, k1, 0.45f, 1.f, on_mark, on_mark && pressed);
                const ImU32 ink = Col(L3::CellInk(on_mark, on_mark && pressed), 1.f);
                const float oy = on_mark && pressed ? 1.f : 0.f;
                dl->AddRectFilled(ImVec2(k0.x + 4.f, k0.y + 5.f + oy), ImVec2(k1.x - 4.f, k0.y + 7.f + oy), ink);
                for (int k = 0; k < 3; k++) {
                    const float x = k0.x + 4.f + 4.f * static_cast<float>(k);
                    dl->AddRectFilled(ImVec2(x, k0.y + 10.f + oy), ImVec2(x + 2.f, k0.y + 13.f + oy), ink);
                }
            }

            // Health: the client's red (olive when poisoned, dark when deep wounded)
            float y = pmax.y + 4.f;
            const ImVec2 h0(pmin.x + 1.f, y);
            const ImVec2 h1(pmax.x - 1.f, y + hp_h - 1.f);
            bar(h0, h1, m.dead ? 0.f : m.hp, m.poisoned ? 0xa8b446 : (m.deep_wounded ? 0x9a3a3a : 0xe83a36), m.poisoned ? 0x5c661e : (m.deep_wounded ? 0x521616 : 0x8c1412));
            y = h1.y + 3.f;

            // Energy: the client's blue
            if (en_h > 0.f) {
                const ImVec2 e0(pmin.x + 1.f, y);
                const ImVec2 e1(pmax.x - 1.f, y + en_h - 1.f);
                bar(e0, e1, (m.has_energy && !m.dead) ? m.energy : 0.f, 0x6aa0ec, 0x1f4c9c);
                y = e1.y + 3.f;
            }

            // Name
            if (settings.show_names) {
                const float w = text_w(13.f, m.name_a.c_str());
                const float nx = std::max(pmin.x, (pmin.x + pmax.x - w) * 0.5f);
                dl->PushClipRect(ImVec2(pmin.x, y - 1.f), ImVec2(pmax.x, cmax.y), true);
                text(ImVec2(nx, y - 1.f), 13.f, m.dead ? L3::OFF : (is_active ? L3::HEAD : L3::INK), m.name_a.c_str());
                dl->PopClipRect();
            }

            if (hovered) {
                const char* s_acr = m.secondary ? GW::Constants::GetProfessionAcronym(static_cast<GW::Constants::Profession>(m.secondary)) : "";
                ImGui::BeginTooltip();
                ImGui::TextColored(is_active ? ImVec4(1.f, 0.933f, 0.733f, 1.f) : ImVec4(0.933f, 0.933f, 0.933f, 1.f),
                                   "%s (Lv %u %s%s%s)", m.name_a.c_str(), static_cast<unsigned>(m.level),
                                   p_acr ? p_acr : "?", (s_acr && s_acr[0]) ? "/" : "", (s_acr && s_acr[0]) ? s_acr : "");
                ImGui::Text("Health %.0f%%%s", m.hp * 100.f, m.dead ? " (down)" : "");
                if (on_mark) {
                    ImGui::TextDisabled("Open the command panel");
                }
                else ImGui::TextDisabled("%s. Right-click to target.",
                                    is_active ? "You are driving this one" : (m.dead ? "Down: cannot be driven" : "Click to drive"));
                ImGui::EndTooltip();
            }

            ImGui::PopID();
        }

        if (ImGui::BeginPopupContextWindow("##opengw_party_ctx", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (ImGui::MenuItem("Horizontal layout", nullptr, settings.horizontal)) {
                settings.horizontal = !settings.horizontal;
            }
            if (ImGui::MenuItem("Show Energy bar", nullptr, settings.show_energy_bar)) {
                settings.show_energy_bar = !settings.show_energy_bar;
            }
            if (ImGui::MenuItem("Show Names", nullptr, settings.show_names)) {
                settings.show_names = !settings.show_names;
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Lock position", nullptr, lock_move)) {
                lock_move = !lock_move;
            }
            ImGui::EndPopup();
        }
    }
    ImGui::End();

    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);

    if ((frame_counter & 0xFFu) == 0u) {
        for (auto it = name_cache.begin(); it != name_cache.end();) {
            if (frame_counter - it->second.last_seen_frame > 300u) {
                it = name_cache.erase(it);
            }
            else {
                ++it;
            }
        }
    }
}
