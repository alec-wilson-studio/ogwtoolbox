#include "stdafx.h"

#include <GWCA/Constants/Constants.h>
#include <GWCA/Constants/Skills.h>
#include <GWCA/GameEntities/Attribute.h>
#include <GWCA/GameEntities/Skill.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/SkillbarMgr.h>
#include <GWCA/Managers/StoCMgr.h>
#include <GWCA/Managers/UIMgr.h>
#include <GWCA/Packets/StoC.h>

#include <Logger.h>
#include <Modules/GwDatModule.h>
#include <Modules/Resources.h>
#include <Utils/ToolboxUtils.h>

#include "OpenGWGuard.h"
#include "OpenGWTomeBook.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace {
    constexpr uintptr_t PREFERRED_BASE = 0x00400000;
    constexpr uintptr_t CANCEL_0X5A_VA = 0x0091f920; // void __cdecl (void)
    constexpr uintptr_t ACCEPT_0X5B_VA = 0x0091f950; // void __cdecl (uint32_t skill_id)

    constexpr uint32_t STOC_CAPTURE_OPEN   = 0xD4;
    constexpr uint32_t STOC_CAPTURE_CLOSE  = 0xD5;
    constexpr uint32_t STOC_CAPTURE_SKILLS = 0xD7;
    constexpr uint32_t STOC_CAPTURE_BOSSES = 0xD8;

    using CancelFn = void(__cdecl*)();
    using AcceptFn = void(__cdecl*)(uint32_t);

    struct PacketCaptureSkills : GW::Packet::StoC::PacketBase {
        uint32_t count;
        uint32_t skill_ids[8];
    };

    uintptr_t Rebased(const uintptr_t va)
    {
        return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + (va - PREFERRED_BASE);
    }

    bool StartsWith(const uintptr_t va, const std::initializer_list<uint8_t> bytes)
    {
        return std::equal(bytes.begin(), bytes.end(), reinterpret_cast<const uint8_t*>(Rebased(va)));
    }

    bool KnownCaptureBuild()
    {
        // Verified prologues from Gw.exe build 39112:
        // 0x0091f920: 55 8b ec 51 8d 45 fc c7 45 fc 5a 00 00 00
        // 0x0091f950: 55 8b ec 83 ec 08 8b 45 08 89 45 fc 8d 45 f8
        return StartsWith(CANCEL_0X5A_VA, {0x55, 0x8b, 0xec, 0x51, 0x8d, 0x45, 0xfc, 0xc7, 0x45, 0xfc, 0x5a}) &&
               StartsWith(ACCEPT_0X5B_VA, {0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x8b, 0x45, 0x08, 0x89, 0x45, 0xfc});
    }

    int LerpAttrVal(const uint32_t v0, const uint32_t v15, const uint32_t rank)
    {
        if (v0 == v15) {
            return static_cast<int>(v0);
        }
        const float t = static_cast<float>(std::min<uint32_t>(rank, 15u)) / 15.f;
        return static_cast<int>(std::lround(static_cast<float>(v0) + (static_cast<float>(v15) - static_cast<float>(v0)) * t));
    }

    void BuildScaledEncStr(GuiUtils::EncString& out, const uint32_t str_id, const GW::Skill* s, const uint32_t rank)
    {
        if (!str_id || !s) {
            out.reset(nullptr);
            return;
        }
        wchar_t base[16] = {};
        if (!GW::UI::UInt32ToEncStr(str_id, base, _countof(base))) {
            out.reset(nullptr);
            return;
        }
        const int v_scale = std::clamp(LerpAttrVal(s->scale0, s->scale15, rank), 0, 0x7EFF);
        const int v_bonus = std::clamp(LerpAttrVal(s->bonusScale0, s->bonusScale15, rank), 0, 0x7EFF);
        const int v_dur   = std::clamp(LerpAttrVal(s->duration0, s->duration15, rank), 0, 0x7EFF);

        wchar_t full[64] = {};
        swprintf(full, _countof(full),
                 L"%ls\x10A\x104\x101%lc\x1\x10B\x104\x101%lc\x1\x10C\x104\x101%lc\x1",
                 base,
                 static_cast<wchar_t>(0x100 + v_scale),
                 static_cast<wchar_t>(0x100 + v_bonus),
                 static_cast<wchar_t>(0x100 + v_dur));
        out.reset(full);
    }

    std::string FormatSkillType(const GW::Skill* s)
    {
        if (!s) return "";
        std::string out = s->IsElite() ? "Elite " : "";
        switch (s->type) {
            case GW::Constants::SkillType::Bounty:            out += "Bounty"; break;
            case GW::Constants::SkillType::Scroll:            out += "Scroll"; break;
            case GW::Constants::SkillType::Stance:            out += "Stance"; break;
            case GW::Constants::SkillType::Hex:               out += "Hex Spell"; break;
            case GW::Constants::SkillType::Spell:             out += "Spell"; break;
            case GW::Constants::SkillType::Enchantment:       out += "Enchantment Spell"; break;
            case GW::Constants::SkillType::Signet:            out += "Signet"; break;
            case GW::Constants::SkillType::Condition:         out += "Condition"; break;
            case GW::Constants::SkillType::Well:              out += "Well Spell"; break;
            case GW::Constants::SkillType::Skill:             out += "Skill"; break;
            case GW::Constants::SkillType::Ward:              out += "Ward Spell"; break;
            case GW::Constants::SkillType::Glyph:             out += "Glyph"; break;
            case GW::Constants::SkillType::Attack:            out += "Attack"; break;
            case GW::Constants::SkillType::Shout:             out += "Shout"; break;
            case GW::Constants::SkillType::Preparation:       out += "Preparation"; break;
            case GW::Constants::SkillType::PetAttack:         out += "Pet Attack"; break;
            case GW::Constants::SkillType::Trap:              out += "Trap"; break;
            case GW::Constants::SkillType::Ritual:            out += "Binding Ritual"; break;
            case GW::Constants::SkillType::ItemSpell:         out += "Item Spell"; break;
            case GW::Constants::SkillType::WeaponSpell:       out += "Weapon Spell"; break;
            case GW::Constants::SkillType::Form:              out += "Form"; break;
            case GW::Constants::SkillType::Chant:             out += "Chant"; break;
            case GW::Constants::SkillType::EchoRefrain:       out += "Echo"; break;
            default:                                          out += "Skill"; break;
        }
        return out;
    }

    std::string FormatAttrName(const GW::Skill* s, uint32_t& rank_out)
    {
        rank_out = 0;
        if (!s) return "";
        const auto attr = static_cast<GW::Constants::Attribute>(s->attribute);
        if (const auto* pa = GW::SkillbarMgr::GetPlayerAttribute(attr)) {
            rank_out = pa->level;
        }
        if (const auto* ai = GW::SkillbarMgr::GetAttributeConstantData(attr); ai && ai->name_id) {
            if (auto* dec = Resources::DecodeStringId(ai->name_id)) {
                return dec->string();
            }
        }
        return "";
    }

    void DrawGwSkillTooltip(const GW::Skill* s, const std::string& name, const std::string& attr_name,
                            const uint32_t attr_rank, const std::string& desc)
    {
        if (!s) return;
        ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(16, 15, 14, 246));
        ImGui::PushStyleColor(ImGuiCol_Border, s->IsElite() ? IM_COL32(236, 198, 86, 255) : IM_COL32(146, 122, 74, 235));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f, 10.f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, s->IsElite() ? 1.8f : 1.2f);
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(340.f);

        // Title
        const ImVec4 title_col = s->IsElite() ? ImVec4(0.97f, 0.84f, 0.36f, 1.f) : ImVec4(0.95f, 0.92f, 0.85f, 1.f);
        ImGui::TextColored(title_col, "%s", name.c_str());

        // Type & Attribute
        const std::string stype = FormatSkillType(s);
        if (!attr_name.empty()) {
            ImGui::TextColored(ImVec4(0.76f, 0.72f, 0.62f, 1.f), "%s  (%s: %u)", stype.c_str(), attr_name.c_str(), attr_rank);
        }
        else {
            ImGui::TextColored(ImVec4(0.76f, 0.72f, 0.62f, 1.f), "%s", stype.c_str());
        }

        // Costs / Activation / Recharge strip
        std::string stats;
        if (s->health_cost > 0) {
            stats += "Sacrifice " + std::to_string(s->health_cost) + "%   ";
        }
        if (s->adrenaline > 0) {
            stats += "Adrenaline " + std::to_string(s->adrenaline) + "   ";
        }
        if (const uint8_t en = s->GetEnergyCost(); en > 0) {
            stats += "Energy " + std::to_string(en) + "   ";
        }
        if (s->overcast > 0) {
            stats += "Overcast " + std::to_string(s->overcast) + "   ";
        }
        if (s->activation > 0.f) {
            char cbuf[32];
            snprintf(cbuf, sizeof(cbuf), "Cast %.2gs   ", s->activation);
            stats += cbuf;
        }
        if (s->recharge > 0) {
            stats += "Recharge " + std::to_string(s->recharge) + "s";
        }
        if (!stats.empty()) {
            ImGui::TextColored(ImVec4(0.58f, 0.78f, 0.96f, 1.f), "%s", stats.c_str());
        }

        ImGui::Separator();
        if (!desc.empty()) {
            ImGui::TextColored(ImVec4(0.92f, 0.89f, 0.82f, 1.f), "%s", desc.c_str());
        }
        else {
            ImGui::TextDisabled("Loading skill description...");
        }

        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.84f, 0.72f, 0.42f, 0.95f), "Click to learn this skill");
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
    }
}

