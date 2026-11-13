#pragma once
// OpenGW Toolbox: the demo's controls, a built-in module drawn at the top of the main window (lanes CQ step 2, CK step 2 B).
// Pause: one button and the Pause/Break hotkey, each sending what typing /pause does (rule 3: the typed command stays the
// declared fallback, the button is not a second way).
// Drive: a Drive/Stop button sending /drive <hero 1's name> and /drive, what typing them does. The server's /drive moves the client's
// control to her (0x22, spec): camera, W, clicks and keys 1-8 are hers natively, so the module takes no key and points no camera (spec
// deleted the old no-body drive's camera, key block and W-to-flag walk). The engine logs each /drive.
#include <ToolboxModule.h>

#include <GWCA/Utilities/Hook.h>

#include <Utils/EncString.h>

#include <atomic>

#include "Controls.h"

class OpenGWControls : public ToolboxModule {
    OpenGWControls() = default;
    ~OpenGWControls() override = default;

public:
    static OpenGWControls& Instance()
    {
        static OpenGWControls instance;
        return instance;
    }

    [[nodiscard]] const char* Name() const override { return "OpenGW Controls"; }
    [[nodiscard]] const char* Description() const override { return "The demo's Pause and Drive, sent as the typed chat commands"; }
    bool HasSettings() override { return false; }

    void Initialize() override;
    void Terminate() override;
    void Update(float delta_s) override;
    bool WndProc(UINT msg, WPARAM wparam, LPARAM lparam) override;

    // Called by MainWindow::Draw inside its window, above the module rows.
    static void DrawInMainWindow();

    // Shared state & guarded actions for OpenGWPartyBar and OpenGWKit (single source of truth).
    [[nodiscard]] bool IsPaused() const { return paused.load(); }
    [[nodiscard]] uint32_t DrivenAgentId() const { return driven.load(); }
    [[nodiscard]] uint32_t HomeAgentId() const;
    void RequestPause();
    void RequestDrive(uint32_t agent_id, const std::wstring& clean_name);
    void RequestStopDrive();
    // For OpenGW Kit: tells the engine this client draws its cues (/knob overlay 1, through the one guarded send). False while another
    // request waits: ask again next frame.
    bool RequestHello()
    {
        uint32_t none = NONE;
        return request.compare_exchange_strong(none, HELLO);
    }

private:
    enum Request : uint32_t { NONE, PAUSE, DRIVE, STOP, WARP, DEV, HELLO };
    void DriveFrame();
    void EndDrive();
    bool HudFollow(uint32_t want); // regression test: the HUD follows the player number the client now plays

    std::atomic<bool> paused = false;
    std::atomic<uint32_t> request = NONE;    // set by WndProc (the key) and the main window (the buttons), taken by Update
    std::atomic<uint32_t> driven = 0;        // her agent while driving, else 0; set and cleared by Update only
    uint32_t driven_seen = 0;                // the driven agent the client last showed (DriveFrame): a change of it sets `driven`
    std::atomic<uint32_t> drive_target = 0;  // the agent the Drive button named
    std::wstring drive_name;                 // her name for /drive, written by the main window before it sets DRIVE (same thread)
    std::atomic<uint32_t> warp_spot = 0;     // 1-6 for /warp, written by the main window before it sets WARP (gauntlet warp-spec)
    std::wstring dev_command;                // the Dev section's command (knob ...), written by the main window before it sets DEV (same thread)
    GuiUtils::EncString hero_name;           // hero 1's encoded agent name, decoded by Toolbox (main window, every frame)
    OpenGWControlsLogic::NameState name_state = OpenGWControlsLogic::NameState::NoHero;
    uint32_t name_agent = 0;
    OpenGWControlsLogic::Clock clock;
    std::atomic<uint32_t> hud_want = OpenGWControlsLogic::NO_PLAYER; // set by the 0x10000021 callback, taken by Update (no re-entry in the broadcast)
    uint32_t hud_home = OpenGWControlsLogic::NO_PLAYER;               // the player's own number before the first follow
    GW::HookEntry hud_entry;
};
