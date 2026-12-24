# dk2ml overview

Instructions for players to install the modloader are in the [README](../README.md).

### What it is
Door Kickers 2's own modding lets you edit XML and assets, but no code. This aptly named "Modloader" lets mods load bespoke code via DLLs.

The whole loader is two files in the game folder: `dk2ml.dll` (the loader) and `dbghelp.dll` (a stub). Mods with code ("plugins"; calling them this was a mistake tbh) are normal game mods with a `native\` folder, distributed through the Workshop like everything else.

### How it works
First, the game imports `dbghelp.dll` at startup, so Windows loads our stub before any game code runs. The stub forwards every real dbghelp call to the one in `System32` and loads `dk2ml.dll` next to it. The loader hooks the game's entry point, and when that runs it loads the symbols and the plugins. Only then does the game itself start.

The game ships with its `DoorKickers2.pdb`, which is a nice gift from the developers. It means every function, global, struct field and enum value can be looked up by name instead of requiring time consuming reverse engineering of addresses.

Nothing in the loader or in plugins hardcodes an address or an offset, so most game updates don't break anything as long as the .pdb is still being shipped. When an update does remove a name, the plugin that needs it fails to start cleanly, and its page in the game says which names are missing.

### Hooks
The game is compiled with link-time code generation, and the compiler knows exactly which registers each function uses. So callers keep values in registers that the normal x64 rules say a function may overwrite. A regular C++ detour overwrites them, and the caller quietly breaks.

So every hook goes through `CreateSafeHook`, which saves and restores every register around the mod's code. Plugins get a "pre" callback before the original function and a "post" callback after it. Any number of mods can hook the same function.

Mods can still create "custom" hooks the old/manual way. But that's stupid as it might break callers (i.e. other mods or the game itself). Don't do it. In Free Camera, for example, a hook that did nothing except pass the call through messed up the game's shaders.

### Events
Mission starting, GUI reloading, frames, etc relevant. The loader hooks those once and hands them out as events (`FRAME`, `STATE_CHANGED`, `MAP_LOADED`, `GUI_LOADED`, `WINDOW_RESIZED`, `PLUGINS_LOADED`, and the game's own GUI events). Again, use these events instead of hooking manually wherever appropriate.

If there are hooks you think should be events, create an issue on GitHub.

### Esc-menu buttons
Plugins with in-mission settings put a button in the ESC menu with `AddMenuButton` (API 2). The loader makes the button in both ESC menus (single missions and campaigns) and places every plugin's buttons in rows of 3 above the menu's own buttons (filled from the left, going up), so mods no longer each do this themselves and land on top of each other.

### Replay data
A replay repeats the orders the game recorded, not what a mod changed (e.g. a laser switched on mid-mission). With `AddReplayData` (API 3) a plugin keeps its own data in the replay file: the loader asks every plugin for its bytes after the game writes the file, appends them in one block after the game's data, and hands each plugin its bytes back when that replay plays, also after the player saved it under a name. One block with a section per plugin, so mods don't overwrite each other's data.

This is potentially finnicky depending on the changes, and things won't magically look correct in the replays. You might need to make your mod aware of replays and have separate logic for them.

### Sandboxed .exe
This is a big change in DoorKickers v1.16. Read more about it here: https://store.steampowered.com/news/app/1239080/view/435323919973484254?v=2

To comply with the developers' wishes, the Modloader will not, by default, load with the normal .exe anymore. It now only works and loads DLLs when opening `DoorKickers2_sandbox.exe`.

For development purposes (or if you don't give a fuck), you can set `allow_unsandboxed=1` in `%LOCALAPPDATA%\KillHouseGames\dk2ml.ini`.

The Modloader keeps its files in `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml`, because the sandbox can't write to the game folder. The normal game's `dk2ml.ini` is outside that folder as sandboxed mods can write in it, and could otherwise allow themselves out of the sandbox.

### What happens when you start the game
1. The stub loads the Modloader.
2. It reads which mods are enabled (the game's `options.xml`), plus anything in `<game>\mods_native\`.
3. Your own mod folders load right away. Workshop mods with new or updated code get one prompt listing them:
   Continue loads them and remembers that version of their code, Quit closes the game. Anything else is skipped.
4. Each plugin's `DK2ML_PluginInit` runs, before the game has done anything. That's where plugins set up hooks,
   events and settings.
5. The game starts.

The game applies Mods-menu changes without restarting. The loader follows along as far as it can: disabling a mod switches its plugins off right away, but newly enabled plugins only load on the next start. The button gets a "!" when a restart is needed. I.e. for loading/unloading DLL mods we need a full restart of the game (not the auto restart from the prompt). Could do a custom `.exe` to avoid this but is what it is for now.

### Writing a plugin
Grab `dk2ml-template-for-devs-v<version>.zip` from the releases. It's a CMake project that builds where you unzip it, with the headers, the tools and the docs.

1. Rename the project in `CMakeLists.txt`. The name ends up on the DLL and the settings folder, so pick something
   unlikely to clash.
2. `.\tools\build.ps1` to build.
3. `.\tools\install.ps1` with the game closed. It dry-runs your plugin, then copies it into your `mods_upload` folder.
4. Enable the mod in the game's Mods menu, quit, start `DoorKickers2_sandbox.exe` (or the normal exe, then **Sandbox** in the prompt), and read `dk2ml.log` in `%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml`.

Or just do your own scripts.

The smallest useful plugin looks something like this (in C++, you could of course use other languages as long as a `.dll` is the final product):
```cpp
#include "dk2ml.hpp"

