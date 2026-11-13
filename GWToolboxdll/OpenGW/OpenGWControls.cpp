#include "stdafx.h"

#include <GWCA/GameEntities/Agent.h>
#include <GWCA/Context/CharContext.h>
#include <GWCA/Managers/AgentMgr.h>
#include <GWCA/Managers/ChatMgr.h>
#include <GWCA/Managers/GameThreadMgr.h>
#include <GWCA/Managers/MapMgr.h>
#include <GWCA/Managers/PartyMgr.h>
#include <GWCA/Managers/PlayerMgr.h>
#include <GWCA/Managers/UIMgr.h>


#include <GWToolbox.h>
#include <Logger.h>
#include <Modules/DialogModule.h>

#include "KitDraw.h"
#include "OpenGWControls.h"
#include "OpenGWGuard.h"

// The whole module runs only while Toolbox does, and Toolbox runs only while the guard reads our loopback server: inert or
// closed, Update and WndProc are not called and the main window is not drawn. Thread: one ("OpenGW thread:" lines, cq2f: Update,
// WndProc and the main window all on the game's thread), so drive_name needs no lock.

namespace {
    using namespace OpenGWControlsLogic;
}

void OpenGWControls::Initialize()
{
    ToolboxModule::Initialize();
    // regression test: the client's own broadcast at every control switch (0x22 bit 1), wparam = the new player number; applied in Update
    GW::UI::RegisterUIMessageCallback(&hud_entry, GW::UI::UIMessage::kMessage_0x10000021, [](GW::HookStatus*, GW::UI::UIMessage, void* wparam, void*) {
        Instance().hud_want = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(wparam));
    }, 0x8000);
}

void OpenGWControls::Terminate()
{
    GW::UI::RemoveUIMessageCallback(&hud_entry);
    if (const auto* c = GW::GetCharContext()) { // the HUD goes back to the player's own number with the module
        const uint32_t back = HudRestore(c->player_number, hud_home);
        if (back != NO_PLAYER) HudFollow(back);
    }
    EndDrive();
    ToolboxModule::Terminate();
}

bool OpenGWControls::HudFollow(const uint32_t want)
{
    // regression test: write the number the HUD reads, then re-bind the HUD (0x57/0x56). Nothing is written unless the game view (child 6
    // of "Game", whose child SkillBar is the skill bar) and her players[] row (the 0x59 at her spawn) are both there: no half state.
    auto* c = GW::GetCharContext();
    auto* root = GW::UI::GetFrameByLabel(L"Game");
    auto* game = root ? GW::UI::GetChildFrame(root, GAME_VIEW) : nullptr;
    auto* bar = game ? GW::UI::GetChildFrame(game, GameView::SkillBar) : nullptr;
    if (!c || !bar || !GW::Map::GetIsMapLoaded()) {
        Log::Log("OpenGW controls: HUD follow to player %u skipped: no game view (\"Game\" %s, its child %u %s) with a skill bar child (0x%x) or no map\n",
                 want, root ? "found" : "missing", GAME_VIEW, game ? "found" : "missing", GameView::SkillBar);
        return false;
    }
    const auto step = HudPlan(c->player_number, want, hud_home);
    if (!step.write) {
        return true;
    }
    const uint32_t agent = GW::PlayerMgr::GetPlayerAgentId(want);
    if (!agent) {
        Log::Log("OpenGW controls: HUD follow to player %u skipped: no players[] row (no 0x59 for it)\n", want);
        return false;
    }
    const uint32_t was = c->player_number;
    hud_home = step.home;
    c->player_number = want;
    const auto as_wparam = reinterpret_cast<void*>(static_cast<uintptr_t>(agent));
    GW::UI::SendFrameUIMessage(bar, static_cast<GW::UI::UIMessage>(BIND_BAR_MSG), as_wparam);
    for (const uint32_t child : STAT_CHILDREN) {
        if (auto* f = GW::UI::GetChildFrame(game, child)) GW::UI::SendFrameUIMessage(f, static_cast<GW::UI::UIMessage>(BIND_STAT_MSG), as_wparam);
    }
    if (want == hud_home) {
        hud_home = NO_PLAYER; // his own again: the next switch saves it afresh
    }
    // Cross-check for the take: the frame labelled "Skillbar" must be the game view's child SkillBar (116, logged as 0x74), the one this re-binds.
    const bool same_bar = GW::UI::GetFrameByLabel(L"Skillbar") == bar;
    Log::Log("OpenGW controls: HUD follows player %u, agent %u (was player %u; binds 0x57/0x56; \"Skillbar\" is child 0x%x: %s)\n", want, agent,
             was, GameView::SkillBar, same_bar ? "yes" : "NO");
    for (const auto& piece : HUD_NOT_BOUND) { // spec: one line per piece, so a take can match what it sees
        Log::Log("OpenGW controls: HUD %s (child %u, %s): not bound, %s\n", piece.name, piece.child, GW::UI::GetChildFrame(game, piece.child) ? "found" : "missing", piece.why);
    }
    return true;
}

