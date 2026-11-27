#!/usr/bin/env python3
"""Checks a built kit folder (make-kit.sh runs it; it also runs alone on any kit folder).

Usage: python3 -I kitcheck.py <kit dir> [--source <GWToolboxdll/OpenGW>] [--kind <name>]... [--drop-packs]
  --source      the fork's OpenGW source folder: every `kind == "<name>"` in its .cpp/.h is a known cue kind
  --kind        one more known kind (repeatable), for a kind the source names some other way
  --drop-packs  after the packs are checked, delete every pack (.zip/.tpf) from the folder (a kit with no gMod.dll)
Prints one line per problem and exits 1 if there is any.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
import zlib

MAX_FILE = 8 * 1024 * 1024
MAX_TOTAL = 60 * 1024 * 1024
BUILT_IN_KINDS = {"wipe", "card", "band", "toast", "image", "seq", "buttons"}  # OpenGWKit.cpp's Draw, for a run with no --source
CUE_FILES = ("reel.txt", "cues.txt", "director.txt")
# Stricter than strtof on purpose: a plain decimal number only (no hex, inf or nan).
NUMBER = re.compile(r"[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?")
PACK_ENTRY = re.compile(r"GW\.EXE_0x[0-9A-Fa-f]{8}\.dds")
FONT_MAGIC = (b"\x00\x01\x00\x00", b"OTTO", b"true", b"ttcf")
TRIM = " \t\r\n"

problems = []


def bad(text):
    problems.append(text)


def parse_cue(raw):
    """Kit.h ParseCue: None for an empty line or a comment, a string for a line that does not parse, else (at, kind, args)."""
    line = raw.strip(TRIM)
    if not line or line[0] == "#":
        return None
    parts = [p.strip(TRIM) for p in line.split("|")]
    if len(parts) < 2 or not parts[1]:
        return "no kind"
    if not NUMBER.fullmatch(parts[0]):
        return "the time '%s' is not a number" % parts[0]
    at = float(parts[0])
    if at < 0 or at > 3.4e38:
        return "the time '%s' is out of range" % parts[0]
    args = {}
    for part in parts[2:]:
        eq = part.find("=")
        if eq <= 0:
            continue
        args[part[:eq].strip(TRIM)] = part[eq + 1:].strip(TRIM)
    return at, parts[1], args


def inside(kit, rel):
    """The path of a cue's file= or dir= under the kit, or None when it would leave it."""
    if not rel or "\\" in rel or rel.startswith("/") or ":" in rel:
        return None
    parts = rel.split("/")
    if any(p in ("", ".", "..") for p in parts):
        return None
    return os.path.join(kit, *parts)


def check_cues(kit, name, kinds):
    path = os.path.join(kit, name)
    if not os.path.isfile(path):
        if name == "reel.txt":
            bad("reel.txt: missing")
        return
    try:
        text = open(path, "rb").read().decode("utf-8")
    except UnicodeDecodeError as e:
        bad("%s: not UTF-8 (%s)" % (name, e))
        return
    for number, raw in enumerate(text.split("\n"), 1):
        line = raw.strip(TRIM)
        if name != "reel.txt" and line and not line.startswith("#"):
            # director.txt: a cue line with no time. cues.txt: "<event>|<cue line with no time>" (the engine's cues rows).
            raw = "0|" + (line.split("|", 1)[1] if name == "cues.txt" and "|" in line else line)
        cue = parse_cue(raw)
        where = "%s:%d" % (name, number)
        if cue is None:
            continue
        if isinstance(cue, str):
            bad("%s: does not parse as a cue (%s): %s" % (where, cue, raw.strip(TRIM)[:80]))
            continue
        _, kind, args = cue
        if kind not in kinds:
            bad("%s: unknown kind '%s' (known: %s)" % (where, kind, " ".join(sorted(kinds))))
        if kind == "image" and "file" not in args:
            bad("%s: an image cue with no file=" % where)
        if kind == "seq" and "dir" not in args:
            bad("%s: a seq cue with no dir=" % where)
        if "file" in args:
            target = inside(kit, args["file"])
            if target is None:
                bad("%s: file=%s is not a plain path inside the kit" % (where, args["file"]))
            elif not os.path.isfile(target):
                bad("%s: file=%s is not in the kit" % (where, args["file"]))
        if "dir" in args:
            target = inside(kit, args["dir"])
            if target is None:
                bad("%s: dir=%s is not a plain path inside the kit" % (where, args["dir"]))
            elif not os.path.isdir(target):
                bad("%s: dir=%s is not in the kit" % (where, args["dir"]))
            elif kind == "seq":
                n = args.get("n", "")
                if not re.fullmatch(r"[1-9]\d{0,2}", n):
                    bad("%s: seq n=%s is not a frame count from 1 to 999" % (where, n or "(none)"))
                else:
                    missing = [i for i in range(int(n)) if not os.path.isfile(os.path.join(target, "%03d.png" % i))]
                    if missing:
                        bad("%s: seq dir=%s has %d of its n=%s frames missing (first: %03d.png)" % (where, args["dir"], len(missing), n, missing[0]))


