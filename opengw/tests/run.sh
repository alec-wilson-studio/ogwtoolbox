#!/usr/bin/env bash
# OpenGW Toolbox tests (milestone), native, no game: the guard's three outcomes and the registered set, each with a mutant
# that must go red. Usage: opengw/tests/run.sh <engine opengw/godot/modules/bridge/constants.json>
# (the Paused box's Resume id is one value in both repos: the run FAILS without the engine file).
set -u
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
constants=${1:-}
tmp=$(mktemp -d)
trap 'rm -r "$tmp"' EXIT
rc=0

echo "== guard_test"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/guard_test.cpp" -o "$tmp/guard_test" && "$tmp/guard_test" || rc=1

echo "== guard_test, mutant: NO_6112 terminates (must FAIL)"
mkdir -p "$tmp/mut/OpenGW"
sed 's/return Action::Inert;/return Action::Terminate;/' "$root/GWToolboxdll/OpenGW/Guard.h" > "$tmp/mut/OpenGW/Guard.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/guard_test.cpp" -o "$tmp/guard_mut" && "$tmp/guard_mut" > "$tmp/guard_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/guard_mut.out"; echo "mutant red, as it must be"
fi

echo "== controls_test"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/controls_test.cpp" -o "$tmp/controls_test" && "$tmp/controls_test" || rc=1

echo "== controls_test, mutant: Toolbox's delta taken as ms (must FAIL)"
sed 's/return toolbox_delta_s \* 1000.f;/return toolbox_delta_s;/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/mut/OpenGW/Controls.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/controls_test.cpp" -o "$tmp/controls_mut" && "$tmp/controls_mut" > "$tmp/controls_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/controls_mut.out"; echo "mutant red, as it must be"
fi

echo "== controls_test, mutant: the label from the clock alone (the lag 3.5 s lag; must FAIL)"
sed 's/return box_open || clock_stalled;/return clock_stalled;/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/mut/OpenGW/Controls.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/controls_test.cpp" -o "$tmp/controls_mut2" && "$tmp/controls_mut2" > "$tmp/controls_mut2.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/controls_mut2.out"; echo "mutant red, as it must be"
fi

echo "== controls_test, mutant: literal names only (gate take 1, no button; must FAIL)"
sed 's/if (!enc || !\*enc) {/if (!enc || *enc != 0x108) {/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/mut/OpenGW/Controls.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/controls_test.cpp" -o "$tmp/controls_mut5" && "$tmp/controls_mut5" > "$tmp/controls_mut5.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/controls_mut5.out"; echo "mutant red, as it must be"
fi

echo "== controls_test, mutant: the HUD's home taken afresh at every switch (regression test; must FAIL)"
sed 's/return {true, home == NO_PLAYER ? now : home};/return {true, now};/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/mut/OpenGW/Controls.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/controls_test.cpp" -o "$tmp/controls_mut6" && "$tmp/controls_mut6" > "$tmp/controls_mut6.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/controls_mut6.out"; echo "mutant red, as it must be"
fi

echo "== kit_test"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/kit_test.cpp" -o "$tmp/kit_test" && "$tmp/kit_test" || rc=1

echo "== kit_test, mutant: any chat literal taken as a cue (the player's chat would vanish; must FAIL)"
sed 's/return text.rfind("#kit|", 0) == 0 \&\& /return /' "$root/GWToolboxdll/OpenGW/Kit.h" > "$tmp/mut/OpenGW/Kit.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/kit_test.cpp" -o "$tmp/kit_mut" && "$tmp/kit_mut" > "$tmp/kit_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/kit_mut.out"; echo "mutant red, as it must be"
fi

echo "== cueline_test (the cue workbench's lines, director mode's keys)"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/cueline_test.cpp" -o "$tmp/cueline_test" && "$tmp/cueline_test" || rc=1

