#pragma once

#include <ToolboxWindow.h>
#include <Utils/EncString.h>

#include <d3d9.h>

#include <array>
#include <memory>
#include <string>
#include <unordered_map>

// Pillars-of-Eternity-style party portrait bar for OpenGW / Grenth's Gauntlet.
// Renders each party member's REAL live 3D GW1 character face portrait via native
// GmDoll UI frames (the exact portrait bust widget used by the Hero Skill panel),
// framed as the stock client's own windows are (level 3) with health and energy bars, click to drive,
// a corner mark on a hero's bust that opens the client's command panel for them, and a horizontal or vertical layout.
class OpenGWPartyBar : public ToolboxWindow {
    OpenGWPartyBar() = default;
    ~OpenGWPartyBar() override = default;

public:
    static OpenGWPartyBar& Instance()
    {
        static OpenGWPartyBar instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "Party Portraits"; }
    [[nodiscard]] const char* Description() const override { return "Pillars-style party portrait bar with live GW1 portraits, click-to-drive, and active pause"; }
    [[nodiscard]] const char* Icon() const override { return ICON_FA_USERS; }

    void Initialize() override;
    void Terminate() override;
    void LoadSettings(SettingsDoc& doc, ToolboxIni* legacy) override;
    void SaveSettings(SettingsDoc& doc) override;
    void DrawSettingsInternal() override;
    void Draw(IDirect3DDevice9* pDevice) override;

private:
    static constexpr size_t MAX_SLOTS = 8;

    struct Settings {
        bool horizontal = true;
        float portrait_size = 76.f;
        bool show_energy_bar = true;
        bool show_names = true;
    };

    struct MemberCache {
        std::unique_ptr<GuiUtils::EncString> enc_name;
        uint32_t last_seen_frame = 0;
    };

    struct DollSlot {
        uint32_t frame_id = 0;
        uint32_t bound_agent = 0;
        uint32_t bound_hero_id = 0;
        float last_x0 = -1.f;
        float last_y0 = -1.f;
        float last_x1 = -1.f;
        float last_y1 = -1.f;
        bool active = false;
    };

    Settings settings;
    bool doll_build_ok = false;
    std::array<DollSlot, MAX_SLOTS> doll_slots{};
    std::unordered_map<uint32_t, MemberCache> name_cache;
    uint32_t frame_counter = 0;

    void SyncDollSlot(size_t slot, uint32_t agent_id, uint32_t hero_id, float x0, float y0, float x1, float y1);
    void DestroyDollSlot(size_t slot);
    void DestroyAllDolls();
    std::wstring GetMemberNameW(uint32_t agent_id, bool is_home_player);
};
