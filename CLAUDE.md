# Vegas 2 House Rules

## Design document
The canonical design doc for Vegas 2 House Rules is this Claude Doc:
https://claude.ai/artifact/JrUCJYCiDXR598xmqYYoWr

- Access it with the Claude Docs connector, not WebFetch.
- Read the relevant section before starting work on a feature.
- Update a feature's status only once the feature is finalized, not while work is in progress.
  When a finding settles an open question, update the doc in place. Keep edits small.
- Ask me before changing design decisions or presets.
- Don't keep a second copy of the design in this repo.

## READMEs
README.md is human-written: read it, never edit it. Agent documentation goes in README_AGENTS.md.

## Branches
- `dev` is the working branch: commit work there.
- `master` only moves at release milestones, when I say so, with a merge commit from `dev`:
  `git checkout master` then `git merge --no-ff dev`, never a fast-forward. Never commit to or
  update `master` otherwise.

## Issues
F9 in a debug build reports an issue: a row in `docs/issues.tsv` and a folder `docs/issues/NNN`.

- A resolved issue is cleared from the repo: once the fix is checked, delete its row and its folder, in the
  same commit as the fix. Don't keep it with a "fixed" status.
- The commit is the only record, so its message says what the issue was, its cause and what was done.
  Describe the issue instead of citing its number: numbers are reused after clearing.

## Build
Run `build.bat` from PowerShell (`& .\build.bat`); Git Bash can't run it directly. Output is
`build\dinput8.dll` plus a copy of `HouseRules.ini`. A "'vswhere.exe' is not recognized" line
during the build is harmless.

`& .\build.bat debug` adds the debugging tools (`HOUSERULES_DEBUG_TOOLS`): a command listener on
`\\.\pipe\HouseRules`, driven by `python tools\hr.py` (launch into a map, state, teleport, aim,
inventory, screenshots, console commands; see README_AGENTS.md). Use it to run and check the game
without manual input. Player builds must not include it.
Debug builds also have any experimental features (see Features and settings).

`install.bat` copies `build\dinput8.dll` into the game's `Binaries` folder, found through Steam's library
list (or pass the folder as an argument). It refuses while the game is running, since the DLL is locked.

## Code architecture and style

### Header-only
- `src/main.cpp` is the only C++ source file. Everything else is implemented in headers, using
  `inline` functions and C++17 `inline` variables.
- Each feature lives in its own header under `src/Features/`, as a class named after the feature
  (`LaserSight.h` → `class LaserSight`).
- Shared infrastructure lives in `src/Core/` (config, logging, memory scanning, code patches,
  hooks).
- If something can't be header-only, tell me rather than adding a `.cpp` file. The known
  exception is vendored C libraries (MinHook), which are compiled from `third_party/`.

### Hooks and patches
- Every function hook goes through MinHook (`third_party/minhook`), wrapped by `Core/Hook.h`.
- MinHook hooks a function only once, so the Direct3D device's draw methods are hooked once, in
  `Core/D3D9Draws.h`: a feature registers a handler for a game pixel shader (by its bytecode)
  instead of hooking the device itself. `SetTexture` is shared the same way in `Core/D3D9Textures.h`.
- MinHook only hooks function entry points. Patches in the middle of a function (replacing an
  instruction block, rewriting a jump) use `Core/Patch.h`.
- Each feature owns its hooks and patches: it installs them, and it removes them in its own
  cleanup. When a feature has function hooks, they're grouped in a private class
  `<Feature>Hooks` (e.g. `WalkStatsHooks`) held as a member of the feature class. A
  data-only feature doesn't need one.
- Find every hook and patch site by byte signature at startup and check it before writing. If
  anything doesn't match, the feature disables itself and logs why. The game keeps running
  unmodified.

### Features and settings
- Every feature derives from `Feature` (`Core/Feature.h`) and is listed once in `main.cpp`:
  `Install` (once, find sites and create hooks), `Apply` (after install and after every settings
  reload), `Tick` (about every 250 ms, for game data that loads later or that the game may
  reset), `Remove`.
