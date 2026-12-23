# Muscle Dome — work plan

The Muscle Dome as a standalone mode: its own map and its own build. A wall with a camera, the course menu drawn by the
WebUI over it, and the fights in the Battle Arena that is already in the same map. Done in parts; each part gets its
status and a short note of what was done. Add decisions at the end of [Decisions](#decisions).

RE = the `legend-of-legaia-re` clone (`docs/subsystems/minigame-muscle-dome.md`, `data/gamedata/casino.toml`). Disc
numbers below were read from the user's own extraction; only what the code needs goes into the repository.

Status key: **Done** / **In progress** / **Open**.

---

## Flow (target)

1. The build opens on the Muscle Dome map. **Welcome to the Muscle Dome!** slams in over black, the black fades out with
   it, and the camera is on the wall.
2. The course plates come in (Beginner, Expert, Master, Boss, Infinity). Under them,
   a row with **Multiplayer — Coming soon** (grey, not usable), **Rankings**, **Feedback / Bug** (only with a server set) and **Options** (language, graphics, resolution, display mode, volumes).
3. After the course, the **character** is picked: Vahn, Noa or Gala. The fight is solo, like the original. The pick
   becomes the only party member, at the level set for that course.
4. **ROUND 1 + FIGHT!** on the wall, then the cut to the Battle Arena. From round 2 on, only **ROUND X**, then the fight.
5. Winning a round shows the **score tally** instead of the usual victory results screen: the HP restored and the points
   gained. There is no EXP, no level gain and no gold.
6. Clearing the last round shows the course's final score, then the plates come back without the Welcome.
7. Losing shows **GAME OVER**, then the plates come back.
8. There is no way back or out of the menu: the mode is the whole build.

---

## RE facts the parts use

### Course ladder: one fixed monster per round

| Course | Rounds | Opponents, round order | Clear score |
|---|---|---|---|
| Beginner | 8 | Red Piura, Skeleton, Drake Ghost, Caruban, Gola Gola, Zeto, Viguro Lv2, Xain | 818 |
| Expert | 8 | Black Piura, High Gomboo, Dark Ogre, Gold Bison, Ironman, Caruban, Aluru, Xain | 1532 |
| Master | 13 | Ironman, Viguro Lv2, Gold Bison, Caruban, Zeto, Berserker, Xain, Dohati, Lu Delilas, Che Delilas, Gi Delilas, Zora, Jette | 13830 |

Monster ids (PROT 0977 round roster): Beginner `13 0D 10 49 62 4B 86 8B`, Expert `14 06 6D 3C 81 49 50 8B`, Master
`81 86 3C 49 4B 4D 8B 8A A4 A3 A2 A9 AA`. The Master course is shortened by story flags in the original; here it always
runs its 13 rounds.

**Boss course** is not in the original: our own 15 story bosses, see part 1.

### Score and HP between rounds (`FUN_801D1184`)

After a won round the original drains four counters. Three of them heal the fighter (a percent of max HP), and only the
last one is points:

| Row | Value |
|---|---|
| Round | `round * 2 * max_hp / 100` HP |
| Turns | `min(turns_taken, 8) * max_hp / 100` HP |
| Outcome | `[8, 12, 4, 2][min(outcome, 3)] * max_hp / 100` HP |
| Score | `score_table[course][round - 1]` points (a table read from the disc) |

The restore raises **current** HP only, never past the max, so a later round can open hurt. HP, MP and SP are refilled
once, at the start of the course. In the original, a cleared contest pays the whole score; a lost one pays half; running
away pays nothing.

### Restrictions

The original: Beginner no items; Expert no items, no equipment; Master no items, no equipment, no magic.

**This remake: every course is no items, no magic, no equipment, no accessories.** Items, magic and accessories are not
implemented in the fight yet; equipment is, but there is no menu to equip it, so the fighter goes in bare.

---

## Parts

### Part 0 — The course menu on the WebUI · **Done**

- `98_muscledome.*` in `Content/UI/WebUI/src/`: Welcome over black, title + plates, round cards, the stage fits 16:9 to
  21:9, no background (the camera on the wall is the background). The contract is in
  [WEBUI_API.md](Guides/WEBUI_API.md#muscle-dome).
- Input only through `handleUIInput` (keyboard locally in the JS, gamepad translated by the C++), so the remaps apply.
- Infinity has no last round: it ends in a defeat, whose GAME OVER shows the rounds cleared and the score. FIGHT! only on round 1.
- The sounds are in `Content/UI/SFX`: `SFX_MD_Hit`, `VO_MD_Welcome`, `VO_MD_Round_01..16`, `VO_MD_Fight`.
- Fonts Anton, Bungee and Kaushan Script; textures in `WebUI/images/muscledome/`.
- Tested in Chrome only. Ultralight still has to show the text fills and the stacked shadows (part 3).

### Part 1 — Course data from the RE · **Done**

Done:

- **Read from the disc** (PROT 0977, `0977_other_game.BIN`, the user's extraction): the course descriptors (`+0x31F0`),
  the round roster (`+0x3108`, `{name_ptr, monster_id}`) and the score table (`+0x3048`, 3 × 16 `i32`). The 29
  monster ids match `DT_Enemies.MonsterArchiveID` one to one, so every variant is pinned by its id. Some roster names
  on the disc are development leftovers (Valkyrie, Thief, Mino, Ogre, Ronginus, Deroa); the ids resolve to the enemies
  below.
- **Waves files**, one fixed enemy per wave (`alwaysJoins`, `countMin = countMax = 1`, level 1: an enemy's level is
  only a label, its stats are the fixed record), **in the repository**, `Content/Data/Waves/` of the plugin:
  `md_beginner.json` (8), `md_expert.json` (8), `md_master.json` (13), `md_boss.json` (15). `party` is empty: the
  fighter comes from the pick (part 3). The plugin build copies them with the rest of `Content`. Today
  `AJRPGBattleWaves` only looks in the project's `Content` (part 3 adds the plugin as a fallback), and LegaiaStudio ›
  Ondas edits the project's folder (`waves_dir` in `studio.config.json` can point it at the repository's).
- All 21 enemies have a model and actions in the game.

| Round | Beginner | pts | Expert | pts | Master | pts |
|---|---|---|---|---|---|---|
| 1 | `red_piura` | 1 | `black_piura` | 4 | `ironman` | 10 |
| 2 | `skeleton` | 2 | `high_gomboo` | 8 | `viguro_lv2` | 20 |
| 3 | `drake_ghost` | 5 | `dark_ogre` | 16 | `gold_bison` | 40 |
| 4 | `caruban` | 10 | `gold_bison` | 32 | `caruban` | 60 |
| 5 | `gola_gola` | 20 | `ironman` | 64 | `zeto` | 100 |
| 6 | `zeto` | 30 | `caruban` | 128 | `berserker` | 200 |
| 7 | `viguro_lv2` | 50 | `aluru` | 256 | `xain` | 400 |
| 8 | `xain` | 700 | `xain` | 1024 | `dohati` | 800 |
| 9 | | | | | `lu_delilas` | 1000 |
| 10 | | | | | `che_delilas` | 1400 |
| 11 | | | | | `gi_delilas` | 1800 |
| 12 | | | | | `zora` | 3000 |
| 13 | | | | | `jette` | 5000 |
| **Sum** | | **818** | | **1532** | | **13830** |

The points are not in the waves files: LegaiaStudio rewrites a waves file with the fields it knows, so extra fields
would be lost on the next save. They go with the rest of each course's data (name, stars, kind, level, waves file) in
the course list of the part 3 actor.

**Boss course** (ours, not in the original; the hard one, 15 rounds): `caruban`, `songi_1st`, `zeto`, `berserker`,
`xain`, `van_saryu`, `dohati`, `gaza_sim_seru` (the second Gaza), `che_delilas`, `lu_delilas`, `gi_delilas`, `zora`,
`jette`, `cort` (not the Juggernaut), `lapis`. It has no points in the original: they come with our own score system
(part 7). Its plate is dark red steel; selected, it catches fire on all four sides, over its edges with the centre
left clear (short dense tongues, taller on top, yellow core and red tips, a warm halo and sparks), its rim glows white-hot and embers creep in from
the edges. The flame noise comes from the VFX Lab's `AnimeAura` shader.

### Part 2 — The enemies in the game · **Done**

Every opponent is already imported: models, battle animations and sounds. Only their effects (VFX) are missing, and the
fights can be played without them.

### Part 3 — C++: the Muscle Dome on the WebUI and in the map · **Done**

Built and played in PIE and in a packaged build (the first real runs are in part 7). The save checks at the end of
this part have not been run one by one yet.

- **`AJRPGMuscleDome`** (`Source/.../MuscleDome/`), placed in the mode's map. Opens the menu on play (`bOpenOnBeginPlay`,
  `OpenMenu`) and drives each run: `'start'` → round card → fight → tally → next round → course clear or game over →
  menu. Every action from the JS is checked against the run's phase and the round number (rule 22); the rest is refused.
  - `Courses`: key, kind, stars, waves file, score multiplier and par per fighter, a level per round (`RoundLevels`) and a bonus per fighter, `bRaiseStatCaps`. The
    defaults are the four courses with the part 7 levels and bonuses, and Infinity (its fights are drawn from `md_infinity.json`).
  - `Fighters` (Vahn, Noa, Gala), `RaSeruLevel` (1, as the simulator), `Waves` / `Arena` / `BattleMusic`, `AfterFightDelay`.
  - `MenuMusic` (`OST_Muscle_Dome`, in the host project): starts with the plates, after the Welcome, and stops when the first fight
    starts. Nothing plays between the rounds; it starts again when the run is over and the plates come back.
  - The fights run on an `AJRPGBattleWaves`: the one in `Waves` (with `bAutoStart` off) or one it spawns.
- **The fighter**: the story party is kept at the start of the run and comes back at its end (also when play stops mid-run),
  with the level cap and the stat caps. During the run the party is the fighter alone, rebuilt from `DT_Characters` up
  to the round's level (`SetMaxLevel` past 99 when needed), with the course bonus on HP, ATK, UDF, LDF and SPD; Master
  and Boss raise the caps to HP 99999 and 9999 for the rest (AGL stays 280). No equipment, every Art of the hero, the
  Ra-Seru at level 1, full HP and MP, no AP. After a won round `SetFighterForRound` puts it on the next round's level: the % of HP
  and MP, the AP and the conditions stay, and the recovery rows are then a % of the new max.
- **Between rounds** (the original's `FUN_801D1184`): the round, turns and outcome rows heal the fighter, the round's points
  (our own score, part 7) add up. Turns = the battle's round count. The outcome index (`[8, 12, 4, 2]`) is not decoded in the RE yet: every win
  uses 8%.
- **No rewards**: `AJRPGBattleWaves::bNoRewards` → `FJRPGBattleSetup::bNoRewards` (no EXP, no Gold, no results screen).
- **Waves files**: `AJRPGBattleWaves::ResolveWavesFilePath` tries the project's `Content`, then the plugin's.
- **WebUI**: `EJRPGUIState::MuscleDomeOpen`, `UWebUISubsystem::CallMuscleDome` (takes the focus from `hud_only`; a screen
  that comes while the fight's UI is still closing waits and retries), and the `bridge.onmuscledome` callback
  (`OnMuscleDomeAction`).
- **Language**: the one picked in Options, else the one of Windows, else English.
- **Effects warm-up**: before the menu opens (about 1.3 s, even with a shorter `OpenDelay`) every VFX plays once behind the
  wall (`UJRPGVFXSubsystem::WarmUp`), so the first one of a fight does not stutter.
- **Fight preload**: the round card starts loading what the fight uses (`UJRPGBattleSceneSubsystem::PreloadFight`), so nothing is
  read from disk while fighting.
- **Its own save** (`UJRPGMuscleDomeSave`, slot `MuscleDome`, never the story's `JRPGSave_N`): the ranking and the language.
  Each ranking entry carries the points, the fights' time (`TimeMs`), the longest combo (`MaxHit`), the date, an id and
  an HMAC-SHA1 of all of them (signature `v2`; a `v1` entry no longer passes). On load an entry is dropped when its signature fails,
  its course or fighter is unknown, its points are above the course's maximum (every round with every bonus) or it repeats an id
  already read. The key mixes a salt in the plugin with **`RankingSecret`**, set on the actor in the game's map: the
  plugin's code is public, so the secret must live in the game project. It stops editing the file; it does not stop
  someone who takes the executable apart. Up to `MaxRanksPerCourse` (50) per course, highest first.
- The battle HUD shows five-digit HP and three-digit levels (checked in the browser).

Still to check:

- Play the map: Welcome, plates, a Beginner run won and one lost; the tally numbers; the ranking after the clear and
  after a restart of the game; the language kept.
- The battle starts and ends from the dome; the input comes back to the UI after each fight.
- Edit `Saved/SaveGames/MuscleDome.sav` (change a byte): the entry is dropped and the log says so.
- A run stopped mid-way (Stop in PIE) leaves the story party and the caps as they were.

### Part 4 — WebUI: character pick, tally, final score, game over · **Done**

- **Character pick** after the course: three plates with the portrait (grey until picked), the name, the course's
  bonus seal and the fighter's strong / weak points (no level: it changes every round). Cancel goes back to the plates.
- **Tally** after each won round: the three HP rows (round, turns, outcome) count up and fill the HP bar (capped at the
  max), then the round's points and the running total. Confirm speeds it up. Sounds `SFX_MD_TallyCoin` per HP row and
  `SFX_MD_TallyCoinLast` on the points.
- **Course clear**: the slam and the final score counting up.
- **GAME OVER**: the words slam in on the wall, without a dark background, with `VO_MD_GameOver` (Baka Fighter's announcer).
- Each screen ends by telling the C++ (`'tally_done'`, `'clear_done'`, `'gameover_done'`); the C++ answers with the
  next card or `menu()`. The round card closes the section itself before the fight (state `hud_only`), and the later
  screens reopen it. Contract: [WEBUI_API.md](Guides/WEBUI_API.md#muscle-dome).
- Tested in Chrome with `JRPGMuscleDome.preview()` (fake fights using the original's HP formula and made-up points),
  16:9 and 21:9.

### Part 5 — WebUI: the bottom row, options and languages · **Done**

- Under the plates: **Multiplayer** with a "Coming soon" tag (grey, skipped by the cursor), **Rankings** and
  **Options**. Down / up moves between the plates and the row.
- **Rankings**: a scrap board with tabs, **All** first (every course, most points on top, with the course name) and then
  one per course (the Infinity tab adds the rounds cleared). Each row is the place, the fighter's name and the points; six rows show, up / down
  scroll the rest, left / right or Q / E (LB / RB) change tab. Local only for now (this player's runs); online comes with
  multiplayer. The scores come from the C++ (`open({ranks})`, `setRanks()`), which keeps them in the save (part 3).
- **Options**: a scrap board with **Language** (left / right cycles through the language files, applied at once), graphics,
  resolution, display mode, the three volumes and **Back**. The choice goes to the C++ as `'language'` to be saved and comes back in `open({lang})`; in the browser it is
  also kept in `localStorage`.
- **One file per language**: `Content/UI/WebUI/src/lang/muscledome.en.js` (reference: every key) and
  `muscledome.pt.js`. A new language is a copy of the English file with the values translated; a missing key falls back
  to English. `build_webui.py` now adds `src/lang/` to the script, before `src/js/`.
- Course and fighter names come from the language file by key (`course_beginner`, `fighter_vahn`...), unless the C++
  sends a `name`. The ROUND / FIGHT! cards stay in English in every language, like the announcer's voice.
- The fonts are now loaded from the opening (`#md-fontload`): before that, the first title was measured with the
  fallback font and shrank to 100px instead of 112px.

### Part 6 — The map and the build · **In progress**

The map plays in PIE and the first packaged Development build runs (2026-12-22). Left: retest the fixes below in the
package, then a Shipping build (no console) before publishing.

- A GameMode with no default pawn (a child of the field GameMode, as the map's World Settings override). The
  PlayerController stays: it carries the UI input.
- The map BeginPlay: Set View Target with Blend to the wall camera, `InitializeUIShell`, `OpenMuscleDome`.
- Check that the Battle Arena works with no field character (the arena hides and freezes the field party; untested with
  none).
- The camera back to the wall after each fight: the arena's teardown puts the view on the field pawn (in the dojo).
  `AJRPGMuscleDome` listens to `UJRPGBattleSceneSubsystem::OnFieldShown` and, while a run is on, sets the view to
  **`MenuCamera`** (the map's wall CineCamera) or, when it is empty, to the view it had before the first fight.
- **The UI on the wall** (`WallScreen`, `WallMaterial`, `WallAspect`): with the wall camera the shell leaves the screen
  and goes onto a mesh in front of the wall (`MuscleDome UI Wall` in the map: the engine plane, 16:9, 5 cm off the
  bricks), so it takes the scene's light and fog. The fights use the screen (the battle HUD); the UI goes back to the
  wall when the fight scene leaves. `M_UIWall` (`Content/UI/Materials`) is translucent with Surface ForwardShading
  lighting. The UI texture is sRGB (the GPU already returns linear colours), but Ultralight premultiplied the alpha in
  sRGB: the material goes back to sRGB, un-premultiplies, and returns to linear with `Gamma` (2.2 = the screen's exact
  colours; lower lifts the dark parts). Decoding twice (the first version) crushed the dark metal of the plates. It
  crops the middle of the page to `TargetAspect` and adds `EmissiveBoost` (0.35) through `EyeAdaptationInverse`, so
  the glow does not change with the camera's exposure. An unlit version at 80% opacity was tried and looked washed
  out against the lit wall. A decal was ruled out: the bricks would bend it. If
  translucency lights it too weakly, the next try is a Masked plane.
- **The build**: `python Extras/package_game.py` (RunUAT BuildCookRun; `--config Shipping`, `--map`, `--out`, default
  `D:\Builds\MuscleDome`) cooks only this map. Run `build_plugin.py` first when the C++ changed. What the cook needs
  (details in [BUILDING.md](Guides/BUILDING.md)):
  - *Additional Asset Directories to Cook*: `/Game/Data` (the DataTables, loaded by path) and
    `/Game/Legaia/Battle/Party` (the hero clips, loaded by name).
  - `PAL_MuscleDome_AlwaysCook` in the map's folder (*Always Cook*): the music and sounds that only a C++ default points
    to (`OST_Muscle_Dome`, the battle starter `SW_Battle_*` sounds, `SFX_ExpTick`, `SFX_LevelUp`). The `PrimaryAssetLabel` type needs
    `bIsEditorOnly=False` in the Asset Manager settings, and a `GameFeatureData` rule must exist or the cook fails.
  - The WebUI (`shell.html`, `fonts/`, `images/`) and the waves JSON go inside the encrypted `.pak` (`UFS` in
    `JRPGFramework.Build.cs`); the host's `Config/DefaultCrypto.ini` holds the key (keep a copy, never in git).
  - `M_UIWall` needs *Used with Static Lighting* (the wall is static-lit; without it the packaged wall is grey).
  - Windows: `bGenerateNaniteFallbackMeshes=True`.

### Part 7 — Balance: levels, HP recovery and our own score · **In progress**

**Simulator**: `Extras/muscle_dome_sim.py` runs each course many times per fighter and level and prints the chance to clear
it (and the average rounds won). It ports `BattleFormulas.cpp` (the hit, block, initiative and the enemy's swing queue)
and reads the growth, Arts, swings, enemies and enemy actions from `Docs/Data`. The fighter is bare, knows every Art and
plays like a careful player: it never uses a swing or Art that misses the target's height class, fires the special that
deals the most, fills the gauge with the Regular Arts that deal the most per gauge, and above half the Miracle's AP it
saves for the Miracle (Spirit when +32 AP closes it). The battle is per turn, not per frame: juggle and the block window
are approximated. Options: `--heal N` (N % of max HP per won round instead of the original rows), `--boss-profile A`
(bosses as ordinary fights instead of scripted), `--detail` (one run, round by round).

First results (2026-12-21, 200 runs per cell, the original HP recovery):

| Course | 0% → ~100% clear | The wall |
|---|---|---|
| Beginner | lv 35 → 45 (lv 40: Vahn 38%, Noa 60%, Gala 80%) | Xain (round 8, 9511 HP) |
| Expert | lv 40 → 45 (lv 40: 4% / 24% / 24%) | Dark Ogre, Gold Bison, then Xain |
| Master | 0% even at lv 95 | Zora (round 12, 22422 HP) and Jette (34567 HP) |
| Boss | 0% even at lv 95 | Zora, Jette, Cort (50000 HP), Lapis (UDF 1950: melee only chips) |

- Gala clears at a few levels lower than Noa, and Noa lower than Vahn: Gala's HP and defence carry a solo fight.
- More HP recovery (50% or a full heal per round) does **not** open Master or Boss: a level-90 fighter at full HP beats
  Zora only about half the time, and no level touches Lapis. Those two courses need the dome to scale its opponents.
- Reference, not a target: in the original, Beginner allowed equipment and magic and Expert allowed magic, so both were
  easier at the same level than here; Master was bare plus accessories, close to these numbers.

**Approach chosen (2026-12-21): buff the fighter, not the opponents.** Beginner and Expert pick a level per fighter;
Master and Boss use level 95 with its normal stats plus a % bonus on HP, ATK, UDF, LDF and SPD (AGL is the gauge and stays;
the game's caps still apply: HP 9999, the others 999). `--bonus N`, `--find level|bonus --target R`. Working targets:
Beginner 85%, Expert 70%, Master 45%, Boss 25%.

| Course | Vahn | Noa | Gala | Measured |
|---|---|---|---|---|
| Beginner (85%) | lv 44 | lv 43 | lv 41 | 90–92% (one level less falls well below) |
| Expert (70%) | lv 44 | lv 43 | lv 42 | 78–85% |
| Master (45%) | lv 95 +35% | lv 95 +45% | lv 95 +30% | 59–70% (5% steps; the rate jumps) |
| Boss (25%), Lapis as is | — | — | — | 0% even at +400% |

Lapis cannot be balanced from the fighter's side: she lands about 10 hits a turn and kills a 9999-HP fighter in two
turns, and the fighter is already at the HP and defence caps. Boss bonus found with Lapis changed (level 95, 25%):

| Lapis in the dome | Vahn | Noa | Gala |
|---|---|---|---|
| Left out (the course ends at Cort, 14 rounds) | +80% | +80% | +65% |
| 50% HP and ATK | +125% | +115% | +105% |
| 40% HP and ATK | +100% | +95% | +80% |

**Keeping Lapis as she is: levels past 99 with raised caps.** The framework already goes to level 500
(`UCoreSubsystem::AbsoluteMaxLevel`, `SetMaxLevel`) and raises stat caps with `SetStatCap` (what New Game+ uses; AGL stays
at 280). Past 99 the growth keeps its late-game rate. The simulator clamps to the game's caps (not the growth table's
`MaxValue`); `--raise-caps` (HP 99999, the rest 9999), `--max-level 500`. Lapis untouched:

| Course (target) | Vahn | Noa | Gala | Measured |
|---|---|---|---|---|
| Master (45%), level only | lv 143 | lv 174 | lv 133 | 43–50% |
| Boss (25%), level only | — | — | — | 0–7% even at lv 500 |
| Boss (25%), lv 200 + bonus | +150% | +175% | +135% | 28–50% |
| Boss (25%), lv 300 + bonus | +80% | +100% | +70% | 31–58% |

Open: the battle HUD and status screens must show HP past 9999 (five digits) before this lands.

**First choice (2026-12-21), one level for the whole course; replaced by the round levels below:**

| Course (target) | Vahn | Noa | Gala | Measured |
|---|---|---|---|---|
| Beginner (85%) | lv 44 | lv 43 | lv 41 | 91% / 96% / 92% |
| Expert (70%) | lv 44 | lv 43 | lv 42 | 76% / 89% / 85% |
| Master (45%) | lv 143 | lv 174 | lv 133 | 50% / 42% / 45% |
| Boss (25%) | lv 300 +80% | lv 300 +95% | lv 300 +65% | 29% / 27% / 22% |

**First real runs (user, 2026-12-22, Vahn):** Beginner and Master cleared on the first try, Expert lost to Xain with about 1500 of his
9511 HP left. The simulator matches the Master run (60% HP after Zora, 27% after Jette). A level that beats the last boss flattens
everyone before: 6 of Beginner's 8 rounds and Master's first 6 ended in one turn.

**A level per round (2026-12-22, `COURSE_SETUP` = `RoundLevels`).** Goal: no enemy falls in one turn (median 2 or more for the smart
player), and the opponents stay untouched. A weak enemy in the middle of a course (Caruban, Aluru, Viguro) gets a lower level, so
the level can go down; the UI never shows it.

| Course | Vahn | Noa | Gala |
|---|---|---|---|
| Beginner | 2 3 5 17 22 30 31 45 | 1 3 5 19 22 31 30 42 | 3 4 3 18 22 30 31 43 |
| Expert | 2 27 44 44 45 24 33 45 | 1 19 47 47 47 23 31 48 | 3 24 42 42 42 22 32 43 |
| Master | 45 27 50 20 54 57 66 74 77 82 90 132 146 | 45 25 51 19 55 59 72 88 91 97 106 152 187 | 44 27 49 20 53 56 64 75 78 81 87 124 136 |
| Boss | 10 14 28 34 42 50 56 60 61 62 64 90 130 185 278 | 10 13 26 31 40 48 54 58 59 60 62 86 135 195 287 | 10 16 28 34 44 52 57 61 62 63 65 92 135 190 283 |

Simulated (Vahn / Noa / Gala; 300 runs, Master 150, Boss 100):

| Course (target) | Smart player clears | Casual | Turns of a run | Fights ending in one turn (worst round) |
|---|---|---|---|---|
| Beginner (80%) | 79 / 78 / 81% | 11 / 10 / 30% | 30 / 24 / 34 | 8% (Noa, round 1) |
| Expert (60%) | 61 / 62 / 57% | 7 / 17 / 7% | 24 / 19 / 24 | 6% (Noa, round 2) |
| Master (40%) | 39 / 46 / 38% | 2 / 0 / 0% | 48 / 47 / 45 | 0% |
| Boss (20%) | 27 / 26 / 23% | 0% | 48 / 46 / 50 | 0% |

- High Gomboo at level 10 (the first idea) loses every fight; Noa's window there is one level wide (19: 6% end in one turn, 20: 26%).
- The level goes up before the recovery. Healing on the old max instead left the fighter nearly dead at the boss (0% clear).

Master and Boss raise the level cap and the stat caps for the run (HP 99999, the rest 9999; AGL stays 280). Almost every
loss is to the course's last boss (Xain, Jette, Lapis): the rounds before are safe at these levels. The fighter pick shows
the bonus seal and each fighter's strong and weak points ([WEBUI_API.md](Guides/WEBUI_API.md#muscle-dome)).

- With the waves in place, pick a starting level per course (per character if needed) and simulate fights to see the
  difficulty.
- The HP recovery between rounds starts from the original's formula and is tuned per course, **after** the simulations.
- How to simulate is open: PIE with `JRPG.Battle.Auto` through the MCP, or a C++ automation test that runs the battle
  resolver headless over many seeds.
- Record the chosen levels, recovery values and the win rates found here.

#### Our own score (2026-12-21)

The original's points table is gone: each won round scores on how it was won. `AJRPGMuscleDome::ScoreRound` and
`muscle_dome_sim.py`'s `score_round` are the same formula; a change in one goes in the other.

```
base   = RoundBase (100) × round × the course's ScoreMultiplier (Beginner 1, Expert 2, Master 4, Boss 8)
points = base × (100 + speed + health + no damage + style + hits) / 100
```

| Bonus | Up to | How |
|---|---|---|
| Speed | +200% | 0 turns would be 200%, the round's par 100%, twice the par 0 (linear) |
| Health | +100% | the HP left after the fight, in % of the max |
| No damage | +50% | the fighter took no damage in the fight |
| Style | +10 / 20 / 40% | the biggest special Art done in the fight: Hyper / Super / Miracle (`ArtRecognized` + `DT_Arts` Kind) |
| Hits | +100% | the longest combo of the fight (the `ComboTotal` HIT count) over the fighter's `HitCap` (Vahn 14, Noa 18, Gala 14) |

Clearing the course adds `ClearBonus` (1000) × the multiplier × the HP left after the last fight. Every weight is a
property on the actor (`Muscle Dome|Score`).

- **Par**: the median turns of the smart player per round and fighter at the round levels (`--par` rebuilds them; they
  live in the course's `Par`). Fast fights score well, but a fighter is never compared with another's pace.
- **Hits per fighter**: Noa chains more hits per turn; over a fixed cap she ended 7% above the others in Master. Over her
  own cap the three medians are within 3%.
- **Max** (what the ranking accepts on load): every round with every bonus, plus the clear bonus with full HP.

`python Extras/muscle_dome_sim.py --score --runs 300`, courses that close (smart player / a casual one that picks at
random, never saves AP for a Miracle and never uses Spirit), median points:

| Course | Max | Vahn | Noa | Gala | Casual (median) |
|---|---|---|---|---|---|
| Beginner | 22240 | 11984 | 12933 | 11230 | ~10300 |
| Expert | 44480 | 24044 | 25343 | 23656 | ~21000 |
| Master | 218760 | 138075 | 140429 | 139178 | ~121000 (closes 0–2%) |
| Boss | 574400 | 359514 | 365194 | 358810 | — (does not close) |

Each course's range sits above the one before, so the **All** ranking orders by course first, then by how it was played.

The Rankings board shows, per run: place, player name (12 characters wide; the online board sends it, local runs show a
dash for now), fighter, course (on All), time, max hit and points; eight rows per page, up to 100 per tab. Ties go to
the faster run, then the older one (the board and the save's trim per course). LB / RB jump a page. Online, the
player's best run per tab sits in a fixed footer row with its place (`#214`), and their own rows in the list are
highlighted.

- **Time** = the fights only, from the start of each fight to its end, on the world's real-time clock; the round cards
  and tallies between fights do not count. It is shown, not scored.

#### Cheats (Cheat Engine)

- **Speedhack faster**: changes nothing. The score uses turns, HP, damage taken, Arts and hits, never the clock; and the
  speedhack speeds up the game's clock too, so a fight still measures the same game time.
- **Speedhack slower**: the command input has no timer in battle, so slow motion gives no edge in the score. It only
  shrinks the shown time (thinking time in slow motion counts less). If time ever counts, compare the game clock with
  the system clock per fight to catch it.
- **Memory editing** (HP, damage, the total) is the real hole: anything local can be changed while the game runs, and
  the run is then signed as valid. The save signature only stops editing the file. For the online board the answer is
  the server: it recomputes the score from the facts of each round, refuses what the course cannot give and holds the
  suspicious runs for a person to look at (see "Online"). Re-running the fights from the inputs (the battle is
  deterministic) is not built.

#### Infinity

`Content/Data/Waves/md_infinity.json` (not a waves file: LegaiaStudio cannot edit it) holds the rules and, for each of 124 enemies and 21 bosses,
three numbers per fighter: `[fair level, highest level, par]`. The fair level is where a good player wins 95% of the time and
ends with about 70% of the HP; above the highest one the fight ends in one turn. `muscle_dome_sim.py --infinity-pool` measures them again and keeps the rules.

- **Enemy**: each round draws one whose fair level is within `window` (4) of the round's, which climbs from 1 to `ladderTop` (50)
  in `ladderRounds` (30); the last `noRepeat` (8) are out. Every `bossEvery` (5) rounds comes the next boss of the list.
- **Level**: fair level x slack. `slack` starts at 115% (Noa 117%) and loses `slackDrop` (1) per round down to `minSlack` (50):
  from round 15 or so the fighter is always a little weak.
- **HP between rounds**: `heal` (20%), or `bossHeal` (40%) after a boss. The courses' formula grows with the round and would heal everything.
- **Score**: the same formula, multiplier 4, no clear bonus. A defeat goes to the ranking with the rounds cleared (signed too).
- **Caruban**, the first boss, is set by hand (`INFINITY_HAND` in the simulator): the measured level (19 for Noa on round 5) was too easy
  in the game. Now Vahn 15, Noa 15, Gala 14: a good player almost never falls there, a casual one 6 to 25% of the time.
- Out: Tetsu's training fights, Koru and Rogue (their scripts are not built yet), the Juggernaut, and Lapis (no fair level up to 400).

Simulated (`--infinity --runs 400`), the round where the run ends (median, 90th percentile, best) and its turns:

| | Good player | Casual |
|---|---|---|
| Vahn | 22, 24, 27 (68 turns) | 17, 21, 24 (58) |
| Noa | 23, 26, 30 (64) | 9, 15, 20 (26) |
| Gala | 20, 25, 29 (72) | 15, 20, 25 (59) |

The rules can be tuned by editing the file, with no plugin build.

### Part 8 — Online: ranking, balance from the server, statistics · **In progress**

The server is a separate, private project; its README holds the contract. In the plugin:
`Private/MuscleDome/JRPGMuscleDomeOnline.{h,cpp}` (signed requests, checked answers, the pack's signature, who this PC
is) and the "Online" block of `JRPGMuscleDome.cpp` (what is sent and when).

- **Setup**, on the actor in the game's map, category *Muscle Dome | Online*: `OnlineUrl`, `OnlineVersion`, `OnlineKey`,
  `PackPublicKey`. An empty `OnlineUrl` means no online at all: no question, no connection. The editor stays offline
  unless `bOnlineInEditor` is on. Never put the key in the plugin.
- **Terms**: asked once, before the first menu: a development build, some technical and usage data, **Accept** or
  **Decline**. Declining warns (a pop-up) that the online rankings are lost; the game is then played offline. Options has
  **Online** on / off: on shows the terms again, off shows the pop-up and stops sending; what the server already has stays. A new
  text needs `TermsVersion` + 1 in `JRPGMuscleDome.cpp`: everybody is asked again.
- **Feedback / Bug**: four categories and up to 500 characters (keyboard or controller), only on **Send**, also for who
  plays offline. A bug takes the PC configuration and the diary along; the others take only the text. The server filters
  the text again and limits how many each PC, each address and the whole day may send.
- **Diary** (`JRPGMuscleDomeDiary.{h,cpp}`): a Shipping build has no log, so `MD_LOG` writes the mode's messages and
  every fight's events to `Saved/MuscleDome/diary.txt` as well. The report has the end of the previous session (and says
  if the game closed by itself) and this one, without the Windows user name. Never write keys or the player id to it.
- **A run**: `start` opens it on the server, which gives a ticket (and draws the Infinity opponents). At the end the
  player types a name and the game sends turns, HP, special Art, combo and time per round, never the points. With no
  answer from the server the run is played anyway and goes only to the local ranking. A run that was opened but could
  not be sent waits in the save and goes the next time the game opens (tickets last 7 days).
- **Balance pack**: the waves of every course and, per fighter, the level of each round, the par and the bonus. It is
  signed (Ed25519) by a key that is not on the server; the game checks the signature, the version and that every
  opponent exists, and takes all of it or nothing. Order: the pack from the server, the last one downloaded, the
  actor's `Courses`. The formula of the score and the texts still need a new build.
- **Which PC**: an HMAC of the Windows installation id with `RankingSecret`. The Windows id itself is never sent.
  Deleting the save keeps the same player; reinstalling Windows makes a new one; two PCs cloned from one image can be
  the same one. Under Wine / Proton the id is a random one kept in the save instead (the prefix's id may not be unique),
  and the statistics show the system as `Linux/Proton - Windows ...`. The game cannot stop somebody who edits it from sending another id.
- **Testing the end of a run**: with the menu open in play, **Simular vitória** (actor's Details, *Muscle Dome | Debug*) or
  `JRPG.MuscleDome.Win [course] [fighter]` wins the course without fighting and opens the final screen, with the real name
  and send. Not in Shipping, not in this PC's ranking. The local test server takes it; the real one rejects it (no fight time).
- **Names**: 3 to 12 characters, filtered in `98_md_names.js` while typing and again by the server, which decides.
  The server's tests check that both give the same answer.

---

## Ultralight performance

The menu ran at 60 fps in Chrome and dragged in the game (95–117 ms per frame on the course and fighter screens, the
game itself at 60). Measured in PIE by toggling a 10 px square and timing the frames: **Ultralight repaints the whole
visible Muscle Dome screen on any change**, so the cost is the paint of everything on screen, not of what changed.
Style and layout took under 1 ms. What cost the most:

| On screen | Cost per frame |
|---|---|
| `filter` on the bars (`brightness`) | ~25 ms |
| `filter: drop-shadow` on the SVG marks | ~10 ms |
| blurred `box-shadow` (outer and inset) | ~11 ms |
| `filter` together with `background-clip` / `text-shadow` (the titles) | 166–198 ms |
| the Boss fire computed per pixel in JS (75k pixels) | ~100 ms |

The Ultralight D3D11 device was also created with the **D3D11 debug layer** in every non-Shipping build (editor and
Development), which validates each draw call; it is now off unless the game starts with `-ULD3DDebug`.

The remaining stutter was the hand-off to UE, not the page: one UI frame in five or six took 33 ms, with the Muscle
Dome on screen or with an almost empty page. Ultralight now draws into its own texture and copies each frame into the
shared one only when UE has released it (see `Docs/Reference/ULTRALIGHT_INTEGRATION.md`). `jrpg.UL.Stats 1` logs, once
per second, the UI thread's cost (Update/Render/Draw in ms) and what it sent to the GPU.

Rules the Muscle Dome CSS follows now (15–20 ms per frame on every screen):

- **No `filter`.** Dimming and the chosen flash are an `::after` overlay with a translucent colour.
- **No blurred shadows.** Hard offsets (`3px 5px 0`) and vignette gradients in the background.
- **No selection transitions.** Ultralight 1.4 repaints the whole page on any change, so each frame of a 0.18 s
  transition was a full repaint, and moving between cards felt delayed. The selection changes at once.
- **What a repaint costs** (`jrpg.UL.Stats 1`): about 20 µs per draw, plus ~1 ms. Every background layer, gradient,
  rivet, text run and rounded border is a draw, and `box-shadow` and `border` are also rasterized on the CPU into a new
  texture each frame. The course menu is ~234 draws (5.7 ms) when anything moves, ~290 draws and 77 layers (11–12 ms)
  while plates change state; an almost empty page is 1 draw (0.7 ms). The way out is Ultralight 2.0, whose GPU renderer
  repaints only the changed area (`GPUDeviceCaps::supports_partial_redraw`) and caches composited layers; in 1.4,
  fewer draws (decoration baked into images, `border-image` frames) is the only lever.
- **No `background-clip: text`.** Ultralight does not paint it: every title and plate name was invisible. The titles
  (`.md-fx`) and plate names (`.md-name`) are drawn once by `paintArt` in the JS, with the design's effects (steel
  gradient turning to rust, the rust and speck textures, the stepped shadows, the outline and the big shadow), and shown
  as an `<img>`. The text stays in the DOM, hidden, for the layout; it shows flat if the drawing fails. They are redrawn
  when the text, the font size or the stage zoom change.
- **Ultralight's canvas** draws gradients and patterns used as `fillStyle` in black, and `drawImage` under
  `source-atop` / `destination-in` paints nothing: the silhouettes are solid-colour text, `fillRect` under
  `source-atop` and plain `drawImage`; the metal is computed per pixel (`getImageData` / `putImageData`). A `<canvas>`
  left on screen is replayed every frame (75 ms with the titles as canvases, 16 ms as images): show a
  `toDataURL()` image instead.
- **`zoom`, not `transform: scale()`, to fit the 854×480 stage.** Text in an upscaled layer came out with jumbled
  letters ("8ROUNDS").
- **Lines in a tilted board** (the ranking header) are drawn 4 px tall with transparent edges; a 1–2 px border or
  `box-shadow` there comes out in steps. A `box-shadow` outside a translucent background is painted under the whole
  box (the selected option became a solid orange bar): use `inset`.
- **The Boss fire is a sprite sheet** (`images/muscledome/md_aura.png`, 32 frames that loop at 20 fps). It is made by
  `JRPGMuscleDome.bakeAura()` in Chrome from the same noise code; the sparks stay live on top. Re-bake after changing
  `AU` or the plate size. Infinity has its own aura, not fire: thin strands of light leave the bottom, climb both sides in waves and meet at the top,
  always along the edge, magenta inside and blue outside, with stars rising (`strandField`, `md_aura_infinity.png`, 48 frames, `bakeAura('infinity')`).
- **An SVG stroke with a gradient came out dark in the game** (the Infinity mark). The mark is an image, `md_infinity.png`, drawn in Chrome from
  `Extras/muscle_dome_infinity.svg`.

## Decisions

- 2026-12-22: the server sends the waves and the levels, so the game can be balanced without a download. Not the
  interface nor season cards.
- 2026-12-22: PC statistics only when the player says yes, apart from the ranking.
- 2026-12-22: the Infinity mode takes Custom's place on the menu and works (see "Infinity" in part 7). The enemies stay the game's
  own; the fighter's level follows each enemy, with a slack that shrinks every round. A run of about 45 minutes is the target.
- 2026-12-22: Options change the volumes and the overall graphics quality at once, and the resolution and display mode on confirm
  (stepping through them would switch the monitor's mode at each press). In the editor the quality only lasts for the play
  session and the resolution is not applied: it would change the editor itself.
- 2026-12-22: a level per round instead of one per course, low where the enemy is weak, so that no enemy falls in one turn. The
  opponents stay untouched. The fighter pick no longer shows the level. Targets for a good player: 80 / 60 / 40 / 20% (a course
  should take a few tries). Idea for later, not built: a bonus for a player who keeps losing the same course.
- 2026-12-21: no back / cancel on the menu; a cleared course goes back to the menu.
- 2026-12-21: balance by buffing the fighter, never the opponents: a level per fighter and course, and for Master / Boss
  levels past 99 with raised caps (Boss adds a % bonus). Lapis stays as in the story. Targets 85 / 70 / 45 / 25%.
- 2026-12-21: the fighter pick shows the level, the course bonus and the fighter's strong / weak points (icon + text).
- 2026-12-21: every won round restores the outcome row at a fixed 8%.
- 2026-12-21: our own score replaces the original's points table: base per round and course, with bonuses for speed
  (par per fighter), HP left, no damage, the biggest special Art and the longest combo (per fighter's cap).
- 2026-12-21: the Muscle Dome saves in its own slot (`MuscleDome`), apart from the story's. Ranking entries are signed
  (HMAC-SHA1 with the game's `RankingSecret`) and checked on load; a tampered entry is dropped.
- 2026-12-21: score system instead of EXP. The end-of-fight screen shows the HP restored and the points; no level
  progression.
- 2026-12-21: after the course the player picks Vahn, Noa or Gala; the pick fights alone at the course's level.
- 2026-12-21: Custom stays visible but unusable until the full customization (level, enemies, ...) exists.
- 2026-12-21: FIGHT! only on round 1.
- 2026-12-21: the menu is the shell over the wall camera (like the main menu), not a widget in the world.
- 2026-12-21: the Muscle Dome sounds (disc-derived) go into the repo's `Content/UI/SFX`, by the user's decision, against
  [ARCHITECTURE.md](ARCHITECTURE.md) rule 48.
- 2026-12-21: every course is no items, no magic, no equipment, no accessories (not implemented / no equip menu yet).
- 2026-12-21: the HP recovery uses the original's formula, tuned per course after simulating.
- 2026-12-21: every enemy is already in the game (models, animations, sounds); only VFX are missing.
- 2026-12-21: a grey "Multiplayer — Coming soon" card and an Options card in a row under the plates; language is the first
  option, one file per language, Muscle Dome texts only.
- 2026-12-21: cancel only steps back inside the menu (fighter → plates, options → plates), never out of it.
- 2026-12-21: the ROUND / FIGHT! cards stay in English in every language, like the announcer.
- 2026-12-21: a Rankings card between Multiplayer and Options. Local scores only (character name and points) until
  multiplayer brings online ones; an All tab first, most points on top, then one tab per course.
- 2026-12-21: only a cleared course enters the ranking; a game over records nothing.
- 2026-12-21: the Boss course is 15 story bosses (Caruban to Lapis, list in part 1); it is the hard course, with a
  red plate that catches fire when selected.
- 2026-12-21: the course waves files live in the repository (`Content/Data/Waves/`), so the system always knows where
  they are.
