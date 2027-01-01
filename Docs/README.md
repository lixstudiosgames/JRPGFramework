# JRPGFramework — Documentation

**Legend of Legaia Remake | Unreal Engine 5.9 | C++ | LIX Studios**

A modular plugin implementing the systems of a Legend of Legaia–style JRPG. The plugin is
independent of the game project: it defines structs, subsystems and the UI, but references no
specific assets — textures, meshes and sounds live in the project.

New here? Read [`ARCHITECTURE.md`](ARCHITECTURE.md), then
[`../SETUP.md`](../SETUP.md) to get it building.

---

## Where to start

| Document | What it is |
|---|---|
| [`../SETUP.md`](../SETUP.md) | Build from a clean clone: prerequisites, Ultralight SDK, WebUI, packaging |
| **[ARCHITECTURE.md](ARCHITECTURE.md)** | **How the plugin is put together**, the data flows, and the 54 rules that must not be broken |
| [STRUCTURE.md](STRUCTURE.md) | File-by-file tree: what exists (✅), what is a stub (🟡), what is planned (⬜) |
| [BATTLE_ROADMAP.md](BATTLE_ROADMAP.md) | The battle system in 9 phases (0–8): 0 to 6 done, 7 in progress |
| [BATTLE_PHASE5_BUGS.md](BATTLE_PHASE5_BUGS.md) | Every bug found playing the fight, its fix, and the ones still open |
| [MUSCLE_DOME.md](MUSCLE_DOME.md) | The standalone Muscle Dome mode: the RE facts it uses, the work split in parts and their status |

## Guides — how to use each system

| Guide | Covers |
|---|---|
| [BUILDING.md](Guides/BUILDING.md) | Packaging the plugin and the game, what breaks a packaged build |
| [WORLD_STATE.md](Guides/WORLD_STATE.md) | Event flags, chests, Revival Trees |
| [SAVE_LOAD.md](Guides/SAVE_LOAD.md) | 15 save slots, Gold, playtime, New Game, who spawns the player on a load |
| [INVENTORY.md](Guides/INVENTORY.md) | `DT_Items` column reference, add/remove/use, `UseItem` routing |
| [ITEMS_SCREEN.md](Guides/ITEMS_SCREEN.md) | The inventory UI: filters, "Recent", discarding, what the description shows |
| [SHOP.md](Guides/SHOP.md) | `DT_Shops`, buying/selling, platinum_card, flag gating |
| [PARTY.md](Guides/PARTY.md) | Roster vs formation, XP split among survivors, the Party screen |
| [STATUS.md](Guides/STATUS.md) | Equipment, conditions, Ra-Seru, affinity, the `effective ( base )` stat |
| [AUDIO.md](Guides/AUDIO.md) | BGM persisting across maps, 4 volume channels |
| [CAMERA.md](Guides/CAMERA.md) | 13 presets, automatic UI restore, shakes, level cameras and zones |
| [PLAYER.md](Guides/PLAYER.md) | The character and controller that walk the map: top-down camera, walk/sprint, input |
| [MIST.md](Guides/MIST.md) | Living volumetric mist: strands and swirls, flows around scenery, parts around the player |
| [VFX.md](Guides/VFX.md) | Visual effects as data: recipes of layers (mesh + shader, Niagara, light, body parameters, shake), firing from clips, the Spirit aura of each hero, authoring with Claude |
| [FIELD_ENEMIES.md](Guides/FIELD_ENEMIES.md) | Enemies on the map: one generic `AJRPGFieldEnemy`, sphere/box/spline encounter zones, the encounter roll, battle arenas |
| [BATTLE_STAGE.md](Guides/BATTLE_STAGE.md) | A fight assembled over the current map by the arena and taken down: models from the DataTables, camera, field enemies going home, the Muscle Dome waves (JSON + Studio), console commands |
| [BATTLE.md](Guides/BATTLE.md) | Basic combat (Phase 5, written - to build and test): the round, the logic timeline, one hit, the Arts and AP in a fight, the end of the fight, the console commands to play without a HUD, what to check after building |
| [ENEMIES.md](Guides/ENEMIES.md) | `DT_Enemies` column reference, where the numbers come from, regenerating without losing manual work; `DT_Bosses` (the boss fights); `DT_EnemyActions`, `DT_RaSeruTiers`, `DT_WeaponCosts` (what the fight reads from the disc) |
| [ARTS.md](Guides/ARTS.md) | `DT_Arts`: the Tactical Arts, their hits and sequences, making new Arts and combined ones |
| [PS1_ASSETS.md](Guides/PS1_ASSETS.md) | The original's battle models (monsters + party) from the disc into Unreal: extraction, the Blender converter, import, scale |
| [MENU_AND_OPTIONS.md](Guides/MENU_AND_OPTIONS.md) | Main menu and the options screen (visuals done, controls not wired) |
| [WEBUI_API.md](Guides/WEBUI_API.md) | The shell's API, states, JS contracts, editing workflow |
| [DEV_MENU.md](Guides/DEV_MENU.md) | The dev screen and its command line (compiled out in Shipping) |

