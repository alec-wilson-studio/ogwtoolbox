# make-kit.sh: the Toolbox's `kit/` folder for a play bundle

`opengw/kit/` is the source. `make-kit.sh` copies it, adds gMod if asked, checks the result and writes its manifest.

```
opengw/tools/make-kit.sh <out dir> --gmod <dir with gMod.dll, LICENSE, SOURCE.txt>
opengw/tools/make-kit.sh <out dir> --no-gmod
```

The kit lands in `<out dir>/kit/`. The out dir must be missing or empty. Exit 0 means the kit passed; the last two lines give its
size and the sha256 of `kit/MANIFEST.txt`. After a failure the half-built kit stays where it is: clear the out dir before the next run.

## What it does
1. **Copy.** Regular files only. Symbolic links, anything whose name starts with a dot, and editor leftovers (`*~`, `*.bak`, `*.orig`,
   `*.rej`, `*.swp`, `*.swo`, `*.tmp`, `#*#`, `Thumbs.db`, `desktop.ini`) are left out, each with a `left out` line.
2. **gMod.** gMod is GPL-3.0 and not ours: its three files are never in the repo (the script refuses a kit source that holds one).
   - `--gmod <dir>` copies exactly `gMod.dll`, `LICENSE` and `SOURCE.txt` into `kit/gmod/`. It refuses if one is missing, if the DLL's
     sha256 is not the one on the `sha256:` line of `SOURCE.txt`, or if `LICENSE` does not start with the GPL-3.0 title.
   - `--no-gmod` ships no DLL. Pack zips are still checked, then deleted from the output (a pack does nothing without the DLL).
   - Neither: it stops and asks you to choose.
3. **Check** (`kitcheck.py`; every problem is listed, then exit 1):
   - `reel.txt` is there. In it, and in `cues.txt` and `director.txt` if present, every line that is not empty or a `#` comment parses
     by `Kit.h` `ParseCue` and names a known kind. The time must be a plain decimal number (stricter than `strtof`: no hex, inf, nan).
   - Known kinds: every `kind == "<name>"` in `GWToolboxdll/OpenGW/*.cpp` and `*.h`. A kind the source names some other way: `--kind <name>`.
   - Every `file=` is a file in the kit and every `dir=` a folder. An `image` has a `file=`; a `seq` has a `dir=` and `n` frames
     `000.png` up.
   - Every `fonts/*.ttf` and `*.otf` opens as a font (magic number, then `fc-scan`, or fontTools if there is no `fc-scan`). If
     `fonts/FONTS.md` exists, it names every font file.
   - Every `.png` is a PNG (signature, chunk checksums, IHDR, IEND).
   - Every `.zip` holds only `GW.EXE_0x<8 hex>.dds` entries and an optional `texmod.def`. A `.tpf` pack is refused: it cannot be checked.
   - No file is over 8 MB and the folder is under 60 MB. No two names differ only by case. Names use `A-Z a-z 0-9 . _ - + ( )` and space.
4. **Manifest.** `kit/MANIFEST.txt`: one `sha256  size  path` line per file (not itself), sorted by path under `LC_ALL=C`.

Other options: `--src <dir>` builds from another kit source (the tests use it). `kitcheck.py <kit dir> --source GWToolboxdll/OpenGW`
checks any kit folder on its own, for example one already in a bundle.

Not checked: `menus.txt`, the `img/menus/` names it uses, and the button PNG names that `OpenGWKit.cpp` asks for.

Test: `opengw/tests/make_kit_test.sh` (run by `tests/run.sh`) builds the real kit and three faulty ones that must fail.

## Putting a built kit into a play bundle by hand
The Toolbox reads `kit/` beside its DLL. In a bundle that is `<bundle>/toolbox/kit/`, next to `toolbox/OpenGWToolbox.dll` and `.exe`.

1. Build: `opengw/tools/make-kit.sh ./local --gmod ./local`. Note the manifest sha256.
2. Work on a copy of the bundle, never a released one: `cp -a <bundle> <bundle>-new`.
3. Move the old kit aside, out of the bundle: `mv <bundle>-new/toolbox/kit <somewhere outside the bundle>`.
4. Put the new one in: `cp -a ./local <bundle>-new/toolbox/kit`.
5. Put the DLL built from the same fork commit at `<bundle>-new/toolbox/OpenGWToolbox.dll` (a kit can name kinds an older DLL lacks).
6. Verify in place: `cd <bundle>-new/toolbox/kit && awk '{ h = $1; sub(/^[^ ]+  [^ ]+  /, ""); print h "  " $0 }' MANIFEST.txt | sha256sum -c --quiet`
   and `sha256sum MANIFEST.txt` gives the sha256 from step 1.
7. Stamp the bundle again (the bundle's own manifest covers every file) and add the kit's manifest sha256 and the fork commit to the
   bundle's `README`. With gMod in, say so there: gMod v1.10.4.0, GPL-3.0, unmodified, licence and source link in `toolbox/kit/gmod/`.
8. In the client, the Toolbox log should read `OpenGW kit: N fonts loaded of N files`, `N cues in the reel, M textures asked for` and,
   with gMod, `gMod loaded, SetDevice 0` and one `gMod AddFile <pack>.zip: 0` per pack. A `no <path>` line is a missing file.

## The real dev-app bundle build (engine repo, NOT changed by this work)
Read on 2026-12-02 at `./local` and `installer/`:
- Nothing there puts the Toolbox DLL into a bundle. `tools/demo/demo.sh` only uses a `toolbox/` folder that is already beside it
  (`toolbox_up` runs `toolbox/OpenGWToolbox.exe /localdll`; it writes `toolbox/charmodels.txt`). `installer/install.cmd` copies
  `opengw.exe`, `uninstall.cmd` and `shortcut.js` only. Each bundle's `toolbox/` is carried over or placed by hand (its `README`, "Built from").
- The DLL loads `kit/` from its own folder, so `demo.sh` needs no change for the kit to work once `toolbox/kit/` is in the bundle.
- What the lead would change later: (1) where the bundle is assembled, run `make-kit.sh` at the fork commit of the DLL and place the
  result as `toolbox/kit/`, recording the manifest sha256 in the bundle `README`; (2) optionally have `demo.sh check` verify
  `toolbox/kit/MANIFEST.txt` and say so when it does not match; (3) add gMod (GPL-3.0, shipped unmodified beside us) to the bundle's
  third-party notes and `HOW-TO-PLAY.txt`; (4) if a Windows package ever carries the Toolbox, `install.cmd` must copy the whole
  `toolbox\` tree, not three named files.
