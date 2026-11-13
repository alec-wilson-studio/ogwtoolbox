#pragma once
// OpenGW Toolbox: the controls' pure part, kept free of Windows and GWCA so opengw/tests/guard_test.cpp runs it natively.
#include <cstdint>
#include <string>

namespace OpenGWControlsLogic {
    // Toolbox passes Update the frame's delta in SECONDS (GWToolbox.cpp: (tick - last) / 1000.f); the clock counts ms.
    constexpr float DeltaMs(const float toolbox_delta_s) { return toolbox_delta_s * 1000.f; }

    // GW's own Paused box: the bridge's native dialog "Paused" with one button, Resume, whose dialog id is the engine's
    // bridge constant pause_resume_id (opengw/godot/modules/bridge/constants.json: 4000000001). Keep the two equal.
    constexpr uint32_t PAUSE_RESUME_DIALOG_ID = 4000000001u;

    template <class DialogIds>
    bool PausedBoxOpen(const DialogIds& open_dialog_button_ids)
    {
        for (const auto id : open_dialog_button_ids) {
            if (id == PAUSE_RESUME_DIALOG_ID) return true;
        }
        return false;
    }

    // What the label shows. GW's way first: the Paused box GW draws (it opens in the frame of the /pause). The clock is the
    // fallback for a pause whose box a world click closed: the client's instance time runs on ~3 s after the server holds it
    // (lag frames: the label flipped 3.5 s late when it read the clock alone), so the clock alone is late, never early.
    constexpr bool ShowPaused(const bool box_open, const bool clock_stalled) { return box_open || clock_stalled; }

    // Paused (fallback): the instance clock (GW::Map::GetInstanceTime, moved by the server's 0x1E ticks; the logic holds them in a pause)
    // has not moved for threshold_ms while a map is loaded. A load or no map is not a pause.
    struct Clock {
        uint32_t last = 0;
        float still_ms = 0.f;
        bool Paused(const uint32_t instance_ms, const float delta_ms, const bool map_loaded, const float threshold_ms = 400.f)
        {
            if (!map_loaded || instance_ms != last) {
                last = instance_ms;
                still_ms = 0.f;
                return false;
            }
            still_ms += delta_ms;
            return still_ms >= threshold_ms;
        }
    };

    // The hotkey: Pause/Break, a fresh press only (bit 30 of a WM_KEYDOWN's lparam: the key was already down, a held key's repeat).
    // Never Space (GW's attack) or any other key GW uses.
    constexpr unsigned PAUSE_KEY = 0x13; // VK_PAUSE
    constexpr bool IsPausePress(const unsigned msg, const unsigned key, const long lparam)
    {
        return msg == 0x0100 /* WM_KEYDOWN */ && key == PAUSE_KEY && (lparam & (1L << 30)) == 0;
    }

