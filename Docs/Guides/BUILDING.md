# Building and Packaging

First-time setup (prerequisites, Ultralight SDK, WebUI generation) is in
[`SETUP.md`](../../SETUP.md) at the repository root. This page covers the packaging step
itself.

## The normal path

```bash
python Extras/build_plugin.py
```

It asks what to compile (`--target` skips the menu):

| Option | `--target` | Compiles | Use it to |
|---|---|---|---|
| 1 (Enter) | `editor` | Editor | Test in the editor or in standalone, and before `package_game.py` |
| 2 | `dev` | Game, Development | Check that the code compiles; produces nothing to install |
| 3 | `shipping` | Game, Shipping | Same, for Shipping |
| 4 | `all` | All three | Check everything, or hand the packaged plugin to someone else |

Option 1 is enough before packaging the game: `package_game.py` compiles the plugin again, from the
`Source/` installed in the project. `--non-interactive` asks nothing, does not install, and defaults to `all`.

The script:

1. Isolates the source into a working folder next to the plugin (`CODE/5.9/Build/TempSource`),
   so `Binaries/` and `Intermediate/` from your dev tree do not poison the package.
2. Runs `RunUAT BuildPlugin` (options 2 and 3 call `Build.bat` instead, and stop here).
3. Cleans the generated `HostProject` out of the result.
4. Copies the packaged plugin into the target project's `Plugins/JRPGFramework`. The project's
   `Source/` is wiped first (a file deleted from the repo would stay and break the game build), and
   the package's `Intermediate/` is not copied: its `.obj` files carry the temporary host project's
   path in the PCH symbol, and mixed with the project's own they made the game link fail
   (`LNK2011`). If that happens, delete the project's
   `Plugins/JRPGFramework/Intermediate/Build/Win64/x64/UnrealGame`.

To package the game (the Muscle Dome map only, by default), after the plugin build:

```bash
python Extras/package_game.py [--config Shipping] [--map /Game/...] [--out D:\Builds\MuscleDome]
```

It runs `RunUAT BuildCookRun` (build, cook, pak + IoStore, archive) and waits for Enter at the end.
The archive folder is not cleaned: delete it before a package that drops files.

To hand the game out, always zip it with `Extras/zip_release.py`, after the release folder has its final name and
launcher. Double-click it and drag the folder into the window (or pass the path on the command line).

It extracts every file again and compares it with the folder; the zip only gets its final name when all of them match.
Files the game writes when it runs (saves, logs, `.localstorage`) stay out. It prints the SHA256: after the upload,
download the zip and drag it into the same window, which checks it and prints its SHA256. The first public zip, made with a file manager, had
one wrong byte in `libcef.dll` and failed to extract.

Two paths at the top of the script come from the original machine and will likely need
adjusting in your clone:

```python
ENGINE_DIR          = r"D:\JOGOS\UE_5.9"
PROJECT_PLUGINS_DIR = r"D:\JOGOS\PROJETOS UNREAL\5.9\Legaia\Plugins\JRPGFramework"
```

## Manual equivalent

```powershell
& "D:\JOGOS\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat" `
  BuildPlugin `
  -Plugin="<path>\JRPGFramework\JRPGFramework.uplugin" `
  -Package="<path>\JRPGFramework_build" `
  -nocompileuat
```

The output folder is what you drop into any UE 5.9 project's `Plugins` directory.

## Regenerating the WebUI

The UI shell is generated, never hand-edited:

```bash
python Extras/build_webui.py
```

Edit the sources under `Content/UI/WebUI/src/` and re-run it. See
[`WEBUI_API.md`](WEBUI_API.md).

## Warnings in the build log

A clean build prints **no compiler warnings from this plugin**. Two kinds used to show up, and
neither came from our code:

- **~150 × `C4996` inside engine headers** (`Class.h`, `WorldSubsystem.h`, `Character.h`...):
  the engine's own headers override functions Epic marked deprecated. They appeared once per
  `.cpp`, because every file includes those headers. The module's private PCH,
  `Private/JRPGFrameworkPCH.h` (`PrivatePCHHeaderFile` in the Build.cs), reads them once with
  the deprecation warning off and turns it back on — so a deprecated call in **our** code still
  warns. If a new engine header starts warning, add it to that block; never switch deprecation
  warnings off module-wide.
- **A complaint about the Visual Studio compiler version** — the machine, not the code. UE 5.9 bans
  MSVC 14.51: install the v14.50 toolset ([`SETUP.md`](../../SETUP.md#1-prerequisites)).

## Things that break the packaged build

- **Missing `RuntimeDependencies`.** UE's staging copies only cooked `.uasset`/`.umap` from
  a plugin's Content folder. Raw files (html/ttf/png) are excluded unless declared in
  `JRPGFramework.Build.cs`. Without that, the packaged build has no `shell.html` and the UI
  is invisible — while the editor works fine, because it reads straight from the project.
  They are staged as `UFS`, inside the (encrypted) `.pak`, so players cannot edit the Muscle Dome
  waves or the shell. Ultralight reads them through `FUltralightUEFileSystem`
  (`UltralightRenderThread.cpp`), which goes through UE's file layer (pak first, then disk); AppCore's
  `GetPlatformFileSystem` only reads loose files. The Ultralight DLLs and `resources/` stay loose.
- **DataTables loaded by path.** `UCoreSubsystem::ResolveDataTable` loads `/Game/Data/DT_*` by
  name, so nothing references them and the cooker leaves them out unless `/Game/Data` is in
  *Project Settings › Packaging › Additional Asset Directories to Cook*.
- **Hero battle clips loaded by name.** `UJRPGArtSequenceLibrary::LoadHeroClip` builds
  `AS_<Hero>_Battle_<Clip>` next to the battle mesh, so nothing references the clips: put the heroes'
  folder (`/Game/Legaia/Battle/Party`) in *Additional Asset Directories to Cook*, or the hero stays in
  idle and the shouts tied to the steps are silent.
- **Assets that only a C++ default points to** (a `TSoftObjectPtr` default equal to the class's is
  not saved in the map or the BP): list them in a `PrimaryAssetLabel` with *Always Cook*, and register
  the `PrimaryAssetLabel` type with `bIsEditorOnly=False` in the Asset Manager settings (the engine
  default is `True`, which only labels chunks and cooks nothing).
- **Reading the screen.** In a packaged game the viewport draws straight into the window's backbuffer,
  which is bound only during `FViewport::Draw`; `ReadPixels` outside it reads a null texture (grey).
  `UJRPGBattleTransition::CaptureViewport` reads from inside a draw (`OnViewportRendered`).
- **SDL3.dll.** Loaded by hand from `Content/ThirdParty/SDL3/` and staged loose next to the game. Without
  it the game still runs, with XInput gamepads only (`LogJRPGGamepad` says so).
- **Ultralight DLLs.** They are delay-loaded and copied by the Build.cs into both the
  plugin's and the host project's `Binaries/Win64`.