echo "== cueline_test, mutant: a key at its default written anyway (a pasted cue would not be the short line; must FAIL)"
sed 's/if (!SameValue(key, value, key.def)) line += /line += /' "$root/GWToolboxdll/OpenGW/KitCueLine.h" > "$tmp/mut/OpenGW/KitCueLine.h"
cp "$root/GWToolboxdll/OpenGW/Kit.h" "$tmp/mut/OpenGW/Kit.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/cueline_test.cpp" -o "$tmp/cueline_mut" && "$tmp/cueline_mut" > "$tmp/cueline_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep -m3 FAIL "$tmp/cueline_mut.out"; echo "mutant red, as it must be"
fi

echo "== menus_test"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/menus_test.cpp" -o "$tmp/menus_test" && "$tmp/menus_test" "$root/opengw/kit/menus.txt" || rc=1

echo "== menus_test, mutant: the party's size not held to what the maps allow (must FAIL)"
cp "$root/GWToolboxdll/OpenGW/Kit.h" "$tmp/mut/OpenGW/"
sed 's/if (m.party.members.size() >= static_cast<size_t>(m.party.max)) return fail(/if (false) return fail(/' "$root/GWToolboxdll/OpenGW/KitMenus.h" > "$tmp/mut/OpenGW/KitMenus.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/menus_test.cpp" -o "$tmp/menus_mut" && "$tmp/menus_mut" "$root/opengw/kit/menus.txt" > "$tmp/menus_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/menus_mut.out"; echo "mutant red, as it must be"
fi

echo "== menus_test, mutant: asking for the other menu leaves both open (must FAIL)"
sed 's/return open == asked ? Menu::None : asked;/return open == Menu::None ? asked : open;/' "$root/GWToolboxdll/OpenGW/KitMenus.h" > "$tmp/mut/OpenGW/KitMenus.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/menus_test.cpp" -o "$tmp/menus_mut2" && "$tmp/menus_mut2" "$root/opengw/kit/menus.txt" > "$tmp/menus_mut2.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/menus_mut2.out"; echo "mutant red, as it must be"
fi

echo "== sourcecheck"
python3 -I "$here/sourcecheck.py" "$root" || rc=1

echo "== sourcecheck, mutant: the HUD looked for under \"Game\" itself (CY take 1; must FAIL)"
mkdir -p "$tmp/srcv/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srcv/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcv/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcv/GWToolboxdll/OpenGW/"
sed 's/GW::UI::GetChildFrame(root, GAME_VIEW)/root/' "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srcv/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcv"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the HUD rebuild sent again beside the binds (CY final default; must FAIL)"
mkdir -p "$tmp/srcd/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srcd/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcd/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcd/GWToolboxdll/OpenGW/"
sed 's/^    const auto as_wparam = .*/&\n    uint32_t pref[2] = {0x71, 0};\n    GW::UI::SendFrameUIMessage(game, static_cast<GW::UI::UIMessage>(GAME_PREF_MSG), pref);/' \
    "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srcd/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcd"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the per-line log flush removed (must FAIL)"
mkdir -p "$tmp/srcf/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" "$tmp/srcf/GWToolboxdll/OpenGW/"
grep -v 'Log::FlushFile(); // each line' "$root/GWToolboxdll/Logger.cpp" > "$tmp/srcf/GWToolboxdll/Logger.cpp"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcf/GWToolboxdll/OpenGW/"
if python3 -I "$here/sourcecheck.py" "$tmp/srcf"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the weapon bar added to the binds (spec: its 0x56 swaps the set; must FAIL)"
mkdir -p "$tmp/srcw/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" "$tmp/srcw/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcw/GWToolboxdll/"
sed 's/GameView::SkillUpkeep};/GameView::SkillUpkeep, GameView::WeaponBar};/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/srcw/GWToolboxdll/OpenGW/Controls.h"
if python3 -I "$here/sourcecheck.py" "$tmp/srcw"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: our own raw id for Target back in place of the map's name (M3; must FAIL)"
mkdir -p "$tmp/srcm/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" "$tmp/srcm/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcm/GWToolboxdll/"
sed 's/{GameView::Target, "Target"/{126, "Target"/' "$root/GWToolboxdll/OpenGW/Controls.h" > "$tmp/srcm/GWToolboxdll/OpenGW/Controls.h"
if python3 -I "$here/sourcecheck.py" "$tmp/srcm"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the Recheck before the send removed (must FAIL)"
mkdir -p "$tmp/srcc/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srcc/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcc/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcc/GWToolboxdll/OpenGW/"
grep -v 'OpenGWGuard::Recheck()' "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srcc/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcc"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: Stop ends the drive only after the send (rev R1 m2; must FAIL)"
mkdir -p "$tmp/srcr/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srcr/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcr/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcr/GWToolboxdll/OpenGW/"
grep -v 'EndDrive(); // local, sends nothing' "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srcr/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcr"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the old drive's W-to-flag walk back (spec; must FAIL)"
mkdir -p "$tmp/srcp/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srcp/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcp/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcp/GWToolboxdll/OpenGW/"
sed 's/^        EndDrive();$/        EndDrive();\n        GW::PartyMgr::FlagHero(1, GW::GamePos(0.f, 0.f, 0));/' \
    "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srcp/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcp"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: the HUD number written inside the client's broadcast (regression test; must FAIL)"