## Reference — knowledge not derivable from the code

| Document | What it is |
|---|---|
| [PROGRESSION.md](Reference/PROGRESSION.md) | XP curve, stat growth and difficulty, derived from the original disc and validated against it |
| [ULTRALIGHT_INTEGRATION.md](Reference/ULTRALIGHT_INTEGRATION.md) | How the HTML UI actually renders: dedicated thread, custom D3D11 GPU driver, shared texture |
| [BATTLE_RE_SWEEP.md](Reference/BATTLE_RE_SWEEP.md) | Every part of the original's fight against ours: entry, command flow, each action state, movement and spacing, animation, camera, effects, sounds, HUD; the gap list and the implementation order |
| [BATTLE_TIMING.md](Reference/BATTLE_TIMING.md) | How the original paces a fight: the vsync clock, clip lengths, what each action waits for (target reactions, the 60-vsync Done band), death, round and victory timing, and how ours differs |

## Data

**The CSV is the source of truth.** Edit it in LegaiaStudio
(`python Extras/LegaiaStudio/studio.py`) and import into Unreal as a DataTable. The TOMLs in
`Data/gamedata/` were one-way importers: they brought the original's content across once and
remain for reference.

| File | Rows | Row Struct |
|---|---|---|
| [DT_Items.csv](Data/DT_Items.csv) | 225 | `FItemData` |
| [DT_Shops.csv](Data/DT_Shops.csv) | 32 | `FShopData` |
| [DT_Characters.csv](Data/DT_Characters.csv) | 4 | `FCharacterData` |
| [DT_LevelCurve.csv](Data/DT_LevelCurve.csv) | 98 | `FLevelCurveRow` |
| [DT_StatGrowth.csv](Data/DT_StatGrowth.csv) | 32 | `FStatGrowthRow` |
| [DT_GrowthCurve.csv](Data/DT_GrowthCurve.csv) | 98 | `FGrowthCurveRow` |
| [DT_Difficulty.csv](Data/DT_Difficulty.csv) | 4 | `FDifficultyScaling` |
| [DT_CameraPresets.csv](Data/DT_CameraPresets.csv) | 13 | `FCameraPresetRow` (import as `DT_Camera`) |
| [DT_Enemies.csv](Data/DT_Enemies.csv) | 179 | `FJRPGEnemyData` |
| [DT_EquipVisuals.csv](Data/DT_EquipVisuals.csv) | 146 | `FJRPGEquipVisualRow` |
| [DT_HeroClipTracks.csv](Data/DT_HeroClipTracks.csv) | 129 | `FJRPGHeroClipTrackData` |
| [DT_Arts.csv](Data/DT_Arts.csv) | 81 | `FJRPGArtData` |
| [DT_Bosses.csv](Data/DT_Bosses.csv) | 36 | `FJRPGBossData` |
| [DT_EnemyActions.csv](Data/DT_EnemyActions.csv) | 1753 | `FJRPGEnemyActionData` |
| [DT_RaSeruTiers.csv](Data/DT_RaSeruTiers.csv) | 3 | `FJRPGRaSeruTierData` |
| [DT_WeaponCosts.csv](Data/DT_WeaponCosts.csv) | 18 | `FJRPGWeaponCostData` |
| [DT_HeroSwings.csv](Data/DT_HeroSwings.csv) | 114 | `FJRPGHeroSwingData` |
| [DT_HeroReactions.csv](Data/DT_HeroReactions.csv) | 4 | `FJRPGHeroReactionData` |
| [DT_VFX.csv](Data/DT_VFX.csv) | 3 | `FJRPGVFXRow` |

`Data/_backup/` holds the copies LegaiaStudio makes on every save.

## Tools

[LegaiaStudio](../Extras/LegaiaStudio/README.md) — a local web panel that edits the CSVs
record by record and runs the builds.

`python Extras/generate_status_map.py` regenerates the status map in the root README
(`Docs/status/map.en.svg` and `map.pt-BR.svg`). Update the tables at the top of the script when a
system or a battle phase changes state.

---

## Conventions

- Every subsystem inherits `UGameInstanceSubsystem`; public functions are
  `UFUNCTION(BlueprintCallable)`.
- Subsystems talk through the GameInstance (`GetSubsystem<>()`), never by direct reference.
- **Every player-facing string is in English.** Code comments and logs are in Portuguese.
- `shell.html` is generated — edit `Content/UI/WebUI/src/` and run
  `python Extras/build_webui.py`.