void OpenGWControls::EndDrive()
{
    driven = 0;
}

uint32_t OpenGWControls::HomeAgentId() const
{
    const auto* c = GW::GetCharContext();
    if (!c || !GW::Map::GetIsMapLoaded()) {
        return 0;
    }
    return GW::PlayerMgr::GetPlayerAgentId(hud_home != NO_PLAYER ? hud_home : c->player_number);
}

void OpenGWControls::RequestPause()
{
    request = PAUSE;
}

void OpenGWControls::RequestDrive(const uint32_t agent_id, const std::wstring& clean_name)
{
    if (!agent_id || clean_name.empty()) {
        return;
    }
    drive_name = clean_name;
    drive_target = agent_id;
    request = DRIVE;
}

void OpenGWControls::RequestStopDrive()
{
    request = STOP;
}

void OpenGWControls::DriveFrame()
{
    // spec: the server's /drive moves the client's control to her (0x22): the camera, W, ground clicks and keys 1-8 are hers natively,
    // so nothing here takes a key, points the camera or flags her. Only the button's state follows: a load or her gone shows Drive again.
    const uint32_t her = driven;
    if (her && (!GW::Agents::GetAgentByID(her) || !GW::Map::GetIsMapLoaded())) {
        Log::Log("OpenGW controls: drive ended, agent %u not in the map\n", her);
        EndDrive();
    }
    // The state is the client's own: whoever moved the control (this button, a party-row double click, /drive typed, her fall, a load), the server's
    // 0x22 lands in the client and the button reads it here. The player's own agent is his number's before the HUD followed her (hud_home).
    const auto* c = GW::GetCharContext();
    if (!c || !GW::Map::GetIsMapLoaded()) {
        return;
    }
    const uint32_t now = DrivenAgent(GW::Agents::GetControlledCharacterId(), GW::PlayerMgr::GetPlayerAgentId(hud_home != NO_PLAYER ? hud_home : c->player_number));
    if (now != driven_seen) { // a press shows at once (Update sets driven); the client's state takes over when it changes
        Log::Log("OpenGW controls: the client controls agent %u (0: the player's own); the Drive button follows\n", now);
        driven_seen = now;
        driven = now;
    }
}

void OpenGWControls::Update(const float delta_s)
{
    static bool logged = false;
    OpenGWGuard::LogThreadOnce("controls Update", logged);
    std::vector<uint32_t> open_ids;
    for (const auto* button : DialogModule::GetDialogButtons()) {
        open_ids.push_back(button->dialog_id);
    }
    const bool stalled = clock.Paused(GW::Map::GetInstanceTime(), DeltaMs(delta_s), GW::Map::GetIsMapLoaded());
    paused = ShowPaused(PausedBoxOpen(open_ids), stalled); // GW's Paused box first, the clock as fallback
    DriveFrame();
    if (const uint32_t want = hud_want.exchange(NO_PLAYER); want != NO_PLAYER) {
        HudFollow(want);
    }

    const uint32_t what = request.exchange(NONE);
    if (what == NONE) {
        return;
    }
    if (what == STOP) {
        EndDrive(); // local, sends nothing: the button comes back even if the guard stops the /drive below (rev R1)
    }
    if (!OpenGWGuard::Recheck()) { // the guard holds at the moment it acts, not up to 2 s ago (opengw/tests/sourcecheck.py pins this)
        return;
    }
    if (!GW::Map::GetIsMapLoaded()) {
        Log::Log("OpenGW controls: no map loaded, not sent\n");
        return;
    }
    // The one send: what typing the command does. /pause: OT forwards it to the logic (milestone), a toggle. /drive <name> and /drive:
    // the logic moves her control (milestone step 2 A) and logs "drive: <name> for player <n>". /warp <n>: the logic's stage warp (warp-spec), its spot row n.
    std::wstring command = what == PAUSE ? L"pause" : what == STOP ? L"drive" : what == WARP ? L"warp " + std::to_wstring(warp_spot.load()) : what == DEV ? dev_command : what == HELLO ? L"knob overlay 1" : L"drive " + drive_name;
    if ((what == DRIVE && drive_name.empty()) || (what == DEV && dev_command.empty())) {
        return;
    }
    Log::LogW(L"OpenGW controls: /%s\n", command.c_str());
    GW::GameThread::Enqueue([command] { GW::Chat::SendChat('/', command.c_str()); });
    if (what == DRIVE) {
        driven = drive_target.load();
    }
}

