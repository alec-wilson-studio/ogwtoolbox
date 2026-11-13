#pragma once

#include <ToolboxModule.h>
#include <GWCA/Constants/Skills.h>
#include <GWCA/Utilities/Hook.h>
#include <Utils/EncString.h>

#include <d3d9.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

// GW1 Storybook-style 3-skill Tome Picker for OpenGW / Grenth's Gauntlet.
// Intercepts StoC 0xD8/0xD7/0xD4/0xD5 (OpenGW tome_page.gd) when the client build matches
// the verified 0x5B/0x5A send stubs, renders the offered skills on an aged parchment
// storybook page with real Gw.dat HD skill icons and full hover tooltips, and sends native
// CtoS 0x5B [skill_id] on pick or 0x5A [] on close/Escape.
class OpenGWTomeBook : public ToolboxModule {
    OpenGWTomeBook() = default;
    ~OpenGWTomeBook() override = default;

public:
    static OpenGWTomeBook& Instance()
    {
        static OpenGWTomeBook instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Tome Book"; }
    [[nodiscard]] const char* Description() const override { return "Storybook-style 3-skill tome picker with real icons and tooltips"; }
    bool HasSettings() override { return false; }

    void Initialize() override;
    void Terminate() override;
    void Draw(IDirect3DDevice9* pDevice) override;
    bool WndProc(UINT msg, WPARAM wparam, LPARAM lparam) override;

private:
    struct Card {
        GW::Constants::SkillID skill_id = GW::Constants::SkillID::No_Skill;
        std::unique_ptr<GuiUtils::EncString> desc_enc;
        std::unique_ptr<GuiUtils::EncString> concise_enc;
        bool desc_built = false;
    };

    void PrepareCardsLocked();
    void SendPick(uint32_t skill_id);
    void SendCancel();

    std::mutex mutex;
    std::vector<uint32_t> pending_skills;
    std::vector<Card> open_cards;
    bool book_open = false;
    bool hooks_active = false;
    bool build_ok = false;

    GW::HookEntry hook_d8;
    GW::HookEntry hook_d7;
    GW::HookEntry hook_d4;
    GW::HookEntry hook_d5;
};