def check_font(path, rel):
    with open(path, "rb") as f:
        magic = f.read(4)
    if magic not in FONT_MAGIC:
        bad("%s: not a TrueType/OpenType file (starts %s)" % (rel, magic.hex() or "empty"))
        return
    if shutil.which("fc-scan"):
        run = subprocess.run(["fc-scan", "-f", "%{family}\n", path], capture_output=True, text=True)
        if run.returncode != 0 or not run.stdout.strip():
            bad("%s: fc-scan cannot open it as a font" % rel)
        return
    try:
        from fontTools.ttLib import TTFont
    except ImportError:
        return  # the magic number is all there is to check with
    try:
        TTFont(path, fontNumber=0, lazy=True).close()
    except Exception as e:  # fontTools raises many kinds
        bad("%s: fontTools cannot open it as a font (%s)" % (rel, e))


def check_png(path, rel):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        bad("%s: not a PNG (wrong signature)" % rel)
        return
    at, first, last = 8, None, None
    while at + 12 <= len(data):
        size, tag = struct.unpack(">I4s", data[at:at + 8])
        end = at + 12 + size
        if end > len(data):
            bad("%s: a PNG cut short in its %s chunk" % (rel, tag.decode("latin-1")))
            return
        if zlib.crc32(data[at + 4:end - 4]) != struct.unpack(">I", data[end - 4:end])[0]:
            bad("%s: a PNG with a bad checksum in its %s chunk" % (rel, tag.decode("latin-1")))
            return
        if first is None:
            first = (tag, data[at + 8:at + 8 + size])
        last = tag
        at = end
        if tag == b"IEND":
            break
    if first is None or first[0] != b"IHDR" or len(first[1]) != 13 or 0 in struct.unpack(">II", first[1][:8]):
        bad("%s: a PNG with no proper IHDR" % rel)
    elif last != b"IEND":
        bad("%s: a PNG with no IEND (cut short)" % rel)


def check_pack(path, rel):
    try:
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
            broken = z.testzip()
    except (zipfile.BadZipFile, OSError, RuntimeError, NotImplementedError) as e:
        bad("%s: not a readable zip (%s)" % (rel, e))
        return
    if broken:
        bad("%s: entry %s fails its checksum" % (rel, broken))
    if not any(PACK_ENTRY.fullmatch(n) for n in names):
        bad("%s: a pack with no GW.EXE_0x<8 hex>.dds entry" % rel)
    for name in names:
        if not PACK_ENTRY.fullmatch(name) and name != "texmod.def":
            bad("%s: stray entry '%s' (only GW.EXE_0x<8 hex>.dds and texmod.def belong in a pack)" % (rel, name))