bool OpenGWControls::WndProc(const UINT msg, const WPARAM wparam, const LPARAM lparam)
{
    // A ground click while driving stays the player's own click. No body follow: the client did not walk its body on a 0x3E mid-drive
    // while OT walked its copy (gate 5, jobs/ck-drive-follow-rootcause.md: dropped; nothing here walks the player). To send her to
    // a spot: GW's own compass hero-flag button and a click (jobs/ck-drive-b-rootcause.md (b): a synthetic Command Hero 1 press here did
    // not arm GW's flag for the same click and left the red no-sign pointer).
    if (!IsPausePress(msg, static_cast<unsigned>(wparam), static_cast<long>(lparam))) {
        return false;
    }
    static bool logged = false;
    OpenGWGuard::LogThreadOnce("controls WndProc (the key)", logged);
    request = PAUSE;
    return true; // ours, not GW's (GW does not use Pause/Break)
}

void OpenGWControls::DrawInMainWindow()
{
    auto& self = Instance();
    if (!GWToolbox::IsModuleEnabled(&self)) {
        return;
    }
    static bool logged = false;
    OpenGWGuard::LogThreadOnce("controls main window (Draw)", logged);
    ImGui::TextUnformatted(self.paused ? "Paused" : "Running");
    if (ImGui::Button(self.paused ? "Resume" : "Pause", ImVec2(-FLT_MIN, 0))) {
        self.request = PAUSE;
    }
    ImGui::TextDisabled("Pause/Break key");
    if (self.driven) {
        if (ImGui::Button("Stop driving", ImVec2(-FLT_MIN, 0))) {
            self.request = STOP;
        }
    }
    else {
        // Every frame until it resolves: the hero, her name and its decode can each arrive after the panel is up (gate take 1).
        const uint32_t hero = GW::PartyMgr::GetHeroAgentID(1);
        std::wstring name;
        const auto state = ReadDriveName(self.hero_name, hero, hero ? GW::Agents::GetAgentEncName(hero) : nullptr, name);
        if (state != self.name_state || hero != self.name_agent) { // one line per change, so a take's log.txt says why no button
            self.name_state = state;
            self.name_agent = hero;
            Log::LogW(L"OpenGW controls: Drive button, hero 1 agent %u: %S%s%s\n", hero, NameStateText(state), name.empty() ? L"" : L" ", name.c_str());
        }
        if (state == NameState::Ready) {
            std::string label = "Drive ";
            for (const wchar_t c : name) label += static_cast<char>(c); // CleanName keeps ASCII only
            if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0))) {
                self.drive_name = name;
                self.drive_target = hero;
                self.request = DRIVE;
            }
        }
    }
    // Stages (warp-spec): six buttons, each sending what typing /warp <n> does; the server's /warp alone lists the spots by name. Labels stay generic:
    // no game names in this source.
    ImGui::TextUnformatted("Stages");
    static const char* const stages[] = {"1 Start", "2 Boss 1", "3 Stage 2", "4 Boss 2", "5 Stage 3", "6 Last boss"};
    for (uint32_t i = 0; i < 6; ++i) {
        if (i % 2) {
            ImGui::SameLine();
        }
        if (ImGui::Button(stages[i])) {
            self.warp_spot = i + 1;
            self.request = WARP;
        }
    }
    // Dev (opengw-dev): each button sends what typing the line does. "knob dev <verb>" is the host's dev verb (the logic's dev_verbs.json row, answered in
    // chat; refused when the run has no dev menu module); "knob <id> <value>" is a setting. No new send path: the one SendChat in Update.
    // Closed by default: open, the panel reaches down over the chat (playtest 11-30).
    if (ImGui::CollapsingHeader("Dev")) {
        struct DevButton {
            const char* label;
            const wchar_t* command;
            bool same_line;
        };
        static const DevButton dev[] = {
            {"God on", L"knob dev god true", false},
            {"God off", L"knob dev god false", true},
            {"Full heal", L"knob dev full_heal", false},
            {"Revive", L"knob dev revive", true},
            {"Kill target", L"knob dev kill target", false},
            {"Kill all foes", L"knob dev kill all", true},
            {"Go to target", L"knob dev tp_target", false},
            {"Spawn foes", L"knob dev spawn_group", true},
            {"+1000 XP", L"knob dev add_xp 1000", false},
            {"+10000 XP", L"knob dev add_xp 10000", true},
            {"+1000 gold", L"knob dev add_gold 1000", false},
            {"Area kit", L"knob dev area_kit", true},
            {"XP x1", L"knob run_xp_mult 1", false},
            {"x4", L"knob run_xp_mult 4", true},
            {"x10", L"knob run_xp_mult 10", true},
            {"Reset knobs", L"knob reset", false},
            {"List verbs", L"knob dev", true},
        };
        for (const auto& b : dev) {
            if (b.same_line) {
                ImGui::SameLine();
            }
            if (ImGui::Button(b.label)) {
                self.dev_command = b.command;
                self.request = DEV;
            }
        }
    }
    // Kit (author, 3 Dec): a button for each of the kit's own pieces, to look at them in the game. Each does what typing "/kit <line>"
    // does, on this client only: nothing is sent. Sample texts; the engine's own events fill the real ones.
    if (ImGui::CollapsingHeader("Kit")) {
        if (OpenGWKitDraw::Dir().empty()) {
            ImGui::TextDisabled("No kit folder beside the DLL:");
            ImGui::TextDisabled("nothing will show.");
        }
        struct KitButton {
            const char* label; // nullptr: a caption line (its text in `line`)
            const char* line;
            bool same_line;
        };
        static const KitButton kit[] = {
            {nullptr, "Toasts", false},
            {"Level up", "toast|label=Level up|title=Level 3|sub=New attribute points|tint=green", false},
            {"Skill", "toast|label=Skill learned|title=Sever Artery|sub=From a tome|tint=violet", true},
            {"Hero", "toast|label=Hero unlocked|title=Althea|sub=Waiting in the city|tint=steel", false},
            {"Loot", "toast|label=Rare drop|title=Fiery Dragon Sword|sub=On the ground|tint=ochre", true},
            {"Ally fallen", "toast|label=Ally fallen|title=Althea|sub=Revive her at a shrine|tint=wine", false},
            {nullptr, "Stage band", false},
            {"Stage cleared", "band|label=Stage cleared|title=Lakeside County|sub=The boss has fallen.|tint=green", false},
            {"Loop", "band|label=Loop 2 complete|title=Lakeside County|sub=The foes return stronger.|tint=wine", true},
            {nullptr, "Full screen", false},
            {"Act complete", "card|kicker=Act complete|title=Lakeside County|sub=The act is won. Rest now.|tint=ochre", false},
            {"Wipe", "wipe|title=All fall to me, in time.|sub=Rise. The act begins again.", true},
            {"Play the reel", "reel", false},
            {nullptr, "Dialog boxes", false},
            {"Plain", "dialog sample generic", false},
            {"Confirm", "dialog sample confirm", true},
            {"Paused", "dialog sample paused", true},
            {"Reaper", "dialog sample reaper", false},
            {"Cards", "dialog sample cards", true},
            {"Close", "dialog sample off", true},
            {"Kit boxes on", "dialog on", false},
            {"off", "dialog off", true},
            {nullptr, "Menus and tools", false},
            {"Run map", "map", false},
            {"Party sheet", "sheet", true},
            {"Cue workbench", "workbench", false},
            {"close", "workbench off", true},
            {"Director on", "director on", false},
            {"off", "director off", true},
        };
        int id = 0;
        for (const auto& b : kit) {
            if (!b.label) {
                ImGui::TextDisabled("%s", b.line);
                continue;
            }
            if (b.same_line) {
                ImGui::SameLine();
            }
            ImGui::PushID(id++);
            if (ImGui::Button(b.label)) {
                OpenGWKitDraw::Line(b.line);
            }
            ImGui::PopID();
        }
    }
    ImGui::Separator();
}
