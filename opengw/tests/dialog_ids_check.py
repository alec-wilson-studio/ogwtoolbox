#!/usr/bin/env python3
"""OpenGW Toolbox: the dialog layouts' button ids are ONE set of values in two repos. GWToolboxdll/OpenGW/DialogRules.h names each
constant with the engine key it is (a trailing comment); this reads the engine's bridge constants
(opengw/godot/modules/bridge/constants.json) and fails when a value differs, a key is gone, or the header has a constant with no key.
Usage: dialog_ids_check.py <engine constants.json> [fork root]  -> exit 0 when all are equal."""
import json
import re
import sys
from pathlib import Path


def find_key(node, key):
    if isinstance(node, dict):
        if key in node:
            return node[key]
        node = list(node.values())
    if isinstance(node, list):
        for v in node:
            found = find_key(v, key)
            if found is not None:
                return found
    return None


def walk(node, path):
    for part in re.findall(r"[A-Za-z_]+|\[\d+\]", path):
        node = node[int(part[1:-1])] if part[0] == "[" else node[part]
    return node


def main():
    if len(sys.argv) < 2 or not sys.argv[1]:
        print("FAIL no engine constants.json given")
        return 1
    constants = Path(sys.argv[1])
    root = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[2]
    if not constants.is_file():
        print(f"FAIL the engine constants file is missing: {constants}")
        return 1
    data = json.loads(constants.read_text(encoding="utf-8"))
    bridge = None  # the one table that holds the bridge's rows: the dict with pause_resume_id in it
    stack = [data]
    while stack and bridge is None:
        node = stack.pop()
        if isinstance(node, dict):
            if "pause_resume_id" in node:
                bridge = node
            stack.extend(node.values())
        elif isinstance(node, list):
            stack.extend(node)
    if bridge is None:
        print(f"FAIL no pause_resume_id in {constants}")
        return 1
    header = (root / "GWToolboxdll/OpenGW/DialogRules.h").read_text(encoding="utf-8")
    gen_path = root / "GWToolboxdll/OpenGW/DialogIds.generated.h"
    ids_src = gen_path.read_text(encoding="utf-8") if gen_path.is_file() else header
    rows = re.findall(r"constexpr uint32_t (\w+) = (\d+)u?; +// ([\w.\[\]]+)\n", ids_src)
    bad = 0
    if len(rows) < 17:
        print(f"FAIL only {len(rows)} keyed constants read from DialogIds.generated.h/DialogRules.h (17 expected)")
        bad += 1
    for name, value, key in rows:
        try:
            engine = walk(bridge, key)
        except (KeyError, IndexError, TypeError):
            print(f"FAIL {name}: the engine has no {key}")
            bad += 1
            continue
        if int(engine) != int(value):
            print(f"FAIL {name} = {value}, the engine's {key} = {engine}")
            bad += 1
    hub = bridge["hub"]["reaper"]
    texts = {"STAGE_PREFIX": hub["choice"]["text"].replace("%s", ""), "STAGE_LEAD": hub["choice"]["lead_text"].split("%s")[1]}
    for name, engine in texts.items():
        m = re.search(r'constexpr const char\* %s = "([^"]*)";' % name, header)
        if not m or m.group(1) != engine:
            print(f"FAIL {name} = {m.group(1) if m else None!r}, the engine's text has {engine!r}")
            bad += 1
    if "base + 128 +" not in bridge["hero_pick"].get("note", "") or not re.search(r"HERO_LEAVE = 128\b", header):
        print("FAIL the hero Leave offset: hero_pick.note no longer says base + 128, or the header's HERO_LEAVE is not 128")
        bad += 1
    print(f"dialog_ids_check: {len(rows)} ids and {len(texts)} texts against {constants.name}: {'equal' if not bad else str(bad) + ' FAIL'}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
