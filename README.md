# ogwtoolbox

**ogwtoolbox** is a fork of [GWToolbox++](https://github.com/gwdevhub/GWToolboxpp) adapted specifically for **OpenGW** and **Grenth's Gauntlet**.

Compared to upstream GWToolbox++, live-server and MMO-economy modules are removed, the DLL is locked to localhost, and a custom UI layer is added for Grenth's Gauntlet.

---

## Offline-Only by Design (`OpenGWGuard`)

Two hard safety layers prevent this DLL from running against live ArenaNet servers at both build time and runtime:

- **Runtime guard (`OpenGWGuard`):** Checks the active TCP connection table on startup and periodically during play. If the client connects to any non-loopback address on port `6112`, the DLL latches and shuts itself down immediately. It only runs against `127.0.0.1:6112`.
- **Compile-time network choke (`OPENGW_OFFLINE`):** Outbound HTTP/WebSocket paths are compiled out, and modules with their own sockets (Updater, Discord SDK, Twitch/IRC, TeamSpeak, Trade, Party Search, Party Broadcast) are permanently unregistered and verified absent by the test suite.

This project is independent and not affiliated with or endorsed by ArenaNet or NCSOFT.

---

## OpenGW Additions

- **Kit UI (`OpenGWKit`):** Custom overlay layer driven by the OpenGW engine over `#kit|...` messages — stage banners, toasts, menus, custom dialog layouts, and a live standing-state channel styled to match the stock client.
- **Party Portraits Bar (`OpenGWPartyBar`):** CRPG-style party portrait strip using the client's native 3D character busts, with one-click hero switching and a corner mark that opens the hero command panel.
- **Tome Book (`OpenGWTomeBook`):** Storybook-style 3-skill picker for roguelite tome rewards.
- **Pause & Hero Driving (`OpenGWControls`):** Active Pause (Pause/Break + UI toggle) and direct hero control (`/drive`) with HUD rebinding.
- **Session Layout & Camera Pointer (`OpenGWLayout`, `OpenGWPointer`):** Starts sessions with a compact compass, weapon-set bar hidden, and bags closed, and keeps the pointer anchored while rotating the camera.
- **Character Select Models (`OpenGWCharModel`):** Renders custom profession bodies and portraits on the character select screen via `charmodels.txt`.
- **Synced Dialog IDs (`DialogIds.generated.h`):** Generated directly from `opengw`'s `constants.json` so dialog layouts stay in sync with the engine.

---

## Kept vs. Removed Upstream Modules

Live-server, MMO, and speedclear-specific modules are removed:

- **Removed:** Auto-updater, Discord/Twitch/TeamSpeak integrations, Trade/Kamadan Market, Price Checker, Material Trader automation, Party Search/Broadcast, Friend List, ArenaNet Login/Reroll, Daily Quests, Live Outpost Travel, Hall of Monuments, PvP Observer windows, Latency/Resign/Chat Filter, and live-game title/speedclear trackers (Alcohol, Cartographer, Vanquish, Pcons, Door Monitor, Objective Timer, River).
- **Kept:** Offline HUD and QoL tools — Minimap, Mission/World Map overlays, Health/Skillbar/Effects/Bonds widgets, Range & Danger Rings, Party Damage & Stats, Builds & Hero Builds, Hotkeys, Camera Unlock, Gamepad support, FPS/Mouse/Keyboard fixes, Inventory Sorting & Loot Beacons, and Quest tracking.

---

## Building & Testing

Cross-compiled with CMake + xwin (or native MSVC on Windows), targeting `GWToolboxdll`:

```bash
cmake --build build-xwin --target GWToolboxdll -j8
```

Native unit, safety, and contract tests run on Linux with no game client required:

```bash
bash opengw/tests/run.sh /path/to/opengw/godot/modules/bridge/constants.json
```

The test suite includes mutant checks verifying that `OpenGWGuard` fails closed on non-loopback connections, that `OPENGW_OFFLINE` is active, that no banned network modules are registered, and that `DialogIds.generated.h` matches `opengw`.

---

## License & Credits

MIT licensed — see [LICENSE](LICENSE). Built on top of [GWToolbox++](https://github.com/gwdevhub/GWToolboxpp) (Copyright © 2024 Guild Wars Dev Hub) and GWCA. Third-party asset and font licenses for `opengw/kit/` are tracked alongside the kit manifest.
