# Third-party material in the OpenGW module

## Py4GW_Reforged_Native (Apache-2.0)
- Project: Py4GW_Reforged_Native, by apoguita (Apo, the creator and lead developer of Py4GW). https://github.com/apoguita/Py4GW_Reforged_Native
- Commit: e2f5664. Path: docs/RE/ui_frame_identity_reverse_engineering.md, section "Live key codes under `Game -> 6`".
- What: the frame map, the 33 child codes of the game view and their names, merged as `GameView` in GWToolboxdll/OpenGW/Controls.h
  (M3). Nothing else is taken; no code from that project is in this tree.
- Licence: Apache License, Version 2.0 (https://www.apache.org/licenses/LICENSE-2.0). The source has no NOTICE file. Licensed under the
  Apache License 2.0; distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. The
  change made: the published table written as a C++ enum.

### The logger's vitals record (spec, take list A7)
- Same project, commit e2f5664. Paths: `include/GW/context/agent.h` (the living-agent fields read), `include/listeners/agent_events_listener.h`
  (the copy-raw-fields-only rule), as read in counsel/2026-11-11-py4gw/02-native-client.md section 5.
- What: the choice of per-agent fields the logger records every second (health, pips, energy, current skill, model state, effects bitmap,
  attack speed, velocity) and of the party state beside them (bars with the disabled mask, hero flags, effects, target, controlled and
  observed ids, player numbers), in GWToolboxdll/OpenGW/OpenGWLogger.cpp `Vitals()`. No code is copied: the reads go through GWCA (MIT,
  already Toolbox's dependency), whose struct layouts Native's match offset for offset. Licence and disclaimer as above.

### gMod (texture packs), shipped beside us, not built in (author 2026-12-02: "I approve gmod in the bundle")
- Project: https://github.com/gwdevhub/gMod, GPL-3.0. The play bundle may carry its unmodified release `gMod.dll` in `toolbox/kit/gmod/`
  with its `LICENSE` and a `SOURCE.txt` naming the release tag and source URL (GPL-3.0 section 6: the source offer goes with the binary).
- What: `GWToolboxdll/OpenGW/OpenGWKit.cpp` `LoadGmod()` loads that DLL at run time when it is there and calls its exported
  `SetDevice` and `AddFile`. No gMod code is copied or linked into this fork; without the file nothing happens.
- The texture dump (`/kit dump on`) names files by the CRC-32 that uMod-style packs key on (reflected 0xEDB88320, start 0xFFFFFFFF, no
  final xor, over level 0's bits-per-pixel x width x height / 8 bytes). The code is ours, written to that description.

## Not third-party, for the record
- `GWToolboxdll/OpenGW/OpenGWLogger.cpp` and `MessageDecoder.h` are our own PassiveLogger (engine `opengw/tools/gwca-logger`, 18e47270),
  carried in as a module; `opengw/tests/decoder_test.cpp` is its test, unchanged.