- Every feature can be switched off. Its constructor passes `Feature` its ini section and
  comment, and `Feature` declares the section and its `Enabled` setting itself; the feature
  declares the rest in `DescribeOptions`. With `Enabled=0`, `Apply` must give the game's original
  behavior back, live if possible (otherwise the section comment says it needs a restart), and
  `main.cpp` stops calling `Tick`. Check it in the game, on and off.
- Experimental features work but aren't ready for players. They're normal
  features, off by default, but `main.cpp` includes and lists them under `HOUSERULES_DEBUG_TOOLS`, so
  only debug builds have them and their settings.
- The debugging tools have no settings: they derive from `DebugTool` instead and are compiled
  into debug builds only.
- Every user-configurable value is a setting in `HouseRules.ini`, in the feature's own section,
  declared once in `DescribeSettings` with its default, valid range and comment. That one
  declaration drives reading (missing or malformed values fall back to the default, with a
  warning in the log) and generating a fresh ini when the file is missing. Don't keep a copy of
  the ini in the repo.
- Settings reload live when the file is saved. `Apply` should make a change take effect while
  the game is running when that's possible; say in the setting's comment when it needs a
  restart.

### The `Vegas2` namespace
- `src/Vegas2/` is the single source of truth for facts about the game as shipped: vanilla
  values, code signatures, object and field offsets, and UE3 object and property names.
  Features look these up there and never define their own copies.
- It's organized by game system, e.g.
  `Vegas2::Weapons::Ammunition::AssaultRifle::AmmunitionPool` or
  `Vegas2::Weapons::Gadgets::LaserSight`.
- It holds the game's values only. The mod's own values (presets, tuning, ini defaults) belong
  to the feature and `HouseRules.ini`.
- Locate things at runtime, never by fixed address: code by byte signature, game data through
  UE3 reflection by object and property name. Don't use hardcoded pointer chains.

## Shaders
The mod's own shaders are HLSL in `src/Shaders/`. After editing one, run `python tools\compile_shaders.py`,
which writes `<Name>.ps.h` (or `.vs.h`) with the bytecode embedded; commit both. The build and the game
never compile shaders. `tools/disasm_shader.py` disassembles shader bytecode, e.g. a game shader saved
with `tools/frida/d3d9.js`.

## Runtime inspection (Frida)
`tools/frida/fr.py` runs one rpc export of a Frida script against the running game and detaches,
e.g. `python tools\frida\fr.py tools\frida\ue3.js find laser`. `ue3.js` is a read-only UE3
object browser; its header lists the engine layout. `d3d9.js` finds the Direct3D 9 device, captures
a frame's draw calls with their shaders and blend state, and saves shader bytecode. Single player only: never attach while on
a PunkBuster server.

## Ghidra
- Ghidra 11.4.3 is at `G:\Ghidra\ghidra_11.4.3_PUBLIC`. It needs JDK 21 to compile scripts
  (JDK 25, the system `JAVA_HOME`, can't load them).
- JDK 21 is Eclipse Temurin at `C:\Program Files\Eclipse Adoptium\jdk-21.0.13.10002-hotspot`,
  selected by `JAVA_HOME_OVERRIDE` in `support\launch.properties` (forward slashes in the path).
  If a Temurin update changes the folder name, update that line.
- The analyzed project is `re\ghidra\R6V2.gpr` (program `RainbowSixVegas2_SADS.exe`). Decompile
  functions without modifying it:

  ```
  & "G:\Ghidra\ghidra_11.4.3_PUBLIC\support\analyzeHeadless.bat" re\ghidra R6V2 `
    -process RainbowSixVegas2_SADS.exe -noanalysis -readOnly `
    -scriptPath tools\ghidra -postScript DecompileAt.java <outfile> <hexaddr> [<hexaddr> ...]
  ```

  Run it from the repo root and give `<outfile>` as an absolute path. Addresses are hex without
  `0x` and must be function entry points.
