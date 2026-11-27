#!/usr/bin/env python3
"""OpenGW Toolbox: the registered-set test (milestone, widened by spec). The modules Toolbox registers must equal the agreed set,
so a rebase that brings a module back (or a hand edit that adds one) turns this red. It reads the two places modules are registered:
GWToolbox.cpp's core list (UpdateInitialising) and ToolboxSettings.cpp (the optional list and LoadModules' direct toggles).

WHY THE SET IS A SAFETY CHECK, not tidiness: OPENGW_OFFLINE chokes Resources' request paths, RestClient (Execute, ExecuteAsync)
and ThreadedWebSocket. A few modules carry their own sockets outside that choke (IRC.cpp/Twitch, Teamspeak 3 and 5, Discord's SDK, PartyBroadcast,
Trade and PartySearch over easywsclient). They stay in the tree, unregistered (NEVER below), and THIS TEST keeps them out:
registering one brings network back into the binary's running code. Updater stays out because it would replace the fork's DLL.

Usage: registered_set.py [source root, default: the repo]  -> exit 0 when equal, 1 otherwise."""
import re
import sys
from pathlib import Path

# The agreed set. milestone (jobs/read-toolbox-fork.md DESIGN) trimmed Toolbox to a few modules; spec (author, 11-12: "everything in
# gwtoolbox++ that would be useful for grenths gauntlet ... if you're not sure if it would work, include it") brings back every
# upstream 8.34 module except NEVER. Change it only with a decision on record.
AGREED_CORE = {
    "CrashHandler", "Resources", "ToolboxTheme", "ItemDescriptionHandler", "ToolboxSettings", "MainWindow", "DialogModule",
    "GwDatModule", "ChatCommands", "TransmoModule", "GameSettings", "ChatSettings", "InventoryManager", "HallOfMonumentsModule",
    "SettingsWindow",
    "OpenGWControls",  # ours (milestone step 2): the demo's Pause and Drive, drawn in the main window
    "OpenGWCharModel", # ours (csm): character select hero bodies from charmodels.txt
    "OpenGWLogger",    # ours (spec): the PassiveLogger, built in
    "OpenGWLayout",  # ours: a playtest starts with a small compass, no weapon-set bar, the bags closed
    "OpenGWPointer",  # ours: the pointer stays put while the camera is turned
    "OpenGWPartyBar",  # ours: Pillars-style Party Portraits bar with native GmDoll busts + Active Pause
    "OpenGWTomeBook",  # ours: Storybook-style 3-skill Tome picker
    "OpenGWKit",       # ours (author 12-02: "commit it and build the event feed"): the kit player, no network of its own
}
AGREED_OPTIONAL = {
    "AccountInventoryWindow", "ActiveQuestWidget", "AlcoholWidget", "ArmoryWindow", "AudioSettings", "BackupModule", "BondsWidget",
    "BountyKillTrackerWidget", "BuildsWindow", "CameraUnlockModule", "CartographerWidget", "ChatFilter", "ClockWidget",
    "CodeOptimiserModule", "CompletionWindow", "DailyQuests", "DangerRingsModule", "DistanceWidget", "DoorMonitorWindow",
    "DropTrackerWindow", "DupingWindow", "EffectsMonitorWidget", "EnemyWindow", "ExploitableCorpseWidget",
    "ExtraWeaponSets",  # behind #if 0 upstream, so never built in; listed because the parser ignores the preprocessor
    "FpsFix", "FriendListWindow", "GWMarketWindow", "GameWorldRenderer", "GamepadModule", "GuildWarsSettingsModule", "HealthWidget",
    "HeroBuildsWindow", "HintsModule", "HotkeysWindow", "InfoWindow", "InventoryOverlayWidget", "InventorySorting", "ItemDrops",
    "ItemTooltipModule", "KeyboardLanguageFix", "LatencyWidget", "LoginModule", "LootBeaconsModule", "MaterialsWindow", "Minimap",
    "MissionMapWidget", "MouseFix", "NotePadWindow",
    "Obfuscator",  # behind USE_OBFUSCATOR, as upstream
    "ObjectiveTimerWindow", "ObserverExportWindow", "ObserverModule", "ObserverPartyWindow", "ObserverPlayerWindow",
    "ObserverTargetWindow", "PacketLoggerWindow", "PartyDamage", "PartyStatisticsWindow", "PartyWindowModule", "PathfindingWindow",
    "PconsWindow", "PerformanceWindow", "PlaystyleRestrictionsWindow", "PriceCheckerModule", "QuestModule", "RerollWindow",
    "ResignLogModule", "RiverModule", "SkillListingWindow", "SkillMonitorWidget", "SkillRangeRingsModule", "SkillbarWidget",
    "SplashScreenModule", "StringDecoderWindow", "TargetInfoWindow", "TexmodModule", "TextToSpeechModule", "TimerWidget",
    "TitleTrackerWidget", "ToastNotifications", "TravelWindow", "VanquishMapOverlayWidget", "VanquishWidget", "VendorFix",
    "WeatherModule", "WorldMapWidget",
}
# Never registered: network outside the choke, MMO-only, or would replace our DLL. Checked separately so the reason is printed.
NEVER = {
    "Updater": "would replace the fork's DLL",
    "TwitchModule": "own sockets (IRC.cpp)", "TeamspeakModule": "own sockets", "Teamspeak5Module": "own sockets",
    "DiscordModule": "Discord SDK: the local app publishes presence online (rev ask a)",
    "PartyBroadcast": "own websocket", "TradeWindow": "own websocket", "PartySearchWindow": "own websocket",
}

