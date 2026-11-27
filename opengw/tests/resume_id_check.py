#!/usr/bin/env python3
"""OpenGW Toolbox: the Paused box's Resume id is ONE value in two repos. The engine's bridge constant pause_resume_id
(opengw/godot/modules/bridge/constants.json) names the button of the box it opens; the fork reads that box by
PAUSE_RESUME_DIALOG_ID (GWToolboxdll/OpenGW/Controls.h). Unequal, the Toolbox label falls back to the clock (3.5 s late).
Usage: resume_id_check.py <engine constants.json> [fork root]  -> exit 0 when equal; 1 when unequal, or the file or key is missing."""
import json
import re
import sys
from pathlib import Path


def find_key(node, key):
    if isinstance(node, dict):
        if key in node:
            return node[key]
        for v in node.values():
            found = find_key(v, key)
            if found is not None:
                return found
    elif isinstance(node, list):
        for v in node:
            found = find_key(v, key)
            if found is not None:
                return found
    return None


def main():
    if len(sys.argv) < 2 or not sys.argv[1]:
        print("FAIL no engine constants.json given (usage: resume_id_check.py <engine constants.json> [fork root])")
        return 1
    constants = Path(sys.argv[1])
    root = Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).resolve().parents[2]
    if not constants.is_file():
        print(f"FAIL the engine constants file is missing: {constants}")
        return 1
    engine = find_key(json.loads(constants.read_text(encoding="utf-8")), "pause_resume_id")
    if engine is None:
        print(f"FAIL no pause_resume_id in {constants}")
        return 1
    header = (root / "GWToolboxdll" / "OpenGW" / "Controls.h").read_text(encoding="utf-8")
    m = re.search(r"PAUSE_RESUME_DIALOG_ID\s*=\s*(\d+)u?\s*;", header)
    if not m:
        print("FAIL no PAUSE_RESUME_DIALOG_ID in Controls.h")
        return 1
    fork = int(m.group(1))
    if int(engine) != fork:
        print(f"FAIL the Resume id differs: engine pause_resume_id {engine}, fork PAUSE_RESUME_DIALOG_ID {fork}")
        return 1
    print(f"ok   the Resume id is one value: engine pause_resume_id = fork PAUSE_RESUME_DIALOG_ID = {fork}")
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