void OpenGWTomeBook::Initialize()
{
    ToolboxModule::Initialize();
    build_ok = KnownCaptureBuild();
    if (!build_ok) {
        Log::Log("OpenGW tome book: Gw.exe capture stubs did not match; falling back to native capture dialog\n");
        return;
    }

    auto should_intercept = [this]() -> bool {
        return build_ok && OpenGWGuard::IsOn();
    };

    GW::StoC::RegisterPacketCallback(&hook_d8, STOC_CAPTURE_BOSSES, [this, should_intercept](GW::HookStatus* status, GW::Packet::StoC::PacketBase*) {
        if (!should_intercept()) return;
        status->blocked = true;
    }, -0x8000);

    GW::StoC::RegisterPacketCallback(&hook_d7, STOC_CAPTURE_SKILLS, [this, should_intercept](GW::HookStatus* status, GW::Packet::StoC::PacketBase* pak) {
        if (!should_intercept()) return;
        const auto* p = static_cast<const PacketCaptureSkills*>(pak);
        const uint32_t count = std::min<uint32_t>(p->count, 8u);
        {
            std::lock_guard lock(mutex);
            pending_skills.clear();
            for (uint32_t i = 0; i < count; ++i) {
                if (p->skill_ids[i] != 0) {
                    pending_skills.push_back(p->skill_ids[i]);
                }
            }
        }
        status->blocked = true;
    }, -0x8000);

    GW::StoC::RegisterPacketCallback(&hook_d4, STOC_CAPTURE_OPEN, [this, should_intercept](GW::HookStatus* status, GW::Packet::StoC::PacketBase*) {
        if (!should_intercept()) return;
        {
            std::lock_guard lock(mutex);
            if (!pending_skills.empty()) {
                PrepareCardsLocked();
                book_open = true;
            }
        }
        status->blocked = true;
    }, -0x8000);

    GW::StoC::RegisterPacketCallback(&hook_d5, STOC_CAPTURE_CLOSE, [this, should_intercept](GW::HookStatus* status, GW::Packet::StoC::PacketBase*) {
        if (!should_intercept()) return;
        {
            std::lock_guard lock(mutex);
            book_open = false;
            open_cards.clear();
            pending_skills.clear();
        }
        status->blocked = true;
    }, -0x8000);

    hooks_active = true;
    Log::Log("OpenGW tome book: storybook picker active (intercepting 0xD8/0xD7/0xD4/0xD5)\n");
}

