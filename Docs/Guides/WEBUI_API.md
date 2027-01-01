# WebUI Shell — API and usage

The HTML UI runs as a **single shell** (`Content/UI/WebUI/shell.html`): one document loaded
**once** per session that stays alive the whole time. The menu, popups and every screen are
hidden sections inside it. Blueprints never build a URL or reload a page — they only call
functions.

## Blueprint functions (`WebUISubsystem`, category `JRPG|WebUI`)

| Function | When to call | What it does |
|---|---|---|
| `InitializeUIShell()` | Map/GameMode **BeginPlay** | Creates the permanent widget and loads the shell (idempotent — calling again is a no-op) |
| `ShowItemPopup(ItemName, ItemQty)` | Chest / item pickup | Shows the animated popup. Does **not** steal game input. The name comes from the DataTable row, the quantity from the chest's variable |
| `OpenMenu()` | Pause button (key or gamepad Start) | Opens the menu with animation, cursor and focus (keyboard + gamepad). Refuses while a dialogue is active |
| `CloseMenu()` | Closing the menu from code | Animates out and returns input to the game (Escape / B already do this themselves) |
| `OpenSaveLoad()` | Interact on the save statue | Opens Save/Load (choose Save or Load → 5×3 grid of 15 slots → detail card). Sends slot metadata to JS and focuses the UI |
| `OpenDialogue(Speaker, Text, Options)` | *Placeholder* | The node exists with its final signature; JS only logs for now |
| `OpenOptions()` | Options menu | Opens Options (Display/Audio/Game/Controller/Keybindings). Can be called from the game, from inside the pause menu, and from the main menu — it returns to the right origin on close. **Controls are still visual only** |
| `OpenMainMenu()` | Title map BeginPlay | Opens the main menu (a transparent section over the 3D scene). Sends version/build and disables "Continue" when no save exists |
| `SetUIState(NewState)` | Whenever the game context changes | Switches the global state (e.g. `DialogueActive` blocks the menu). Does not touch input |
| `GetUIState()` | Query | The current state (`HudOnly`, `MenuOpen`, `DialogueActive`, `OptionsOpen`, `SaveLoadOpen`, `ShopOpen`, `MainMenuOpen`, `DevMenuOpen`, `PartyOpen`, `ItemsOpen`, `BattleOpen`) |
| `ReloadShell()` | Dev only | Forces `shell.html` to reload (after editing the UI) without restarting the editor |
| `ExecuteJS(JSCode)` | Advanced / debug | Arbitrary JS in the shell. Data strings must be escaped with `JRPGWebUI::ToJSStringLiteral` |

**Minimum Blueprint setup:** BeginPlay → `InitializeUIShell` · Chest → `ShowItemPopup` ·
Pause → `OpenMenu`.

## Gamepad

With the menu open: **D-Pad / left stick** navigate (with hold-to-repeat), **A/Cross**
confirms, **B/Circle** closes, **LB/RB** switch tabs (options screen; **Q/E** on keyboard).

The mapping happens in C++ (`SUltralightBrowser::OnKeyDown`) and reaches JS as a semantic
action:
`handleUIInput('up'|'down'|'left'|'right'|'confirm'|'cancel'|'tab_prev'|'tab_next'|'list')` (`list` = Triangle / Y) —
the keyboard uses the same path. Opening the menu with Start is the game's Input Action
calling `OpenMenu()`.

## States (JS `UIState` + a C++ mirror)

