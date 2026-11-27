#!/usr/bin/env python3
"""OpenGW Toolbox: source checks for what the native tests cannot compile (milestone). OpenGWControls.cpp needs GWCA and Windows,
so its order is checked in the source: in Update, the send (SendChat) comes after a fresh guard read that returns on failure
(`if (!OpenGWGuard::Recheck()) ... return`). Removing or moving that read turns this red.
And the guard's lock: no Log, GWToolbox or GW call while a std::lock_guard is held (rev C3a): those reach the game and the chat,
so the state is decided under the lock and the calls come after it is released.
Usage: sourcecheck.py [source root, default: the repo]  -> exit 0 when it holds, 1 otherwise."""
import re
import sys
from pathlib import Path


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
    src = strip_comments((root / "GWToolboxdll" / "OpenGW" / "OpenGWControls.cpp").read_text(encoding="utf-8", errors="replace"))
    m = re.search(r"void OpenGWControls::Update\(.*?\n}\n", src, flags=re.S)
    if not m:
        print("FAIL OpenGWControls::Update not found")
        return 1
    body = m.group(0)
    guard = re.search(r"if\s*\(\s*!\s*OpenGWGuard::Recheck\(\)\s*\)\s*\{?\s*return\s*;", body)
    send = body.find("SendChat")
    if send < 0:
        print("FAIL no SendChat in Update (the send moved: update this check with it)")
        return 1
    if not guard or guard.start() > send:
        print("FAIL the send is not preceded by `if (!OpenGWGuard::Recheck()) return;` in Update")
        return 1
    if src.count("SendChat") != 1:
        print(f"FAIL {src.count('SendChat')} SendChat calls in OpenGWControls.cpp: every send must sit behind the one Recheck in Update")
        return 1
    print("ok   the one send in OpenGWControls::Update follows a fresh guard read that returns on failure")

    # spec (spec-gate-146.md): the old drive input is gone. /drive moves the client's control to her (0x22): the camera, W, ground clicks and keys
    # 1-8 are hers natively, so the module takes no key, writes no camera and flags no hero; the Drive and Stop buttons send the typed command only.
    old = sorted(set(re.findall(r"\b(?:GW::PartyMgr::FlagHero|GW::UI::Keypress|GW::UI::Register(?:Keydown|Keyup)Callback|look_at_agent_id)\b", src)))
    bad = 0
    if old:
        print(f"FAIL the old drive input is still in OpenGWControls.cpp: {old} (spec: the 0x22 drive needs none)")
        bad += 1
    set_driven = body.find("driven = drive_target")
    if set_driven < 0 or not guard or guard.start() > set_driven:
        print("FAIL `driven = drive_target` is not after the guard read in Update (a drive must start only after a guarded /drive)")
        bad += 1
    restore = body.find("EndDrive()")
    if restore < 0 or not guard or restore > guard.start():
        print("FAIL Stop's EndDrive is not before the guard read in Update (rev R1: Stop gives the button back even when no send goes)")
        bad += 1
    if bad:
        return 1
    print("ok   Stop ends the drive locally before the guard read (with or without the send)")
    print("ok   no old drive input (FlagHero, Keypress, key callbacks, camera writes); a drive starts only after the guarded /drive")

    # regression test: the HUD's player number (CharContext) is written in HudFollow alone, which Update and Terminate call: never inside the
    # client's own 0x10000021 broadcast (the callback only records it), so the HUD rebuild never re-enters the broadcast.
    writes = [m.start() for m in re.finditer(r"player_number\s*=(?!=)", src)]
    hud = re.search(r"bool OpenGWControls::HudFollow\(.*?\n}\n", src, flags=re.S)
    if not writes or not hud or any(not (hud.start() <= w < hud.end()) for w in writes):
        print("FAIL the HUD's player_number is written outside HudFollow (or not at all): the 0x10000021 callback must only record it")
        return 1
    print("ok   the HUD's player number is written in HudFollow only (the client's broadcast only records it)")

    # CY fix 1: the skill bar child 0x74 and the 0x66 handler belong to the game VIEW, child 6 of the frame labelled "Game", not to "Game"
    # itself (CY take 1: neither variant ran). HudFollow's `game` must be that child; the bar is taken from it.
    body = hud.group(0)
    if not re.search(r'root\s*=\s*GW::UI::GetFrameByLabel\(L"Game"\)', body) \
            or not re.search(r"game\s*=\s*root\s*\?\s*GW::UI::GetChildFrame\(root,\s*GAME_VIEW\)", body) \
            or not re.search(r"bar\s*=\s*game\s*\?\s*GW::UI::GetChildFrame\(game,\s*GameView::SkillBar\)", body):
        print("FAIL HudFollow does not take the game view as child GAME_VIEW of \"Game\" (and the skill bar from that view)")
        return 1
    print("ok   HudFollow re-binds through the game view, child 6 of \"Game\" (the skill bar is its child 0x74)")

    # Final default (CY rerun): binds is the one re-bind. The HUD rebuild (0x66 pref 0x71) asserted on the switch back, so every frame
    # message the module sends is a bind (0x57 to the bar, 0x56 to the stat children), and there is no choice left to make in the window.
    sent = set(re.findall(r"SendFrameUIMessage\([^;]*?static_cast<GW::UI::UIMessage>\((\w+)\)", src))
    if sent != {"BIND_BAR_MSG", "BIND_STAT_MSG"} or "RadioButton" in src:
        print(f"FAIL the HUD re-bind is not binds alone: frame messages {sorted(sent)}, a choice in the window: {'RadioButton' in src}")
        return 1
    print("ok   the HUD re-binds with 0x57/0x56 alone (no 0x66/0x71 rebuild, no choice)")

    # spec: the five other HUD pieces were read; none has a plain bind (0x56 is an action on the weapon bar and the party row). Each is
    # listed in HUD_NOT_BOUND, and no listed child is ever in the bind list.
    controls_h = strip_comments((root / "GWToolboxdll" / "OpenGW" / "Controls.h").read_text(encoding="utf-8", errors="replace"))
    enum = re.search(r"namespace GameView \{\s*enum : uint32_t \{(.*?)\};", controls_h, flags=re.S)
    frame_map = {k: int(v) for k, v in re.findall(r"(\w+) = (\d+)", enum.group(1))} if enum else {}
    code = lambda tok: frame_map.get(tok.removeprefix("GameView::"), -1) if tok.startswith("GameView::") else int(tok, 0)
    listed = {code(x) for x in re.findall(r"\{(GameView::\w+|0x[0-9a-fA-F]+|\d+),\s*\"", controls_h)}
    stat = re.search(r"STAT_CHILDREN\[\]\s*=\s*\{([^}]*)\}", controls_h)
    bound = ({code(x) for x in re.findall(r"GameView::\w+|0x[0-9a-fA-F]+|\b\d+\b", stat.group(1))} if stat else set()) | {frame_map.get("SkillBar", -1)}
    pc7 = {119, 102, 129, 85, 126}
    if listed != pc7 or listed & bound or "HUD_NOT_BOUND" not in hud.group(0):
        print(f"FAIL spec: the five pieces {sorted(pc7)} must each be listed and logged, and never bound: listed {sorted(listed)}, bound {sorted(bound)}")
        return 1
    print("ok   spec: cast bar, party row, weapon bar, XP bar and target are listed, logged per switch, and none is in the bind list")

    # M3: the frame map is Py4GW Native's published "Live key codes under Game -> 6" (e2f5664), as is; our own ids that it duplicated are
    # gone: every HUD child the module names comes from the map (no number literal for a child of the game view).
    published = dict(Bundle=11, Chat=13, Compass=14, DamageMonitor=15, StClock=16, Friends=32, MapWindow=42, PartyMinions=48, Effects=77,
                     District=78, DnStat=79, InputGuide=82, LevelProgress=85, MissionProgress=90, MissionStatus=91, Party=102, PartyMission=103,
                     NpcDialogue1=107, NpcDialogue2=108, Blurb=109, Hint=110, NotifyText=111, SkillBar=116, SkillMonitor=117, SkillUpkeep=118,
                     SkillWarmup=119, StatEnergy=123, StatHealth=124, StartMenuBar=125, Target=126, TaskTracker=127, BtnTrade=128, WeaponBar=129)
    raw_children = re.findall(r"GetChildFrame\(\s*(?:game|bar)\s*,\s*(0x[0-9a-fA-F]+|\d+)", src)
    raw_lists = re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", (stat.group(1) if stat else "") + " ".join(re.findall(r"\{([^,{}]+),\s*\"", controls_h)))
    if frame_map != published or raw_children or raw_lists or re.search(r"\bBAR_CHILD\b|\bGAME_VIEW_CHILD\b", src + controls_h):
        print(f"FAIL M3: the frame map is not Py4GW Native's as published, or our own child ids are still used: map diff "
              f"{sorted(set(frame_map.items()) ^ set(published.items()))}, raw child ids {raw_children + raw_lists}")
        return 1
    print("ok   M3: the game view's frame map is Py4GW Native's (33 codes, as published), and every HUD child is named from it")

    # The Toolbox log flushes each line, so a client assert keeps every line before it (CY take 1 lost its tail).
    logger = strip_comments((root / "GWToolboxdll" / "Logger.cpp").read_text(encoding="utf-8", errors="replace"))
    emit = re.search(r"void Emit\(const std::string& line\)\s*\{.*?\n    \}\n", logger, flags=re.S)
    if not emit or not re.search(r"fputs\(line\.c_str\(\), logfile2\);\s*Log::FlushFile\(\);", emit.group(0)):
        print("FAIL Logger.cpp Emit does not flush after writing each line (a crash loses the log tail)")
        return 1
    print("ok   each log line is flushed as it is written")

    # The body follow is dropped (gate 5, jobs/ck-drive-follow-rootcause.md): a walk of the player's body (0x3E) walked OT's copy while the
    # client's body stayed, and the copy went through a portal. Nothing in the module walks the player.
    if re.search(r"\bAgents::Move\(", src):
        print("FAIL OpenGWControls.cpp calls GW::Agents::Move: the body follow is dropped (gate 5: a 0x3E walks OT's copy, not the client's body)")
        return 1
    print("ok   no GW::Agents::Move in OpenGWControls.cpp: the module never walks the player's body")

    bad = 0
    for name in ("OpenGWGuard.cpp", "OpenGWControls.cpp"):
        text = strip_comments((root / "GWToolboxdll" / "OpenGW" / name).read_text(encoding="utf-8", errors="replace"))
        for m in re.finditer(r"std::lock_guard", text):
            scope = lock_scope(text, m.start())
            calls = re.findall(r"\b(?:Log|GWToolbox|GW)::\w+", scope)
            if calls:
                bad += 1
                print(f"FAIL {name}: a lock held across {sorted(set(calls))}: decide under the lock, release it, then call out")
    if bad:
        return 1
    print("ok   no Log, GWToolbox or GW call inside any lock scope (OpenGWGuard.cpp, OpenGWControls.cpp)")

    # spec (rev ask b): the offline choke itself. Each request path opens with an OPENGW_OFFLINE block that ends the call before the
    # network (a return in the block, or the network call only in its #else), and both targets compile with OPENGW_OFFLINE.
    bad = 0
    for rel, sig, net in CHOKES:
        text = strip_comments((root / rel).read_text(encoding="utf-8", errors="replace"))
        m = re.search(re.escape(sig) + r".*?\n}\n", text, flags=re.S)
        body = m.group(0) if m else ""
        first = body.find("{")
        lines = [ln.strip() for ln in body[first + 1:].splitlines() if ln.strip()] if m else []
        at = lines.index("#ifdef OPENGW_OFFLINE") if "#ifdef OPENGW_OFFLINE" in lines else -1
        ok = at >= 0 and not any(net in ln for ln in lines[:at])
        if ok:
            block = []
            for ln in lines[at + 1:]:
                if ln.startswith(("#else", "#endif")):
                    tail = ln
                    break
                block.append(ln)
            else:
                tail = ""
            ok = any(ln.startswith("return") for ln in block) or (tail == "#else" and not any(net in ln for ln in block))
        if not ok:
            bad += 1
            print(f"FAIL {rel} {sig}: no OPENGW_OFFLINE block that ends the call before {net}")
    for rel, line in DEFINES:
        if line not in (root / rel).read_text(encoding="utf-8", errors="replace"):
            bad += 1
            print(f"FAIL {rel}: `{line}` is missing (the choke would compile out)")
    if bad:
        return 1
    print(f"ok   the offline choke: {len(CHOKES)} request paths end under OPENGW_OFFLINE, and both targets define it")
    print("PASS")
    return 0