void OpenGWTomeBook::Terminate()
{
    if (hooks_active) {
        GW::StoC::RemoveCallback(STOC_CAPTURE_BOSSES, &hook_d8);
        GW::StoC::RemoveCallback(STOC_CAPTURE_SKILLS, &hook_d7);
        GW::StoC::RemoveCallback(STOC_CAPTURE_OPEN, &hook_d4);
        GW::StoC::RemoveCallback(STOC_CAPTURE_CLOSE, &hook_d5);
        hooks_active = false;
    }
    std::lock_guard lock(mutex);
    book_open = false;
    open_cards.clear();
    pending_skills.clear();
    ToolboxModule::Terminate();
}

void OpenGWTomeBook::PrepareCardsLocked()
{
    open_cards.clear();
    for (const uint32_t raw_id : pending_skills) {
        Card c;
        c.skill_id = static_cast<GW::Constants::SkillID>(raw_id);
        c.desc_enc = std::make_unique<GuiUtils::EncString>(nullptr, false);
        c.concise_enc = std::make_unique<GuiUtils::EncString>(nullptr, false);
        open_cards.push_back(std::move(c));
    }
    pending_skills.clear();
}

void OpenGWTomeBook::SendPick(const uint32_t skill_id)
{
    if (!build_ok || !OpenGWGuard::Recheck() || !GW::Map::GetIsMapLoaded()) {
        return;
    }
    {
        std::lock_guard lock(mutex);
        book_open = false;
        open_cards.clear();
    }
    GW::GameThread::Enqueue([skill_id] {
        const auto fn = reinterpret_cast<AcceptFn>(Rebased(ACCEPT_0X5B_VA));
        fn(skill_id);
    });
}