INSTANCE = re.compile(r"\b([A-Z][A-Za-z0-9]+)::Instance\(\)")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def core_modules(gwtoolbox_cpp):
    body = strip_comments(gwtoolbox_cpp)
    m = re.search(r"void GWToolbox::UpdateInitialising\(.*?\n}\n", body, flags=re.S)
    if not m:
        sys.exit("registered_set: GWToolbox::UpdateInitialising not found")
    return {name for name in re.findall(r"ToggleModule\(\s*([A-Za-z0-9]+)::Instance\(\)", m.group(0))}


def optional_modules(settings_cpp):
    body = strip_comments(settings_cpp)
    found = set()
    m = re.search(r"optional_modules\s*=\s*\{(.*?)\n\s*\};", body, flags=re.S)
    if not m:
        sys.exit("registered_set: ToolboxSettings optional_modules not found")
    # Preprocessor-guarded entries count too: a module behind #ifdef _DEBUG is still registered in that build.
    found |= set(INSTANCE.findall(m.group(1)))
    m = re.search(r"void ToolboxSettings::LoadModules\(.*?\n}\n", body, flags=re.S)
    if not m:
        sys.exit("registered_set: ToolboxSettings::LoadModules not found")
    found |= set(re.findall(r"ToggleModule\(\s*([A-Za-z0-9]+)::Instance\(\)", m.group(0)))
    return found


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
    dll = root / "GWToolboxdll"
    core = core_modules((dll / "GWToolbox.cpp").read_text(encoding="utf-8", errors="replace"))
    optional = optional_modules((dll / "Modules" / "ToolboxSettings.cpp").read_text(encoding="utf-8", errors="replace"))
    bad = False
    for name in sorted((core | optional) & NEVER.keys()):
        bad = True
        print(f"FAIL never: {name} is registered ({NEVER[name]})")
    for label, got, agreed in (("core", core, AGREED_CORE), ("optional", optional, AGREED_OPTIONAL)):
        extra, missing = sorted(got - agreed), sorted(agreed - got)
        if extra or missing:
            bad = True
            print(f"FAIL {label}: registered but not agreed {extra}; agreed but not registered {missing}")
        else:
            print(f"ok   {label}: {len(got)} modules, as agreed")
    print("FAIL" if bad else "PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