mkdir -p "$tmp/srch/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" "$tmp/srch/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srch/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srch/GWToolboxdll/OpenGW/"
sed 's/^        Instance().hud_want = /        GW::GetCharContext()->player_number = /' "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" > "$tmp/srch/GWToolboxdll/OpenGW/OpenGWControls.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srch"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: a log call inside the guard's lock (rev C3a; must FAIL)"
mkdir -p "$tmp/srcl/GWToolboxdll/OpenGW"
cp "$root/GWToolboxdll/OpenGW/OpenGWControls.cpp" "$tmp/srcl/GWToolboxdll/OpenGW/"
cp "$root/GWToolboxdll/Logger.cpp" "$tmp/srcl/GWToolboxdll/"
cp "$root/GWToolboxdll/OpenGW/Controls.h" "$tmp/srcl/GWToolboxdll/OpenGW/"
sed 's/            if (terminate) closed = true;/            if (terminate) closed = true;\n            Log::FlushFile();/' \
    "$root/GWToolboxdll/OpenGW/OpenGWGuard.cpp" > "$tmp/srcl/GWToolboxdll/OpenGW/OpenGWGuard.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srcl"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== resume_id_check (engine $constants)"
python3 -I "$here/resume_id_check.py" "$constants" "$root" || rc=1

echo "== resume_id_check, mutant: the engine's id changed (must FAIL)"
if [ -f "$constants" ]; then
    sed 's/"pause_resume_id": [0-9]*/"pause_resume_id": 4000000002/' "$constants" > "$tmp/constants_mut.json"
    if python3 -I "$here/resume_id_check.py" "$tmp/constants_mut.json" "$root"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi
else
    echo "skipped: no engine constants file (the check above already FAILED the run)"
fi

echo "== resume_id_check, mutant: the engine file missing (must FAIL)"
if python3 -I "$here/resume_id_check.py" "$tmp/no-such-constants.json" "$root"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: RestClient::Execute's offline return dropped (rev ask b; must FAIL)"
mkdir -p "$tmp/srco"; cp -r "$root/GWToolboxdll" "$root/RestClient" "$tmp/srco/"
python3 -I -c 'import sys; p = sys.argv[1]; s = open(p).read(); a = "#ifdef OPENGW_OFFLINE\n    // OpenGW: no network in the binary; every request fails here, before WinHTTP (also covers modules that skip Resources).\n    m_Status = ResponseStatus::Error;\n    return;\n#endif\n"; assert s.count(a) == 1; open(p, "w").write(s.replace(a, ""))' "$tmp/srco/RestClient/RestClient.cpp"
if python3 -I "$here/sourcecheck.py" "$tmp/srco"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== sourcecheck, mutant: RestClient's OPENGW_OFFLINE definition dropped (must FAIL)"
sed -i '/target_compile_definitions(RestClient PRIVATE OPENGW_OFFLINE)/d' "$tmp/srco/RestClient/CMakeLists.txt"
cp "$root/RestClient/RestClient.cpp" "$tmp/srco/RestClient/"
if python3 -I "$here/sourcecheck.py" "$tmp/srco"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== registered_set, mutant: DiscordModule registered again (must FAIL)"
mkdir -p "$tmp/srcdc/GWToolboxdll/Modules"
sed 's/^        \/\/ OpenGW out: DiscordModule,.*$/        DiscordModule::Instance(),/' "$root/GWToolboxdll/Modules/ToolboxSettings.cpp" > "$tmp/srcdc/GWToolboxdll/Modules/ToolboxSettings.cpp"
cp "$root/GWToolboxdll/GWToolbox.cpp" "$tmp/srcdc/GWToolboxdll/"
if python3 -I "$here/registered_set.py" "$tmp/srcdc"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== registered_set"
python3 -I "$here/registered_set.py" "$root" || rc=1