void OpenGWTomeBook::SendCancel()
{
    if (!build_ok || !OpenGWGuard::Recheck() || !GW::Map::GetIsMapLoaded()) {
        return;
    }
    {
        std::lock_guard lock(mutex);
        book_open = false;
        open_cards.clear();
    }
    GW::GameThread::Enqueue([] {
        const auto fn = reinterpret_cast<CancelFn>(Rebased(CANCEL_0X5A_VA));
        fn();
    });
}

bool OpenGWTomeBook::WndProc(const UINT msg, const WPARAM wparam, const LPARAM)
{
    if (msg == WM_KEYDOWN && wparam == VK_ESCAPE) {
        bool was_open = false;
        {
            std::lock_guard lock(mutex);
            was_open = book_open;
        }
        if (was_open) {
            SendCancel();
            return true;
        }
    }
    return false;
}

void OpenGWTomeBook::Draw(IDirect3DDevice9*)
{
    if (!OpenGWGuard::IsOn() || !GW::Map::GetIsMapLoaded() || GW::Map::GetInstanceType() == GW::Constants::InstanceType::Loading) {
        std::lock_guard lock(mutex);
        if (book_open) {
            book_open = false;
            open_cards.clear();
        }
        return;
    }

    std::lock_guard lock(mutex);
    if (!book_open || open_cards.empty()) {
        return;
    }

    // Determine header title (Tome vs Elite Tome + Profession)
    bool all_elite = true;
    GW::Constants::Profession tome_prof = GW::Constants::Profession::None;
    for (auto& c : open_cards) {
        if (const auto* s = GW::SkillbarMgr::GetSkillConstantData(c.skill_id)) {
            if (!s->IsElite()) all_elite = false;
            if (tome_prof == GW::Constants::Profession::None && s->profession != GW::Constants::ProfessionByte::None) {
                tome_prof = static_cast<GW::Constants::Profession>(s->profession);
            }
            if (!c.desc_built) {
                uint32_t rank = 0;
                (void)FormatAttrName(s, rank);
                BuildScaledEncStr(*c.desc_enc, s->description, s, rank);
                BuildScaledEncStr(*c.concise_enc, s->concise ? s->concise : s->description, s, rank);
                c.desc_built = true;
            }
        }
        else {
            all_elite = false;
        }
    }

    std::string prof_name;
    if (tome_prof != GW::Constants::Profession::None) {
        if (auto* pn = ToolboxUtils::GetProfessionName(tome_prof)) {
            prof_name = pn->string();
        }
    }
    std::string header = all_elite ? "Elite Tome" : "Skill Tome";
    if (!prof_name.empty()) {
        header += " of the " + prof_name;
    }

    const size_t ncards = open_cards.size();
    const float card_w = 200.f;
    const float card_h = 210.f;
    const float card_gap = 18.f;
    const float book_w = std::max(540.f, static_cast<float>(ncards) * card_w + static_cast<float>(ncards - 1) * card_gap + 96.f);
    const float book_h = 376.f;

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.48f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(book_w, book_h), ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);

    const ImGuiWindowFlags wflags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;

    uint32_t picked_skill = 0;
    bool cancelled = false;

    if (ImGui::Begin("##OpenGWTomeBook", nullptr, wflags)) {
        auto* dl = ImGui::GetWindowDrawList();
        const ImVec2 w0 = ImGui::GetWindowPos();
        const ImVec2 w1(w0.x + book_w, w0.y + book_h);

        // 1. Leather-bound GW1 Storybook cover + tarnished gold trim
        dl->AddRectFilled(ImVec2(w0.x - 4.f, w0.y - 4.f), ImVec2(w1.x + 6.f, w1.y + 8.f), IM_COL32(0, 0, 0, 145), 10.f);
        dl->AddRectFilled(w0, w1, IM_COL32(44, 28, 18, 252), 8.f);
        dl->AddRect(w0, w1, all_elite ? IM_COL32(226, 186, 78, 255) : IM_COL32(182, 148, 82, 245), 8.f, 0, 2.2f);

        // 2. Aged parchment page spread
        const ImVec2 p0(w0.x + 14.f, w0.y + 14.f);
        const ImVec2 p1(w1.x - 14.f, w1.y - 14.f);
        dl->AddRectFilledMultiColor(p0, p1,
                                    IM_COL32(238, 224, 190, 252), IM_COL32(232, 216, 178, 252),
                                    IM_COL32(214, 194, 152, 252), IM_COL32(220, 200, 160, 252));
        // Subtle inner double-rule parchment border + corner clasps
        dl->AddRect(p0, p1, IM_COL32(128, 98, 56, 220), 4.f, 0, 1.5f);
        dl->AddRect(ImVec2(p0.x + 5.f, p0.y + 5.f), ImVec2(p1.x - 5.f, p1.y - 5.f), IM_COL32(158, 128, 82, 165), 3.f, 0, 1.f);
        // Subtle vertical center book-spine crease
        const float cx = (p0.x + p1.x) * 0.5f;
        dl->AddRectFilledMultiColor(ImVec2(cx - 18.f, p0.y + 6.f), ImVec2(cx, p1.y - 6.f),
                                    IM_COL32(80, 56, 30, 0), IM_COL32(80, 56, 30, 32),
                                    IM_COL32(80, 56, 30, 32), IM_COL32(80, 56, 30, 0));
        dl->AddRectFilledMultiColor(ImVec2(cx, p0.y + 6.f), ImVec2(cx + 18.f, p1.y - 6.f),
                                    IM_COL32(80, 56, 30, 32), IM_COL32(80, 56, 30, 0),
                                    IM_COL32(80, 56, 30, 0), IM_COL32(80, 56, 30, 32));

        // 3. Chapter Header & ornamental diamond divider
        ImGui::PushFont(nullptr, 22.f);
        const ImVec2 hsz = ImGui::CalcTextSize(header.c_str());
        dl->AddText(ImGui::GetFont(), 22.f, ImVec2(cx - hsz.x * 0.5f, p0.y + 18.f),
                    all_elite ? IM_COL32(126, 28, 22, 255) : IM_COL32(52, 32, 16, 255), header.c_str());
        ImGui::PopFont();

        const char* sub = "Choose one skill to inscribe into your build";
        const ImVec2 ssz = ImGui::CalcTextSize(sub);
        dl->AddText(ImVec2(cx - ssz.x * 0.5f, p0.y + 46.f), IM_COL32(102, 74, 44, 240), sub);

        const float rule_y = p0.y + 68.f;
        dl->AddLine(ImVec2(p0.x + 36.f, rule_y), ImVec2(cx - 12.f, rule_y), IM_COL32(146, 112, 64, 200), 1.2f);
        dl->AddLine(ImVec2(cx + 12.f, rule_y), ImVec2(p1.x - 36.f, rule_y), IM_COL32(146, 112, 64, 200), 1.2f);
        dl->AddQuadFilled(ImVec2(cx, rule_y - 5.f), ImVec2(cx + 6.f, rule_y),
                          ImVec2(cx, rule_y + 5.f), ImVec2(cx - 6.f, rule_y),
                          all_elite ? IM_COL32(168, 42, 32, 240) : IM_COL32(158, 122, 62, 230));

        // 4. Skill cards row
        const float row_w = static_cast<float>(ncards) * card_w + static_cast<float>(ncards - 1) * card_gap;
        const float start_x = cx - row_w * 0.5f;
        const float start_y = rule_y + 18.f;

        for (size_t i = 0; i < ncards; ++i) {
            const auto& card = open_cards[i];
            const auto* s = GW::SkillbarMgr::GetSkillConstantData(card.skill_id);
            const ImVec2 c0(start_x + static_cast<float>(i) * (card_w + card_gap), start_y);
            const ImVec2 c1(c0.x + card_w, c0.y + card_h);

            ImGui::SetCursorScreenPos(c0);
            ImGui::PushID(static_cast<int>(i));
            ImGui::InvisibleButton("##tome_card", ImVec2(card_w, card_h));
            const bool hov = ImGui::IsItemHovered();
            const bool act = ImGui::IsItemActive();
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
                picked_skill = static_cast<uint32_t>(card.skill_id);
            }

            const bool is_elite = s && s->IsElite();
            const ImU32 cbg = act ? IM_COL32(204, 182, 138, 250) : (hov ? IM_COL32(246, 234, 202, 252) : IM_COL32(226, 210, 174, 235));
            const ImU32 cbdr = hov
                ? (is_elite ? IM_COL32(214, 162, 42, 255) : IM_COL32(158, 108, 42, 255))
                : (is_elite ? IM_COL32(182, 138, 48, 235) : IM_COL32(138, 108, 66, 205));
            dl->AddRectFilled(c0, c1, cbg, 5.f);
            dl->AddRect(c0, c1, cbdr, 5.f, 0, hov ? 2.2f : 1.3f);

            // Real HD Gw.dat skill icon (76x76)
            const float icon_sz = 76.f;
            const ImVec2 ic0(c0.x + (card_w - icon_sz) * 0.5f, c0.y + 14.f);
            const ImVec2 ic1(ic0.x + icon_sz, ic0.y + icon_sz);
            dl->AddRectFilled(ImVec2(ic0.x - 3.f, ic0.y - 3.f), ImVec2(ic1.x + 3.f, ic1.y + 3.f), IM_COL32(28, 20, 14, 240), 3.f);
            if (s) {
                const uint32_t fid = s->icon_file_id_2 ? s->icon_file_id_2 : s->icon_file_id;
                if (fid) {
                    if (auto** tex = GwDatModule::LoadTextureFromFileId(fid); tex && *tex) {
                        dl->AddImage(reinterpret_cast<ImTextureID>(*tex), ic0, ic1, ImVec2(0.06f, 0.06f), ImVec2(0.94f, 0.94f));
                    }
                }
            }
            if (is_elite) {
                dl->AddRect(ImVec2(ic0.x - 3.f, ic0.y - 3.f), ImVec2(ic1.x + 3.f, ic1.y + 3.f), IM_COL32(236, 194, 72, 255), 3.f, 0, 2.2f);
                dl->AddRect(ic0, ic1, IM_COL32(252, 224, 128, 220), 2.f, 0, 1.f);
            }
            else {
                dl->AddRect(ImVec2(ic0.x - 2.f, ic0.y - 2.f), ImVec2(ic1.x + 2.f, ic1.y + 2.f), IM_COL32(138, 108, 62, 235), 2.f, 0, 1.4f);
            }

            // Skill Name
            std::string sk_name = "Skill #" + std::to_string(static_cast<uint32_t>(card.skill_id));
            if (auto* sn = Resources::GetSkillName(card.skill_id); sn && !sn->string().empty()) {
                sk_name = sn->string();
            }
            uint32_t attr_rank = 0;
            const std::string attr_name = FormatAttrName(s, attr_rank);

            // Centered wrapped name below icon
            dl->PushClipRect(ImVec2(c0.x + 8.f, ic1.y + 8.f), ImVec2(c1.x - 8.f, c1.y - 34.f), true);
            const ImVec2 nsz = ImGui::CalcTextSize(sk_name.c_str(), nullptr, false, card_w - 18.f);
            const float nx = c0.x + std::max(9.f, (card_w - nsz.x) * 0.5f);
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(nx, ic1.y + 10.f),
                        is_elite ? IM_COL32(126, 30, 20, 255) : IM_COL32(38, 22, 10, 255),
                        sk_name.c_str(), nullptr, card_w - 18.f);

            // Attribute & cost summary
            const float meta_y = ic1.y + 14.f + std::min(nsz.y, 34.f);
            if (!attr_name.empty()) {
                const ImVec2 asz = ImGui::CalcTextSize(attr_name.c_str());
                dl->AddText(ImVec2(c0.x + std::max(9.f, (card_w - asz.x) * 0.5f), meta_y),
                            IM_COL32(96, 68, 38, 240), attr_name.c_str());
            }
            if (s) {
                char cstat[64] = {};
                if (s->adrenaline > 0) {
                    snprintf(cstat, sizeof(cstat), "%u Adren · %.2gs · %us", s->adrenaline, s->activation, s->recharge);
                }
                else {
                    snprintf(cstat, sizeof(cstat), "%u En · %.2gs · %us", s->GetEnergyCost(), s->activation, s->recharge);
                }
                const ImVec2 csz = ImGui::CalcTextSize(cstat);
                dl->AddText(ImVec2(c0.x + std::max(9.f, (card_w - csz.x) * 0.5f), meta_y + 18.f),
                            IM_COL32(58, 76, 112, 245), cstat);
            }
            dl->PopClipRect();

            // Bottom "Learn" ribbon inside card
            const ImVec2 rb0(c0.x + 16.f, c1.y - 30.f);
            const ImVec2 rb1(c1.x - 16.f, c1.y - 8.f);
            dl->AddRectFilled(rb0, rb1, hov ? IM_COL32(138, 92, 34, 240) : IM_COL32(82, 56, 30, 225), 3.f);
            dl->AddRect(rb0, rb1, IM_COL32(198, 162, 86, 220), 3.f, 0, 1.f);
            const char* ltxt = "Learn Skill";
            const ImVec2 lsz = ImGui::CalcTextSize(ltxt);
            dl->AddText(ImVec2((rb0.x + rb1.x - lsz.x) * 0.5f, (rb0.y + rb1.y - lsz.y) * 0.5f),
                        IM_COL32(248, 236, 202, 255), ltxt);

            // Hover tooltip with full real GW1 skill stats + decoded scaled description
            if (hov && s) {
                const std::string desc = card.desc_enc ? card.desc_enc->string() : "";
                DrawGwSkillTooltip(s, sk_name, attr_name, attr_rank, desc);
            }

            ImGui::PopID();
        }

        // 5. Close / Keep for Later button at bottom center
        const float close_w = 136.f;
        const float close_h = 28.f;
        const ImVec2 cl0(cx - close_w * 0.5f, p1.y - close_h - 12.f);
        ImGui::SetCursorScreenPos(cl0);
        ImGui::InvisibleButton("##tome_close", ImVec2(close_w, close_h));
        const bool chov = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            cancelled = true;
        }
        const ImVec2 cl1(cl0.x + close_w, cl0.y + close_h);
        dl->AddRectFilled(cl0, cl1, chov ? IM_COL32(94, 64, 36, 240) : IM_COL32(62, 42, 24, 230), 4.f);
        dl->AddRect(cl0, cl1, IM_COL32(174, 140, 78, 230), 4.f, 0, 1.2f);
        const char* ctxt = "Close (Esc)";
        const ImVec2 cts = ImGui::CalcTextSize(ctxt);
        dl->AddText(ImVec2((cl0.x + cl1.x - cts.x) * 0.5f, (cl0.y + cl1.y - cts.y) * 0.5f),
                    IM_COL32(236, 220, 184, 250), ctxt);
    }
    ImGui::End();

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);

    if (picked_skill != 0) {
        // Release mutex before SendPick re-locks
        // (we hold std::lock_guard above, so handle outside lock below)
    }
    // Note: SendPick / SendCancel acquire mutex; unlock by scoping above if needed —
    // let's dispatch cleanly via helper!
    if (picked_skill != 0 || cancelled) {
        book_open = false;
        open_cards.clear();
        if (picked_skill != 0 && build_ok && OpenGWGuard::Recheck() && GW::Map::GetIsMapLoaded()) {
            GW::GameThread::Enqueue([picked_skill] {
                const auto fn = reinterpret_cast<AcceptFn>(Rebased(ACCEPT_0X5B_VA));
                fn(picked_skill);
            });
        }
        else if (cancelled && build_ok && OpenGWGuard::Recheck() && GW::Map::GetIsMapLoaded()) {
            GW::GameThread::Enqueue([] {
                const auto fn = reinterpret_cast<CancelFn>(Rebased(CANCEL_0X5A_VA));
                fn();
            });
        }
    }
}