CHOKES = [  # (file, function signature, the network call it must not reach)
    ("RestClient/RestClient.cpp", "void RestClient::Execute()", "Perform"),
    ("RestClient/RestClient.cpp", "unsigned long __stdcall AsyncRestClient::ThreadProc(void* param)", "Perform"),
    ("GWToolboxdll/Utils/ThreadedWebSocket.cpp", "void ThreadedWebSocket::Connect()", "EnsureThreadRunning"),
    ("GWToolboxdll/Utils/ThreadedWebSocket.cpp", "bool ThreadedWebSocket::Send(std::string payload)", "EnsureThreadRunning"),
    ("GWToolboxdll/Modules/Resources.cpp", "bool Resources::Download(const std::string& url, std::string& response, int& statusCode)", "RestClient"),
    ("GWToolboxdll/Modules/Resources.cpp", "bool Resources::Post(const std::string& url, const std::string& payload, std::string& response)", "RestClient"),
]
DEFINES = [
    ("RestClient/CMakeLists.txt", "target_compile_definitions(RestClient PRIVATE OPENGW_OFFLINE)"),
    ("GWToolboxdll/CMakeLists.txt", "target_compile_definitions(GWToolboxdll PRIVATE OPENGW_OFFLINE)"),
]


def lock_scope(text, start):
    """The text from a std::lock_guard to the end of the block that holds it: where the lock is released."""
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            if depth == 0:
                return text[start:i]
            depth -= 1
    return text[start:]


if __name__ == "__main__":
    sys.exit(main())