echo "== registered_set, mutant: Updater registered again (must FAIL)"
mkdir -p "$tmp/src/GWToolboxdll/Modules"
sed 's/^    ToggleModule(ChatCommands::Instance());/    ToggleModule(Updater::Instance());\n    ToggleModule(ChatCommands::Instance());/' \
    "$root/GWToolboxdll/GWToolbox.cpp" > "$tmp/src/GWToolboxdll/GWToolbox.cpp"
cp "$root/GWToolboxdll/Modules/ToolboxSettings.cpp" "$tmp/src/GWToolboxdll/Modules/"
if python3 -I "$here/registered_set.py" "$tmp/src"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== registered_set, mutant: TradeWindow registered again (must FAIL)"
sed 's/^        \/\/ OpenGW out: TradeWindow,.*$/        TradeWindow::Instance(),/' \
    "$root/GWToolboxdll/Modules/ToolboxSettings.cpp" > "$tmp/src/GWToolboxdll/Modules/ToolboxSettings.cpp"
cp "$root/GWToolboxdll/GWToolbox.cpp" "$tmp/src/GWToolboxdll/"
if python3 -I "$here/registered_set.py" "$tmp/src"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi

echo "== dialog_test (the dialog layouts' id rules)"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll" "$here/dialog_test.cpp" -o "$tmp/dialog_test" && "$tmp/dialog_test" || rc=1

echo "== dialog_test, mutant: any two buttons with a Close taken as a confirm (the hero box would lose its layout; must FAIL)"
cp "$root/GWToolboxdll/OpenGW/DialogIds.generated.h" "$tmp/mut/OpenGW/DialogIds.generated.h"
sed 's/if (picks == 1 \&\& shrine == 1 \&\& close <= 1) return Layout::Confirm;/if (picks == 1 \&\& close <= 1) return Layout::Confirm;/' "$root/GWToolboxdll/OpenGW/DialogRules.h" > "$tmp/mut/OpenGW/DialogRules.h"
if c++ -std=c++23 -I"$tmp/mut" "$here/dialog_test.cpp" -o "$tmp/dialog_mut" && "$tmp/dialog_mut" > "$tmp/dialog_mut.out"; then
    echo "MUTANT SURVIVED"; rc=1
else
    grep FAIL "$tmp/dialog_mut.out"; echo "mutant red, as it must be"
fi

echo "== dialog_ids_check (engine $constants)"
python3 -I "$here/dialog_ids_check.py" "$constants" "$root" || rc=1

echo "== dialog_ids_check, mutant: the engine's shrine base moved (must FAIL)"
if [ -f "$constants" ]; then
    sed 's/"range": 300, "base": 640,/"range": 300, "base": 641,/' "$constants" > "$tmp/constants_dlg.json"
    if python3 -I "$here/dialog_ids_check.py" "$tmp/constants_dlg.json" "$root"; then echo "MUTANT SURVIVED"; rc=1; else echo "mutant red, as it must be"; fi
else
    echo "skipped: no engine constants file (the check above already FAILED the run)"
fi

echo "== decoder_test (the logger's MessageDecoder.h, the engine plugin's own test)"
c++ -std=c++23 -Wall -Werror -I"$root/GWToolboxdll/OpenGW" "$here/decoder_test.cpp" -o "$tmp/decoder_test" && "$tmp/decoder_test" || rc=1

bash "$here/make_kit_test.sh" "$tmp/makekit" || rc=1 # opengw/tools/make-kit.sh: the real kit builds, three mutants do not
echo "== all: $([ $rc = 0 ] && echo PASS || echo FAIL)"
exit $rc
