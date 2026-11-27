# OpenGW Toolbox

The OpenGW fork of GWToolbox++ 8.34 (MIT). It ships with the OpenGW play bundle as `toolbox/OpenGWToolbox.dll` and `.exe`.
It never pushes upstream. Third-party credits are in `THIRD-PARTY.md`, and the tests are in `tests/run.sh <engine constants.json>`.

## What differs from upstream
- **The loopback guard** (`GWToolboxdll/OpenGW/OpenGWGuard`): Toolbox runs only while the client is connected to a 127.x:6112 server.
- **No network:** under `OPENGW_OFFLINE`, every request fails before it leaves the machine: Resources' Download and Post, RestClient's
  Execute and ExecuteAsync, and ThreadedWebSocket. Wiki, price, market, HoM and TTS lookups stay in the tree but return nothing.
  The few modules with their own sockets are never registered (`tests/registered_set.py` NEVER).
- **OpenGW Controls:** Pause and Drive in the main window.
- **OpenGW Kit** (`GWToolboxdll/OpenGW/OpenGWKit`, `Kit.h`): draws the engine's events over the game (toasts, a stage band, full-screen
  cards) from `kit/` beside the DLL (fonts, images, `reel.txt`). With no `kit/` folder it does nothing.
  - **The feed:** at each load it sends `/knob overlay 1`. From then the engine sends an event as one chat text starting `#kit|`
    (the engine's `cues` row, bridge constants). The module takes that text before the client shows it and plays the cue.
  - **By hand:** `/kit <kind>|key=value|...` plays one cue; `/kit reel` plays `reel.txt`.
  - **Dialogs** (`OpenGWKitDialog.cpp`, `DialogRules.h`): `/kit dialog on` hides the client's dialog box and draws it the kit's way;
    a click sends the same dialog id, Esc closes it. `/kit dialog off` gives the client's box back. The choice lasts the session;
    every start is off. The layout comes from the button ids (the engine's bridge constants, checked by `tests/dialog_ids_check.py`):
    the Paused plate, the Reaper's stage cards, cards for a pick of one (a profession, a skill offered or kept), a confirm (a
    shrine's offer, a yes and a no), else the generic box. `/kit dialog sample <layout>` shows a made-up one (its clicks send nothing).
    A tome's cards are not a dialog box: they are the client's own capture window, which this does not draw.
  - **Dialogs:** `/kit dialog on` hides the client's dialog box and draws it the kit's way; a click sends the same dialog id.
    `/kit dialog off` gives the client's box back. Off at start.
  - **Menus** (`OpenGWKitMenus.cpp`, `KitMenus.h`): `/kit map` is the run map and `/kit sheet` the party sheet, each over the whole
    screen. Esc or the corner box closes, Tab swaps them; while one is up the game gets no keys and no left clicks. What they show is
    read from `kit/menus.txt` at each opening (format in `KitMenus.h`): placeholder state until the engine feeds the run. Nothing is
    sent: stage, Drive and Leave clicks are logged. `kit/img/menus/atlas-plate.png` is rendered from `kit-src/menus/atlas-plate.html`.
  - **Texture packs:** when `kit/gmod/gMod.dll` is there (gMod, GPL-3.0, not ours: `THIRD-PARTY.md`) it is loaded and given every
    `.zip` and `.tpf` beside it. `/kit dump on` saves each texture the client draws to `<toolbox folder>/texdump/` under the name a
    pack uses for it.
    The kit's own pack is `kit/gmod/kit-reskin.zip`: the client's windows in the kit's look. Its sources and how to rebuild it are in
    `opengw/kit-src/reskin/README.md`.
  - **Cue workbench** (dev, `/kit workbench`, `OpenGWKitWorkbench.cpp`): one window to design a cue live. Pick a kind (toast, band, card,
    wipe, image, seq), edit every key it reads (`KitCueLine.h` holds the keys and the player's defaults), Play, Loop, and Copy the exact
    cue line (a key left at its default is left out). It lists `kit/reel.txt`, `kit/cues.txt` (the engine's `cues` row as
    `event|cue line`, a copy made by hand), `kit/director.txt` and `<toolbox settings folder>/kit-presets.txt`; a click loads one.
    Save as preset appends the line to that last file.
  - **Director mode** (for recording, `/kit director on|off`, `OpenGWKitDirector.cpp`): hides the Toolbox's windows and the client's HUD
    (each visible child frame of the game view) so only the world and the kit's cues show; off shows again exactly what it hid. While
    on, F1 to F8 each play one cue line of `kit/director.txt` and do not reach the client; the bindings show for 3 seconds.
    A chat line can still be typed: Enter or / brings the chat back until the line is sent. `/kit director key <1-8>` presses an
    F key from a script.
    A target's marker (the arrow, health bar and ring) is not a HUD frame and stays: let the target go before a take.
- **OpenGW Logger** (spec): the live PassiveLogger, built in as a module. Recording is on by default.
  - **Where:** `<toolbox folder>/logs/PassiveLogger/<UTC start>/events-NNNN.jsonl`. Keep these out of git.
  - **Records:** `session`, `sc` (every server message, decoded, text hashed), `census`, `snap` (10 s), `pos` (250 ms) and `vit` (1 s).
  - **`pos` rows:** `[id, allegiance, x, y, plane, rotation, move_x, move_y, hp, model_state, facing, facing2]` per living agent. `rotation` is rotation_angle as read (0 for a walking player, F-3); `facing` and `facing2` are atan2 of rotation_sin/cos and rotation_sin2/cos2, to 3 places.
  - **`vit` rows:** the columns are named in the session line's `vit_cols`: hp, pips, energy, current skill, model state, effects,
    attack speed and velocity. Next to them: every bar with its disabled mask, hero flags, party effects, attributes, target,
    controlled and observed ids, and player numbers.
  - **Knobs:** Settings, OpenGW Logger: Record, snapshot, pos and vit intervals, and the rotation size.
  - **Two limits:** energy, max_energy and max_hp read 0 for agents the client doesn't own. The `snap` attribute values are unverified
    (the plugin's README).
- **Modules** (spec, author 11-12): every upstream module that could work on our server is registered. Unsure means in.
  - Upstream's debug-only windows are registered but off.
  - Why words: **local** = reads only the client. **offline** = has web lookups, which are choked. **deps** = other modules call it.
    **debug** = upstream's debug-only, off. **ABI** = a plugin needs GWToolboxdll.dll. **self-replace** = the updater would overwrite
    this DLL. **external** = another app or service. **unshipped** = upstream never registers it.

| Module | In/out | Why |
|---|---|---|
| ChatCommands | in (core) | core |
| ChatSettings | in (core) | core |
| CrashHandler | in (core) | core |
| DialogModule | in (core) | core |
| GameSettings | in (core) | core |
| GwDatModule | in (core) | core |
| HallOfMonumentsModule | in (core) | core |
| InventoryManager | in (core) | core |
| ItemDescriptionHandler | in (core) | core |
| MainWindow | in (core) | core |
| OpenGWControls | in (core) | ours |
| OpenGWLogger | in (core) | ours |
| Resources | in (core) | core |
| SettingsWindow | in (core) | core |
| ToolboxSettings | in (core) | core |
| ToolboxTheme | in (core) | core |
| TransmoModule | in (core) | core |
| AccountInventoryWindow | in | local |
| ActiveQuestWidget | in | local |
| AlcoholWidget | in | local |
| ArmoryWindow | in | local |
| AudioSettings | in | local |
| BackupModule | in | local |
| BondsWidget | in | local |
| BountyKillTrackerWidget | in | local |
| BuildsWindow | in | local |
| CameraUnlockModule | in | local |
| CartographerWidget | in | cartography |
| ChatFilter | in | local |
| ClockWidget | in | local |
| CodeOptimiserModule | in | local |
| CompletionWindow | in | local |
| DailyQuests | in | deps |
| DangerRingsModule | in | local |
| DistanceWidget | in | local |
| DoorMonitorWindow | in | research |
| DropTrackerWindow | in | local |
| DupingWindow | in | local |
| EffectsMonitorWidget | in | local |
| EnemyWindow | in | local |
| ExploitableCorpseWidget | in | local |
| ExtraWeaponSets | in list, not built | disabled |
| FpsFix | in | local |
| FriendListWindow | in | deps |
| GWMarketWindow | in | offline |
| GameWorldRenderer | in | local |
| GamepadModule | in | local |
| GuildWarsSettingsModule | in | local |
| HealthWidget | in | local |
| HeroBuildsWindow | in | local |
| HintsModule | in | local |
| HotkeysWindow | in | local |
| InfoWindow | in | local |
| InventoryOverlayWidget | in | debug |
| InventorySorting | in | local |
| ItemDrops | in | local |
| ItemTooltipModule | in | local |
| KeyboardLanguageFix | in | local |
| LatencyWidget | in | local |
| LoginModule | in | local |
| LootBeaconsModule | in | local |
| MaterialsWindow | in | local |
| Minimap | in | local |
| MissionMapWidget | in | local |
| MouseFix | in | local |
| NotePadWindow | in | local |
| Obfuscator | in list, not built | flagged |
| ObjectiveTimerWindow | in | tracking |
| ObserverExportWindow | in | offline |
| ObserverModule | in | local |
| ObserverPartyWindow | in | local |
| ObserverPlayerWindow | in | local |
| ObserverTargetWindow | in | local |
| PacketLoggerWindow | in | research |
| PartyDamage | in | local |
| PartyStatisticsWindow | in | local |
| PartyWindowModule | in | local |
| PathfindingWindow | in | local |
| PconsWindow | in | local |
| PerformanceWindow | in | local |
| PlaystyleRestrictionsWindow | in | debug |
| PriceCheckerModule | in | offline |
| QuestModule | in | local |
| RerollWindow | in | local |
| ResignLogModule | in | local |
| RiverModule | in | debug |
| SkillListingWindow | in | research |
| SkillMonitorWidget | in | local |
| SkillRangeRingsModule | in | local |
| SkillbarWidget | in | local |
| SplashScreenModule | in | local |
| StringDecoderWindow | in | research |
| TargetInfoWindow | in | offline |
| TexmodModule | in | offline |
| TextToSpeechModule | in | offline |
| TimerWidget | in | local |
| TitleTrackerWidget | in | local |
| ToastNotifications | in | local |
| TravelWindow | in | local |
| VanquishMapOverlayWidget | in | local |
| VanquishWidget | in | local |
| VendorFix | in | local |
| WeatherModule | in | local |
| WorldMapWidget | in | local |
| DiscordModule | out | external |
| FactionLeaderboardWindow | out | MMO |
| FavorTracker | out | MMO |
| GWFileRequester | out | disabled |
| GuildWarsPreferencesWindow | out | unshipped |
| HeroPanelPositionModule | out | disabled |
| PartyBroadcast | out | MMO |
| PartySearchWindow | out | MMO |
| PluginModule | out | ABI |
| ServerInfoWidget | out | unshipped |
| Teamspeak5Module | out | external |
| TeamspeakModule | out | external |
| TestHarness | out | test |
| TradeWindow | out | MMO |
| TwitchModule | out | external |
| Updater | out | self-replace |