    // Her name as it may go into `/drive <name>`: trimmed, letters, digits, space, ' and - only, at most 24 characters (the fork's
    // PLAYER_CMD_ARG_MAX). Anything else: empty (no button), never a guess.
    inline std::wstring CleanName(const std::wstring& decoded)
    {
        const size_t first = decoded.find_first_not_of(L' ');
        if (first == std::wstring::npos) return {};
        const std::wstring name = decoded.substr(first, decoded.find_last_not_of(L' ') - first + 1);
        if (name.size() > 24) return {};
        for (const wchar_t c : name) {
            if (!((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L' ' || c == L'-' || c == L'\'')) return {};
        }
        return name;
    }

    // Her name for /drive, re-read every frame until it resolves (CK step 2 B fix round 2: gate take 1 drew no button, the literal-only
    // read found none). The Toolbox way, as its party modules: GW's encoded agent name, decoded by Toolbox's own async decode
    // (GuiUtils::EncString: reset(enc) restarts only when the string changed; wstring() is empty while the decode is pending).
    // A literal decodes to its text, an encoded id to GW's string. The hero, her name and the decode may each arrive late.
    enum class NameState { NoHero, NoName, Decoding, Ready, Unusable };
    template <class Decoder>
    NameState ReadDriveName(Decoder& decoder, const uint32_t hero_agent, const wchar_t* enc, std::wstring& name)
    {
        name.clear();
        if (!hero_agent) {
            decoder.reset(nullptr);
            return NameState::NoHero;
        }
        if (!enc || !*enc) {
            decoder.reset(nullptr);
            return NameState::NoName;
        }
        decoder.reset(enc);
        const std::wstring& decoded = decoder.wstring();
        if (decoded.empty()) return NameState::Decoding;
        name = CleanName(decoded);
        return name.empty() ? NameState::Unusable : NameState::Ready;
    }
    constexpr const char* NameStateText(const NameState s)
    {
        switch (s) {
            case NameState::NoHero: return "no hero 1 in the party";
            case NameState::NoName: return "hero 1 has no name in the client yet";
            case NameState::Decoding: return "her name is decoding";
            case NameState::Ready: return "ready";
            case NameState::Unusable: return "her name cannot go in a chat command";
        }
        return "?";
    }

    // regression test (counsel 2026-11-10-audit/08-whole-hud.md): the HUD (bar, health, energy, the slots' "is mine") reads one number,
    // CharContext.player_number (0080b7f0 -> 0084c560), which only a load writes; a 0x22 switch moves WorldContext's and broadcasts the new
    // number (UI 0x10000021, 00819de0). HudPlan: on that broadcast, whether to write `want` over `now`, and the number to come back to
    // (`home`: the one before the first follow, NO_PLAYER until then). 0 is no player: never written.
    constexpr uint32_t NO_PLAYER = 0xFFFFFFFFu;
    struct HudStep { bool write; uint32_t home; };
    constexpr HudStep HudPlan(const uint32_t now, const uint32_t want, const uint32_t home)
    {
        if (want == NO_PLAYER || want == 0 || want == now) return {false, home};
        return {true, home == NO_PLAYER ? now : home};
    }
    // The Drive button's state follows the client, not the button (playtest 11-30: a party-row double click moved the control and the button still read
    // "Drive <her>"): the agent the client controls when it is not the player's own, else 0. Either unknown (0, between maps): 0, the Drive button.
    constexpr uint32_t DrivenAgent(const uint32_t controlled, const uint32_t own) { return controlled != 0 && own != 0 && controlled != own ? controlled : 0; }
    // On the way out (Terminate): the number to put back, or NO_PLAYER when the HUD is already its own.
    constexpr uint32_t HudRestore(const uint32_t now, const uint32_t home) { return home != NO_PLAYER && home != now ? home : NO_PLAYER; }
    // The frame map: the HUD's frames are the children of "Game" -> 6 (the game view, proc 004e0390), by child code (a key, not an
    // index). As published in Py4GW_Reforged_Native e2f5664, docs/RE/ui_frame_identity_reverse_engineering.md, "Live key codes under
    // Game -> 6" (Apache-2.0; opengw/THIRD-PARTY.md). Codes from 0x03000001 up are made per agent at run time and are never listed.
    constexpr uint32_t GAME_VIEW = 6;
    namespace GameView {
        enum : uint32_t {
            Bundle = 11, Chat = 13, Compass = 14, DamageMonitor = 15, StClock = 16,
            Friends = 32, MapWindow = 42, PartyMinions = 48, Effects = 77, District = 78,
            DnStat = 79, InputGuide = 82, LevelProgress = 85, MissionProgress = 90, MissionStatus = 91,
            Party = 102, PartyMission = 103, NpcDialogue1 = 107, NpcDialogue2 = 108, Blurb = 109,
            Hint = 110, NotifyText = 111, SkillBar = 116, SkillMonitor = 117, SkillUpkeep = 118,
            SkillWarmup = 119, StatEnergy = 123, StatHealth = 124, StartMenuBar = 125, Target = 126,
            TaskTracker = 127, BtnTrade = 128, WeaponBar = 129,
        };
    }
    // The re-bind: what the HUD build sends (004df1f0), 0x57 [agent] to SkillBar, 0x56 [agent] to the four stat frames. CY rerun: it
    // passes both ways. The HUD rebuild (0x66 pref 0x71) asserted on the switch back: removed.
    constexpr uint32_t BIND_BAR_MSG = 0x57, BIND_STAT_MSG = 0x56;
    constexpr uint32_t STAT_CHILDREN[] = {GameView::StatEnergy, GameView::StatHealth, GameView::Effects, GameView::SkillUpkeep};
    // spec / M3: the rest of the HUD, each handler read in the 10-22 reference (jobs/lane-pc7.report.md, jobs/lane-i5-hud.md). None takes
    // a plain agent bind, so none is sent one (0x56 is per control class: on these it is an action). Never add one to the binds above.
    struct HudPiece { uint32_t child; const char* name; const char* why; };
    constexpr HudPiece HUD_NOT_BOUND[] = {
        {GameView::SkillWarmup, "SkillWarmup", "follows by itself: each skill broadcast is checked against the live 'me' (0080b7f0), hers once the number is"},
        {GameView::Party, "Party", "not a plain bind: its 0x56 selects the current target in the list, its 0x57 is a drag"},
        {GameView::WeaponBar, "WeaponBar", "not a plain bind: its 0x56 swaps the weapon set (an action); the sets are the player's own inventory"},
        {GameView::LevelProgress, "LevelProgress", "not a plain bind: no agent; one value, the player's own experience (world context)"},
        {GameView::Target, "Target", "not a plain bind: the client binds it to its current target at each target change"},
    };
}