DK2ML_PLUGIN_MANIFEST(1, "My Plugin", "1.0.0", "You", "", 112);

namespace {
const DK2ML_API* g_api = nullptr;
dk2ml::Enum Running{"GameClient::eCGameState", "CGAMESTATE_RUNNING"};

void OnStateChanged(const DK2ML_Event* e, void*)
{
    if (e->newState == Running.Get())
        g_api->Log("mission running");
}
} // namespace

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo*)
{
    g_api = api;
    if (!dk2ml::ResolveAll(api)) // logs every missing name
        return 1;
    return dk2ml::On(api, DK2ML_EVENT_STATE_CHANGED, OnStateChanged) ? 0 : 2;
}
```

### Tools
`symtest.exe` comes with the template. `symtest.exe "<game>" --find "GameClient::*"` searches the PDB, and `--type`, `--types` and `--enum` show layouts and values. `symtest.exe "<game>" your_plugin.dll` runs your init against the real PDB without the game. It catches wrong names, which is by far the most common bug. `disasm.ps1` disassembles game functions by name if you have LLVM installed.

### The loader's code
Everything lives in `loader/`:

| Folder | What's in there |
|---|---|
| `core/` | startup (`DllMain.cpp`), the log, the PDB lookups (`Symbols.cpp`), and the same lookups from a symbol pack (`SymbolsPack.cpp`, format in `SymbolPack.h`) |
| `proxy/` | the `dbghelp.dll` stub: loads the loader and forwards all 252 real dbghelp exports |
| `hooks/` | safe hooks: the register-saving stubs and the callback chains |
| `plugins/` | finding and loading plugins, the API table, events, interfaces, the loader's own game hooks |
| `gui/` | the Modloader button and screen (built as game GUI XML), and the GUI helpers plugins can use |
| `safety/` | the sandbox check, the Workshop permission prompt and fingerprints, and the crash reports |

Outside of it: `include/` has the public headers, `template/` the plugin project, `tools/` symtest and the build scripts, and `tests/` what `ctest` runs. MinHook is vendored in `tools/third_party/minhook/`.

Building it yourself needs Visual Studio 2022 Build Tools with the C++ workload. LLVM is optional, for disassembly.
Personally, I just use Visual Studio Code with the plugins to enable it to work with C++ and whatever tools are needed.

```powershell
.\tools\build.ps1                 # Release build into build\
ctest --test-dir build            # all tests
.\tools\install.ps1               # copies the two DLLs into the game folder (game closed)
.\tools\format.ps1                # clang-format over the sources
```