`hud_only` → everything closed, the game has control. `menu_open` / `dialogue_active` /
`saveload_open` / `shop_open` / `main_menu` / `battle_open` open from `hud_only`; `options_open` opens from
`hud_only`, `menu_open` **and** `main_menu`; `saveload_open` also opens from `main_menu` (the
title's "Continue", locked to Load mode). The **item popup is not a state** — it is a passive
overlay that can appear in any situation.

**Internal UI transitions** (options closing and handing control back to the pause menu or the
main menu) do not go through `closemenu`: JS notifies C++ with
`onuistatechanged('<state>')`, which only syncs the mirror — focus stays on the UI and input
does not return to the game.

## Main menu actions

`OnMainMenuAction` (a `BlueprintAssignable` delegate on `WebUISubsystem`) hands the project
only what the plugin cannot resolve: **`newgame`** (`StartNewGame()` is already applied and
input already returned — the BP only does the `OpenLevel`) and **`quit`** (fired right before
`QuitGame`). `continue` and `options` are resolved inside the subsystem. Details in
[`MENU_AND_OPTIONS.md`](MENU_AND_OPTIONS.md).

## Battle command menu

The fight's command phase has a screen of its own (`battle_open`, `EJRPGUIState::BattleOpen`, the last
value of the enum). It is **not** opened by a Blueprint: `UJRPGBattleUISubsystem` (a world subsystem,
nothing to place) opens it when the scene is up and a round waits for a hero's command, and closes it
when the round plays. The flow, the rules and the C++ side are in
[`BATTLE.md`](BATTLE.md#13-battle-ui); this section is the JS↔C++ contract.

`UWebUISubsystem` side (C++ only, no Blueprint node — the battle UI is the only caller):

| Function | What it does |
|---|---|
| `OpenBattleUI()` | `HudOnly` → `BattleOpen`, focuses the UI (keyboard/gamepad; the cursor stays hidden), `JRPGBattle.open()`. False if another screen is open (the pause menu, for instance): the fight then keeps only the debug prompt and the console commands |
| `UpdateBattleUI(ViewJS)` | `JRPGBattle.render(<view>)`. The view is an object literal built by `FJRPGBattleMenu::BuildViewJS` (every string through `ToJSStringLiteral`) |
| `CloseBattleUI()` | `JRPGBattle.close()` and the input goes back to the game, right away (the round is about to play) |
| `OnBattleUIInput` | Native multicast delegate `(Action, A, B)`: every press from the JS. Its only listener is `UJRPGBattleUISubsystem`, which validates it (rule 22) |

**C++ → JS**

- `JRPGBattle.open()` · `JRPGBattle.close()` · `JRPGBattle.render(view)` ·
  `JRPGBattle.preview('start'|'escape'|'command'|'attack'|'target'|'tactics'|'final')` (browser test only:
  fake data, the presses go to the log).
- `view`:

```js
{
  screen: 'start'|'escape'|'tactics'|'command'|'attack'|'target'|'final',
  round: 1, sfx: 'Select',                 // sfx: the sound to play with this screen ('' = none)
  crumbs: ['Begin', 'Vahn', 'Attack'],     // top-left breadcrumb
  party: [{name, lv, hp, maxhp, mp, maxmp, ap, maxap, alive}],   // the strip at the bottom
  focus: 0,                                // index in party of the hero being commanded, -1 = none
  dpad: { left, up, right, down },         // each {label, enabled, cost} or null (not drawn)
  refusal: '',                             // why the last press did not count (the core's or the menu's)
  art: {chips:[{label, cost}], gauge, left, slots, slotsLeft} | null,   // the input window (Attack / Target)
  targets: {list:[{name}], cursor} | null,                              // Target ("Frog A", "Frog B")
  tactics: {rows:[{name, pick}], options:[…], row, confirmRow, confirm} | null,
  summary: [{who, what, target}],          // the Final screen: "Vahn | Attack | Frog A"
  autobattle: {on, pending},               // pending: the Start screen is counting down to the auto round
  artlist: [{name, kind:'miracle'|'hyper'|'super'|'regular', ap, cost, known, dirs:['left'|'up'|'right'|'down', …]}] | null
                                           // Attack screen only (the input window): the hero's known Arts for the Triangle
                                           // panel, already sorted (Miracle always first, then Hyper, Super, Regular; more AP
                                           // first); kind colours the name and arrows; cost = the Art takes AP (shown "-N"),
                                           // else it gives AP (shown "N"); dirs already follow the hero's hand
}
```

The Arts list (`#bt-list`) is screen-only state: Triangle (`handleUIInput('list')`, keyboard **E**) closes and opens it (it
starts open), L1 / R1 (`tab_prev` / `tab_next`, keyboard **Q / R** or PageUp / PageDown) change the page, five Arts per page, no
wrap; the d-pad keeps typing while it is open. It only shows the Arts that can still be completed with the gauge that is left.
None of it reaches C++. The Attack screen also opens with the hero's last chain of this fight already typed
(`FJRPGBattleMenu::PrefillButtons`, cut to what fits this round's gauge; Confirm repeats it, the first direction pressed
replaces it with the new input); Cancel clears that prefilled chain **all at once**, while buttons typed by hand afterwards come
off one at a time.

The action bar names the Arts the typed buttons already make, and the hero's card previews the AP. That recognition is a trimmed
copy of `UJRPGArtsRules::BuildChain` in `95_battle_arts.js`, **drawing only** (the C++ never reads it): if the rule changes in
C++, change it there too, or send the chain's Arts in `view.art` and delete the file. An `artlist` entry may carry `known: false`
(not in the hero's list, but it fires if typed: `???` on the bar for a Regular Art or a Miracle, the name for a Super; never in the
list). A Super is only sent when the hero knows every Art inside it (`UJRPGArtsRules::GetTypeableArts`).

`dpad.*.enabled` false = drawn grey and not selectable. The game rules
(what fits in the gauge, which direction is which button for a left-handed hero, who can be targeted,
whether the fight can be escaped) are already decided in the view — the JS never infers (rule 39).

**JS → C++** — one bridge function for the whole menu: `bridge.onbattleinput(action, a, b)`

| `action` | Sent by |
|---|---|
| `'up'` `'down'` `'left'` `'right'` | keyboard arrows / WASD, gamepad d-pad / left stick, a click on a d-pad button (the button's direction) |
| `'confirm'` / `'cancel'` | Enter / Space / A, and Esc / Backspace / B (Esc arrives through `triggerAnimateOutAndClose`) |
| `'pick'`, `a`, `b` | A click that chooses by position (never the mouse hover): on Target `a` = the enemy (index in the living list); on Tactics `a` = the row (the last row is the Confirm button) and `b` = the option |

The files: `95_battle_kit.js` (the cards, bars and digits shared with the HUD), `95_battle_banner.js` (the Arts banner; its words, images and
letter outlines come from `Extras/generate_art_banners.py`, where `SIZE` sets how big it is), `95_battle_arts.js`, `96_battle.*`,
`97_battle_hud.*`; the textures are in `images/battle/v2`. Everything sits in a `.b2` stage scaled with **`zoom`**, not
`transform`: in Ultralight, text inside a second `scale` comes out small and spread. The block and Art sounds are disc assets of
the host project (`/Game/Legaia/Battle/Party/Sounds/UI_*`, one per pitch step); without them the menu is only silent.
The previous battle UI is kept in `src/backup_battle_v1` (its README says how to put it back; no C++ build needed).

## Render rules that must not be broken

- **`#ul-repaint-anchor`** (1px, alpha 0.02, in `shell.template.html` + `05_shell.css`) keeps
  the page from ever being empty. Without it, hiding the last section leaves Ultralight with
  no draw commands and the final frame is never presented — the UI freezes on screen. The
  `kickUIRepaint()` helper (`00_core.js`) runs after every close as a safety net.
  **Do not remove.**
- **`setInterval` does NOT fire reliably in-game** (it works in a browser and in Node, and
  fails in the game). For visible periodic updates, use a `requestAnimationFrame` loop that
  only touches the DOM when the value changes — the pattern used by `fpsMonitor` and
  `playtimeTicker` (`10_menu.js`). One-shot `setTimeout` works normally.
- **`radial-gradient(ellipse ...)` is NOT reliable**: Ultralight ignores the aspect ratio and
  draws a **circle** — correct in Chrome, a blob in game (which is what happened to the tab
  and main-menu flare). For soft glow use **`box-shadow`** (blur + spread), and for horizontal
  falloff use **`linear-gradient`**. `radial-gradient(circle, …)` on small elements
  (particles) is still fine.
- **Responsive scaling**: layouts are a fixed 1920×1080 canvas scaled by `--scale-factor`,
  recomputed by `updateUIScaleFactor()` (`00_core.js`) on load, on window resize, and when
  opening the menu or the save screen.

## Editing the UI (workflow)

1. Edit the sources in `Content/UI/WebUI/src/` (css/, sections/, js/ — the numeric prefix is
   the concatenation order).
2. `python Extras/build_webui.py` → regenerates `shell.html` (**never** edit the shell
   directly).
3. In PIE: call `ReloadShell()` to see the change without restarting the editor.
4. Quick test outside the game: open `shell.html` in Chrome and use the console
   (`JRPGUI.openMenu()`, `showItemPopup('Potion', 3)`, …). The bridge is offline and sounds
   fall back to HTML5 audio.

## Fonts

Local, no CDN: `Content/UI/WebUI/fonts/` — **Cinzel** (general UI) and **MedievalSharp**
(dialogue/popup), declared via `@font-face` in `00_global.css`. The battle's **Grenze** and **Fira Sans Extra
Condensed** (fixed-weight files: Ultralight breaks the variable Grenze) are in `96_battle.css`, the Muscle Dome's own in `98_muscledome.css`;
**Kaisei Tokumin** comes last in each of its font stacks, for the Japanese letters.
`python Extras/download_fonts.py` verifies and downloads them (`--check` only verifies).

## Battle HUD layer

`97_battle_hud.*`: a layer that draws over the fight in **any** UI state (`hud_only` included) and takes no input of its own.
The C++ calls it through `UWebUISubsystem::CallBattleHUD(JSCall)` (C++ only), which runs `JRPGBattleHUD.<JSCall>` if the layer
exists. The battle intro uses it (`UJRPGBattleUISubsystem`), and the victory results screen (`UJRPGBattleSceneSubsystem`), which
is the one part that talks back to the bridge.

- `JRPGBattleHUD.intro({groups: [{name, x}], line})` — the enemy names of the intro: one label per group (`'Killer Bee * 3'`),
  centred at `x` (a 0..1 fraction of the screen width, where the group stands; the JS maps it onto the 1920 canvas), labels that
  touch pushed apart evenly, kept 36 px from the edges; `line` is the formation line across the top (`''` = none).
  Also per group: `el`, `lv` (the `_lvN` of the key), `capture`, `boss` (the cinema intro: black bars and a huge name).
- `JRPGBattleHUD.introBars()` — only the black bars, sent when the camera sweep starts against a boss; `intro` adds the name after it.
- `JRPGBattleHUD.introHide()` · `JRPGBattleHUD.reset()` · `JRPGBattleHUD.preview()` (browser test only).
- The fight in progress (`UJRPGBattleUISubsystem::HandleBattleEvent`): `numbers([{id, value, x, y, h}])` (every hit
  number in the air, sent each logic frame while there is one; middle, top and height as 0..1 fractions of the screen; an id missing
  from the list is cut in two and removed; the digits are drawn with the font `GrenzeNum`, Grenze 700 italic with the lining figures in place of the
  old-style ones, because Ultralight ignores `lnum`; outline, shadow and the red to yellow gradient are painted once per digit on a canvas: `BattleKit.digits`) · `hp({slot, name, hp, maxhp, from})` (the hero under attack:
  the card in the bottom right corner, from `from`; with `mp`, `maxmp`, `ap`, `maxap` and `gained`, the AP won in this action) ·
  `foe({slot, name, lv, hp, maxhp, el, capture, boss})` (the enemy a hero is attacking; a boss gets the big
  bar at the top instead of the plate) · `summary({hits, damage})` (the end of one combatant's action: the
  `HIT` / `TOTAL` counter, which has been counting the new ids of `numbers`, stays at these values until `combatHide`) · `art({name} | {banner: 'new' | 'hyper' | 'super' | 'miracle'} | null)` (the Art's name, or the
  `... ARTS!!` banner of `95_battle_banner.js`, with the host sound `UI_Art_Banner`; `null` starts its exit, and it leaves on its own) · `combatHide()` · `previewCombat()` (browser test only).
- `JRPGBattleHUD.results({split, gold, sounds: {tick, levelUp}, cards: [{name, lvBefore, lvAfter, expBefore, gained,
  thresholds, hp, maxHpBefore, maxHpAfter, mp, maxMpBefore, maxMpAfter}]})` — the victory results screen, on the whole window
  (not the 1920 canvas; the card, Gold and Skip are drawn in canvas px scaled by `--scale-factor`): one column per card, in the
  arena's `VictoryColumnOrder` (Noa, Vahn, Gala); with `split` the columns match the engine's split-screen views and only the
  dividers between them are drawn. After a short wait (the camera cut), one card at a time: the gained EXP counts down while `Next` counts down and
  `Total` counts up, with the counter tick (`sounds.tick`, an asset path; `bridge.playsfx` loads a name starting with `/` as a
  path); crossing `thresholds[i]` (the total EXP of each level from the current one + 1; empty at the cap) shows **Level up! +N**
  (`sounds.levelUp`) and `Next` restarts. Gold counts up at the bottom centre with the first card, next to
  the fight's EXP (the sum of the cards, or `exp`). `exp` is the fight's EXP before the split; `expFrom`, per card, the total EXP
  where the current level starts. **Skip** (click, or confirm / cancel) jumps to the end.
  `resultsHide()` · `resultsActive()` · `resultsInput(action)` · `previewResults()` (browser test only).
  - For the input the C++ opens the battle state without the menu section, `UWebUISubsystem::OpenBattleUI(false)` →
    `JRPGBattle.open({hidden: true})`; `JRPGBattle.handleInput` hands confirm / cancel to `resultsInput` while the screen is up.
  - JS → C++, through `bridge.onbattleinput`: `'results_done'` (the last card finished counting; the C++ waits
    `VictoryResultsLingerSeconds` and leaves the fight) and `'results_skip'` (the fight leaves on the next frame).

## Muscle Dome

`98_muscledome.*`: the standalone Muscle Dome mode (`muscledome_open`; plan in [MUSCLE_DOME.md](../MUSCLE_DOME.md)). The
section has **no background**: it is drawn over the camera that films a wall of the map, so the wall is the background.
The stage is 480 tall and its width follows the screen (16:9 to 21:9). Opened only from `hud_only`. The C++ side is
`AJRPGMuscleDome` (placed in the map): it calls the screens through `UWebUISubsystem::CallMuscleDome`, which takes the focus
and enters `EJRPGUIState::MuscleDomeOpen` when the section is closed; each `release()` (before a fight) gives the input back
with `closemenu`. In the browser the bridge is offline and only logs.

Flow: Welcome → course plates (with **Multiplayer**, grey and never selectable, **Rankings** and **Options** in a row
under them) →
fighter → `'start'` → round card → fight → tally → next round card ... → course clear or game over → plates again. There is
no way out of the plates: the mode is the whole build. Cancel only steps back (fighter, rankings or options → plates).

**C++ → JS**

- `JRPGMuscleDome.open({courses, fighters, lang, intro, ranks, settings})`: "Welcome to the Muscle Dome!" slams in over black, the black
  fades out with it (the map shows), then the title, the course plates and the bottom row. `intro: false` skips the
  Welcome.
  - `courses`: `[{key, name?, rounds, stars, kind, bonus?}]`. `kind` is `''`, `'boss'` (skull mark) or `'infinity'` (diamond
    plate with the infinity mark; no fixed number of rounds). `stars` is the star count of a plain course. `bonus`
    (a number or `{vahn, noa, gala}`) is the course's % boost
    on the fighter's HP and stats; when set, a red **Bonus +N%** seal sits on the portrait's corner. The `'boss'` plate is red-hot steel; selected,
    it catches fire on all four sides: a `<canvas>` in `.md-aura`, over the plate, burning a ragged band along its
    edges (up to 18 px in) and leaving the centre clear; the plate's face is in `.md-face`, whose rim glows when selected, drawn with the flame noise of the VFX Lab's `AnimeAura` shader around
    the card's rounded rectangle, plus a halo and sparks. It draws every 33 ms
    only while the Boss plate is selected on the course screen; `JRPGMuscleDome.auraCost()` gives the last frame's
    cost in ms (about 9 ms in Chrome).
  - `settings`: `{quality: 0-3 (-1 = custom), res: '1920x1080', resList: [...], desktop, mode, master, music, sfx}`.
  - `fighters`: `[{key, name?, traits?}]`, default Vahn, Noa, Gala; the portrait is `images/<key>.png`. `traits` is the
    fighter's strong and weak points, up to three `[stat, sign]` (`stat` in `hp atk def spd agl bal`, `sign` +1 / -1 / 0),
    shown as icon + text chips (`+ATK` green, `-HP` red, `Balanced` amber for sign 0). Default: Vahn `+atk +spd -def`; Noa
    `+spd +agl -hp`; Gala `+atk +hp -spd`. Texts `stat_*` and `bonus` are in the language files.
  - `lang`: the saved language code. Without it the JS uses its `localStorage`, then English.
  - `ranks`: the saved scores of cleared courses, `[{course, fighter, points, time?, hits?, name?, mine?}]` (course and fighter are keys; `time` = the fights' time in
     ms, `hits` = the run's longest combo, `name` = the player's name, up to 12 characters, for the online board;
     `mine` = the player's own run, highlighted; missing values show a dash). Order: most points, then least time, then
     the order received. Each tab shows at most 100.
   - `me` (online only): the player's best run per tab with its place, `{all: {place, ...row}, beginner: {...}, ...}`.
     It is shown as a fixed footer row; a tab without an entry says the player has no score there. Without `me` (local)
     the board has no footer. The Rankings panel sorts
    them, most points first: an **All** tab (every course) and one tab per course. The Infinity tab adds a column with `rounds`, the rounds cleared.
  - A missing `name` comes from the language file (`course_<key>`, `fighter_<key>`).
- `JRPGMuscleDome.roundCard(n)`: ROUND n before each fight; only round 1 adds FIGHT!. When the card ends the section
  closes itself (state `hud_only`, `closemenu`) so the battle can open, then sends `'round_done'`.
- `JRPGMuscleDome.tally({round, hp, hpMax, rows: {round, turns, outcome}, points, total})`: after a won round. `hp` is
  the HP before the restore, `rows` the HP each line restores (the bar fills with them, capped at `hpMax`), `points` the
  round's points and `total` the running total already including them. Confirm speeds the count up.
- `JRPGMuscleDome.courseClear({total, time?, hits?, register?: {name}, note?})`: COURSE CLEAR! and the final score. With
  `register` the name keyboard comes next (`name` already typed in); `note` (`'offline'`, `'update'`) says why the run stays local.
  `gameOver` takes `register` and `note` too.
- `JRPGMuscleDome.registered({status, place?, placeAll?, points?})`: the answer to `'register'`: `ok`, `review`, `queued`,
  `rejected`, `update`, or `bad_name` / `name_taken` (back to the keyboard).
- `JRPGMuscleDome.onlineRanks(key, {top, me} | null)`: the answer to `'ranks'`; `null` = no connection.
- `JRPGMuscleDome.setCourses(courses)`: the balance changed (same list as in `open`). `open` also takes `online: {mode}`
  (-1 not asked yet, 0 declined, 2 accepted; missing = no online, and no Feedback button) and `version`.
- `JRPGMuscleDome.feedbackSent('ok' | 'offline' | 'wait' | 'short')`: the answer to `'feedback'`; only `ok` clears the text.
- `JRPGMuscleDome.gameOver({rounds, total}?)`: GAME OVER straight on the wall, no dark background; with the argument (Infinity), a board with the
  rounds cleared and the final score.
- `JRPGMuscleDome.setSettings(settings)`: what the options hold after a `'setting'` `display` (same object as `settings` in `open`).
- `JRPGMuscleDome.menu()`: back to the plates with the title slam, no Welcome.
- `JRPGMuscleDome.setRanks(ranks, me?)`: replaces the score list (after a run, before `menu()`).
- `JRPGMuscleDome.wall(on, aspect?)`: the UI went to a mesh in the world (`AJRPGMuscleDome::WallScreen`) or came back to
  the screen. On the wall the stage keeps the mesh's aspect (default 16:9) in the middle of the page, and the material
  crops the rest. Sent again every 0.25 s while on; repeating it costs nothing.
- C++: `UWebUISubsystem::SetUIOnWorldSurface(bool)` stops drawing the shell on screen while its texture
  (`GetUITexture()`) keeps receiving frames, for a material in the scene. Input is unchanged.
- On the Rankings board, left / right change the tab, up / down scroll one row, `tab_prev` / `tab_next` (LB / RB, Q / E)
  jump a page of 8; the hint shows the rows in view (`1–8 / 100`). `preview({online: true})` fills it with 130 runs
  per course and a footer.
- `JRPGMuscleDome.close()` · `JRPGMuscleDome.preview({lose})` (browser test only: sample courses, plays the C++ part
  with fake fights; `lose: n` loses round n).

`roundCard`, `tally`, `courseClear`, `gameOver` and `menu` reopen the section themselves when it is closed.

**JS → C++**, through `bridge.onmuscledome(action, a, b)` (both arguments reach the C++ as text; `AJRPGMuscleDome` checks
every one against the run's phase and refuses the rest):

| Action | a, b | C++ answers with |
|---|---|---|
| `'menu_shown'` | | start the menu music (`MenuMusic`); sent when the plates come in, after the Welcome or back from a run |
| `'start'` | course index, fighter index | build the party, then `roundCard(1)` |
| `'round_done'` | round | start the fight |
| `'tally_done'` | round | `roundCard(n + 1)`, or `courseClear()` after the last |
| `'clear_done'` | | save the run's score, `setRanks(...)`, then `menu()` |
| `'gameover_done'` | | `menu()` (a lost run is not ranked) |
| `'online'` | mode (0 or 2) | save the player's choice |
| `'feedback'` | `bug` / `idea` / `balance` / `other`, text | send it, then `feedbackSent(...)` |
| `'register'` | name, `''` = no | send the run, then `registered(...)` |
| `'ranks'` | `all` or a course key | `onlineRanks(...)` |
| `'language'` | language code | save it (pass it back as `lang`) |
| `'setting'` | name, value | `master` / `music` / `sfx` (0-100) and `quality` (0-3): apply and save. `display` (`1920x1080:0`; 0 fullscreen, 1 borderless, 2 windowed): apply, save and answer `setSettings(...)`. Only with the menu open |

**Languages**: one file per language in `src/lang/muscledome.<code>.js`, each registering a table on
`window.JRPGMuscleDomeLang`. English is the reference; a missing key falls back to it. The options cycle through every
registered language (`en`, `pt`, `es`, `id`, `de`, `ja`). `build_webui.py` warns when a language's keys or `{variables}` differ from the English, and puts `src/lang/` in the script before `src/js/`. Only the Muscle Dome's texts live
there.

Input: left / right / up / down, confirm, cancel, and `tab_prev` / `tab_next` on the Rankings tabs (Q / E, LB / RB);
keyboard locally in the JS (arrows / WASD, Enter / Space, Backspace or Escape, Q / E; in the game Escape comes through
`triggerAnimateOutAndClose`), the gamepad through `handleUIInput`. No mouse (`pointer-events: none`). Cancel goes back from
the fighter pick to the plates (the course stays selected) and closes Rankings and Options; the hint bar shows **Back** on
those three. The plates have no way out. The name and the feedback text come from `keypress` (the finished character, with
accents); their `keydown` must not be cancelled, and in Ultralight its `key` is the US layout's.
Sounds: `Next` / `Select` / `Cancel`, plus `SFX_MD_Hit`, `SFX_MD_TallyCoin`, `SFX_MD_TallyCoinLast`, `VO_MD_Welcome`,
`VO_MD_Round_01`..`16` (no voice past 16), `VO_MD_Fight` and `VO_MD_GameOver` in `Content/UI/SFX`. The voice lengths are
in `VO_MS` (the JS cannot hear when a sound ends). Fonts `Anton`, `Bungee`, `Kaushan Script` (`download_fonts.py`; a
hidden `#md-fontload` uses them from the opening, so the text is measured with the real font); textures in
`images/muscledome/`.

## Contracts C++ calls in JS (do not rename)

`showItemPopup(name, qty)` · `JRPGUI.openMenu()` / `JRPGUI.closeMenu()` ·
`openDialogue(speaker, text, options)` · `openOptionsScreen('<origin>')` (origin =
`hud`/`menu`/`mainmenu`) · `JRPGMainMenu.open({hasSaves, version, build})` ·
`setBuildInfo(version, build)` · `UIState.set('<state>')` · `resetUIShell()` ·
`handleUIInput('<action>')` · `triggerAnimateOutAndClose()` (Escape) ·
`JRPGBattle.open()` / `JRPGBattle.render(view)` / `JRPGBattle.close()` (the battle command menu, see above) ·
`JRPGBattleHUD.intro(data)` / `JRPGBattleHUD.introHide()` (the battle HUD layer, see above) ·
`JRPGMuscleDome.open(data)` / `.roundCard(n)` / `.tally(data)` / `.courseClear(data)` / `.gameOver()` / `.menu()` / `.close()` (see [Muscle Dome](#muscle-dome)) ·
`updateCharacterStatus(charId, level, hpCur, hpMax, mpCur, mpMax, apCur, apMax)` ·
`updateGoldTime(gold, playtimeSeconds)` (CoreSubsystem data; playtime in RAW SECONDS — JS
formats it and keeps the seconds ticking while the menu is open) ·
`JRPGSaveLoad.open(slots[, {mode, returnTo}])` / `JRPGSaveLoad.updateSlots(slots)` /
`JRPGSaveLoad.onSaveResult(i, ok)` — `{mode:'load', returnTo:'mainmenu'}` is the title's
"Continue": it opens straight into the grid in Load mode and returns to the main menu on
cancel.

## JS→C++ (through `window.ue.uebridge`)

`onuiready` (shell boot) · `closemenu` (return input) · `onmenuoptionselected` ·
`playsfx` (`Open`/`Close`/`Next`/`Cancel`/`Select`/`Item`) · `echo` ·
`onsaveslot(i)` · `onloadslot(i)` (JS hides the screen BEFORE calling; C++ restores input and
does the `OpenLevel`) · `onshopbuy` / `onshopsell` ·
`onmainmenuaction('newgame'|'continue'|'options'|'quit')` ·
`onuistatechanged('<state>')` (internal UI transition, does not return input) ·
`openurl(url)` (opens in the SYSTEM browser; http/https only) ·
`onpartytoggle(key, activate)` · `onitemdiscard(id, qty)` · `onsetdifficulty(value)` (the
`EJRPGDifficulty` **value** — 0 Normal, 1 Hard, 2 Juggernaut, 3 Easy — not the position on
screen; `JRPGOptions.setDifficulty(value)` is the C++→JS side) ·
`onsetbattlecamera(value)` (the Battle Camera option: 0 Close, 1 Normal, 2 Far = `EJRPGBattleCameraOption`;
`JRPGOptions.setBattleCamera(value)` is the C++→JS side, sent when the options open) ·
`ondevcommand(line)` · `onbattleinput(action, a, b)` (the battle command menu: the six semantic
actions plus `'pick'`; see [Battle command menu](#battle-command-menu)).