def main():
    argv = sys.argv[1:]
    kit, source, kinds, drop_packs = None, None, set(BUILT_IN_KINDS), False
    while argv:
        a = argv.pop(0)
        if a == "--source" and argv:
            source = argv.pop(0)
        elif a == "--kind" and argv:
            kinds.add(argv.pop(0))
        elif a == "--drop-packs":
            drop_packs = True
        elif kit is None and not a.startswith("--"):
            kit = a
        else:
            sys.exit(__doc__)
    if kit is None or not os.path.isdir(kit):
        sys.exit(__doc__)
    if source:
        if not os.path.isdir(source):
            sys.exit("kitcheck: no source folder %s" % source)
        for name in sorted(os.listdir(source)):
            if name.endswith((".cpp", ".h")):
                text = open(os.path.join(source, name), encoding="utf-8", errors="replace").read()
                kinds.update(re.findall(r'\bkind\s*==\s*"([^"]+)"', text))

    files = []  # (relative path with '/', full path)
    for base, dirs, names in os.walk(kit):
        dirs.sort()
        for name in sorted(names):
            full = os.path.join(base, name)
            files.append((os.path.relpath(full, kit).replace(os.sep, "/"), full))
        for name in dirs:
            if os.path.islink(os.path.join(base, name)):
                bad("%s: a symbolic link" % os.path.relpath(os.path.join(base, name), kit))

    seen = {}
    for rel, full in files:
        if os.path.islink(full) or not os.path.isfile(full):
            bad("%s: not a regular file" % rel)
            continue
        if not re.fullmatch(r"[A-Za-z0-9._ +()\-/]+", rel) or any(p.startswith(".") for p in rel.split("/")):
            bad("%s: a name the kit does not take (hidden, or a character outside A-Z a-z 0-9 . _ - + ( ) space)" % ascii(rel))
        if rel.lower() in seen:
            bad("%s: the same name as %s but for its case (one file on Windows)" % (rel, seen[rel.lower()]))
        seen[rel.lower()] = rel
        lower = rel.lower()
        if lower.endswith(".png"):
            check_png(full, rel)
        elif lower.endswith(".zip"):
            check_pack(full, rel)
        elif lower.endswith(".tpf"):
            bad("%s: a .tpf pack cannot be checked: ship the pack as a .zip" % rel)
        elif lower.startswith("fonts/") and lower.endswith((".ttf", ".otf")):
            check_font(full, rel)

    fonts = [rel for rel, _ in files if rel.lower().startswith("fonts/") and rel.lower().endswith((".ttf", ".otf"))]
    if not fonts:
        bad("fonts/: no .ttf or .otf file")
    fonts_md = os.path.join(kit, "fonts", "FONTS.md")
    if os.path.isfile(fonts_md):
        listed = open(fonts_md, encoding="utf-8", errors="replace").read()
        for rel in fonts:
            name = rel.split("/", 1)[1]
            if not re.search(r"(?<![A-Za-z0-9._-])" + re.escape(name) + r"(?![A-Za-z0-9_-])", listed):
                bad("%s: not listed in fonts/FONTS.md" % rel)

    for name in CUE_FILES:
        check_cues(kit, name, kinds)

    if drop_packs:
        for rel, full in files:
            if rel.lower().endswith((".zip", ".tpf")) and os.path.isfile(full) and not os.path.islink(full):
                os.remove(full)
                print("kitcheck: dropped %s (a pack is useless without gMod.dll)" % rel)
        files = [(rel, full) for rel, full in files if os.path.lexists(full)]
        gmod = os.path.join(kit, "gmod")
        if os.path.isdir(gmod) and not os.path.islink(gmod) and not os.listdir(gmod):
            os.rmdir(gmod)

    total = 0
    for rel, full in files:
        if os.path.islink(full) or not os.path.isfile(full):
            continue
        size = os.path.getsize(full)
        total += size
        if size > MAX_FILE:
            bad("%s: %.1f MB, over the 8 MB a single file may be" % (rel, size / 1048576))
    if total >= MAX_TOTAL:
        bad("the whole folder: %.1f MB, not under 60 MB" % (total / 1048576))

    if problems:
        print("kitcheck: %d problem%s in %s" % (len(problems), "" if len(problems) == 1 else "s", kit))
        for p in problems:
            print("  " + p)
        sys.exit(1)
    print("kitcheck: ok: %d files, %d fonts, %d known cue kinds (%s)" % (len(files), len(fonts), len(kinds), " ".join(sorted(kinds))))


main()
