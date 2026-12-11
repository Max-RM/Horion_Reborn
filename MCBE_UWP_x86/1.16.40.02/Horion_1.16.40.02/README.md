# BuildHelper

**A client-side building and world-editing assistant for Minecraft Bedrock Edition 1.16.40.02 (Windows).**

BuildHelper is a small utility mod that speeds up large building projects: it adds a
precise coordinate readout, an area block-placer, an NBT inspector, reach controls
and a set of console-style commands. The original x64 DLL has its own overlay.
The separate [Win32 build](#win32-x86-building-assistant) has its own in-game
ClickGUI for local building tools. It does not load the other x64 modules.

---

## Features

### Building

| Feature | What it does |
|---|---|
| **AutoBuilder** | Repeats a block pattern along a line or fills a cuboid using `/fill` and `/setblock`; useful for walls, floors, roads and frames. |
| **ExtendedBlockReach** | Raises the placement/breaking distance so large facades can be built without walking around them. |
| **AutoCords** | Generates and stores the exact coordinates of a build site and prints ready-to-paste command-block commands. |
| **AreaBreak** | Clears nearby blocks in a configurable radius, optionally limited to the aimed block's state. |
| **AutoBridge / AutoPillar** | Places blocks under or beside the player while moving. |
| **FastBreak** | Speeds up mining blocks. |
| **QuickClimb / JumpHeight / AirGlide** | Small movement helpers for moving around a large construction site. |

### Inspection

| Feature | What it does |
|---|---|
| **NBT tools** | Read and write NBT through chat and the clipboard, with no separate editor window. See the [Win32 commands](#item-snbt-in-a-local-world) for the x86 port. |
| **EntityOutline / ChestOutline** | Highlights nearby entities and containers so you can find storage chests on a big plot. |
| **Minimap / Coordinates** | Live position and heading readout, plus a small map of the surrounding area. |
| **NamePlates** | Longer draw distance for player name plates on multiplayer build servers. |

### Interface

- ImGui-based menu with categories, search and per-module settings.
- ClickGUI plus a compact TabGUI for quick toggles.
- Bind any module to a keyboard key (`.bind`).
- Chat prefix is `.` by default (`.help`).

## Commands

| Command | Description |
|---|---|
| `.help [command]` | List commands or explain one |
| `.modules [list/search]` | List modules |
| `.toggle <module>` | Enable/disable a module |
| `.bind <module> <key>` / `.unbind <module>` | Key binds |
| `.coords` | Print the current position |
| `.autocords ...` | Create / manage AutoCords entries |
| `.nbt <read/save/write/load> ...` | NBT editing in the original x64 build |
| `.config <save/load/list> [name]` | Manage config profiles |
| `.waypoint <add/remove/list>` | Named world positions |
| `.path ...` | Record and replay a walking path |
| `.setprefix <char>` | Change the chat prefix |
| `.give`, `.enchant`, `.gamemode`, `.tp` | Creative-mode convenience wrappers |

Run `.help` in game to see the full, up-to-date list.

## Layout

```
Source/
  Loader.cpp          DLL entry point, shared-memory handshake with the injector
  Module/             module manager and all modules (Modules/*.cpp)
  Command/            command manager and commands
  Menu/               ClickGUI / TabGUI
  Config/             config saving, account/device data
  Scripting/          optional JavaScript scripting layer (Chakra)
  DrawUtils.cpp       text/rect drawing helpers
Memory/               process abstraction, hooking, signature scanning, game data
SDK/                  game structure/class definitions for 1.16.40.02
Source/Win32/         x86 game profile, chat adapter, and building commands
Utils/                logging, math, JSON, string helpers
include/              third-party headers (imgui, glm, ChakraCore, ...)
minhook/              MinHook import library
```

## Building

Requirements:

- Windows 10/11
- Visual Studio 2022 with the **v143** toolset (Desktop C++ workload)
- Windows 10 SDK

MSBuild (recommended):

```bat
msbuild BuildHelper.vcxproj /p:Configuration=Release /p:Platform=x64
msbuild BuildHelper.sln /p:Configuration=Release /p:Platform=x86
```

The outputs are `x64\Release\BuildHelper.dll` and `Win32\Release\BuildHelper.dll`,
respectively. When building the `.vcxproj` directly, select `/p:Platform=Win32`
instead of the solution's `x86` platform name.

CMake for Win32:

```bat
cmake -S . -B cmake-build-win32 -G "Visual Studio 17 2022" -A Win32
cmake --build cmake-build-win32 --config Release
ctest --test-dir cmake-build-win32 -C Release --output-on-failure
```

The Win32 build links `minhook\MinHook.x86.lib` ([build instructions](minhook/README.md)).
DirectXTK and Microsoft.XAudio2.Redist from `packages.config` are only used by the x64 project.

### Source snapshots without caches

From PowerShell in the project directory:

```powershell
.\scripts\New-BuildHelperBackup.ps1
```

The script writes a timestamped ZIP beside the project, with sources and the
two x86 Release DLLs if present. It skips CMake and IDE caches, the restored
NuGet packages, object files, PDBs, and logs. Use `-SourceOnly` to omit the
DLLs or `-DestinationDirectory <path>` to write the ZIP elsewhere.

## Win32 (x86) building assistant

Load `Win32\Release\BuildHelper.dll` into the **x86** Minecraft Bedrock UWP
**1.16.40.02** process using a compatible x86 loader (not included). In a locally
hosted world, close any vanilla menus and press **Insert** during normal play.
Close ClickGUI with **Insert** or **Esc**. **Ctrl+L** stops BuildHelper and
unloads the DLL once its game and clipboard callbacks have finished. It also
works with ClickGUI open. If unloading has to be deferred, the log explains
why and a restart is needed before reloading. A build loaded before Ctrl+L was
added still needs a restart once.

For Ctrl+L, the loader must use one ordinary `LoadLibrary` reference and
leave its release to BuildHelper. Do not forcibly unload the active DLL from
the loader.

The x86 ClickGUI uses the `Visual`, `Player`, `World`, `Misc`, and `Movement`
windows and the original colors, settings layout, and mouse controls. Left-click a module to toggle it
and right-click to expand its settings, if it has any. Drag a category by its
header, right-click the header to collapse it, and scroll inside the window
to reach lower settings.

| Window / Module | What it does |
|---|---|
| **Visual / FullBright** | Brightens the local world's lighting, including at night, without potions, `/effect`, or changes to the saved brightness setting. |
| **Visual / HUD** | Coordinates, FPS, left/right CPS, keystrokes, armor and held-item labels, watermark, and an enabled-module list with optional keybind labels. `TabGui` uses the arrow keys; `ClickToggle` lets you disable a listed module when the cursor is visible. `Always show` keeps the other indicators visible when the local HUD is still being drawn behind a game menu. New displays are off by default. |
| **Visual / ClickGUI** | Click the row to close the menu, or right-click for `Show Tooltips`. **Insert** still opens it. |
| **Visual / Compass** | Shows a scrolling heading strip at the top center. `X+`, `X-`, `Z+`, `Z-` and diagonal labels are the default. Right-click to change `Opacity`, the angular `Range` to either side, or switch to cardinal labels (`N`, `E`, `S`, `W`). Compass is independent of the coordinates HUD. |
| **Visual / NightMode** | Darkens the Overworld with blue fog and reduced skylight in the local renderer. It does not set the world time or add an effect. |
| **Visual / RainbowSky** | Cycles the Overworld sky/fog tint in real time. Enabling it replaces NightMode and vice versa. |
| **Visual / Zoom** | Hold **C** while playing to zoom temporarily, or toggle the module for a fixed zoom. Right-click to set `Magnification` and `Smooth`. Only the world camera changes, not the item in hand or the saved FOV option. |
| **Visual / EntityOutline, PathLine, NamePlates** | Draw boxes, lines, or name labels for nearby entities in the local world. Enable `MobOutline` to include mobs in the boxes. `NamePlates > Display Armor` adds equipment labels. |
| **Visual / Minimap** | A rotating entity radar with an optional chunk grid. Right-click to adjust the size, zoom, and opacity. It does not draw terrain textures. |
| **Visual / ChestOutline, OreHighlight** | Mark nearby containers and ores in loaded terrain. The modules scan a bounded area and draw overlays; they do not replace terrain or change chunk loading. |
| **Visual / Waypoints** | Draw names and distances for points created with `.wp add <name> [x y z]`. Right-click for display size, coordinates, and Nether/Overworld conversion. Points last while the current world is open. |
| **Visual / TimeChanger** | Changes the Overworld's displayed time of day, not saved time or game ticks. |
| **Visual / Freelook, ShakeControl** | Freelook separates the camera from the player's heading. ShakeControl removes camera roll; it does not disable all animation or movement bobbing. |
| **Player / Build Reach** | Extends the mouse/keyboard block cursor and the host's place/break distance in a locally hosted world. Right-click to open `Local reach` (7–200 blocks); changing the slider also enables the module. The normal game-mode, block, inventory, and permission rules still apply. Guests, entities, remote servers, and BDS are unchanged. |
| **Player / Nbt** | Enable the switch, close ClickGUI, and right-click a mob to copy the aimed entity's SNBT from the local game. It does not write entity data or consume the normal right-click action. |
| **Player / NbtReadFix** | On by default: `.nbt read` copies a complete item stack. Off: `.nbt read` copies just the custom `tag`. Neither NBT switch has a separate window or settings. |
| **World / AutoBuilder** | Hold a block or set `Block`, close ClickGUI, then right-click a block face. The line starts in the adjacent cell and follows the view axis. `Sticky mode` uses two right-clicks for a cuboid. The orange preview, blue anchor, and green in-progress box use Minecraft's 3D renderer. |
| **World / AutoCords** | Right-click a command or structure block for the origin, then right-click the remaining points. Copies the relative command or structure template through the UWP clipboard. Enable `Give block item` to also add one configured block to the first empty inventory slot in local Creative with operator permissions. It does not run the generated command. |
| **World / AutoBridge** | Walk toward an edge to place against a supporting face near your feet. Normally it uses the selected slot. Right-click and enable `Spoof` to select the first placeable block in the hotbar when needed. The selection visibly changes through the normal hotbar path; no equipment packets are forged. |
| **World / AutoPillar** | Hold a block and **Space** to build upwards. Right-click to adjust `Motion`. The helper continues the jump only after a placement changes the block directly below you. |
| **World / AreaBreak** | In local Creative, break a block with LMB to clear a cube around it gradually. Right-click to set `Radius` (1–10); `Veinminer` keeps only the same block state as the original hit. `Auto destroy` is off by default; it clears solid blocks around the player without a click but leaves the column directly underfoot. |
| **World / FastBreak** | In local Survival, mine normally while the module speeds up mining progress (2–10×; default 4×). Unbreakable blocks and the game's normal checks are unchanged. |
| **Misc / TimeScale** | Adjusts both the client and integrated server tick rates for a locally hosted world, including redstone. Right-click for `Ticks per second` (1–100; vanilla is 20). Off restores native timing. Very high rates are limited by the game and the machine. |

Switching away from AutoCords `Clone` clears its mask and move choices.
Move choices are available only while a clone mask is selected.

AutoBuilder submits ordinary `/fill` and `/setblock` requests over game ticks,
subject to the usual permissions and loaded-chunk limits. Disabling it pauses
the queue; `Reset buffer` cancels it. **Undo behaves like the original: it clears
the generated blocks to air, not to their prior contents.** Test in a disposable
local world. AutoBuilder's `Ticking area`, `Probe far end`, and the other HUD
options are not part of this Win32 build. An AutoCords command remains a
template: a `/setblock` or `/fill` may still need a block ID, and a structure
block may still need a structure name. If Minecraft was not in the foreground
when copying, retry with `.bh copy`.

AreaBreak edits the world directly through native Creative mining and has **no
undo**. Start with `Radius = 1` in a disposable local world. The helper skips
unloaded chunks, fluids, unbreakable blocks, and Y=0; it stays within the
vanilla Creative action distance even if Build Reach is enabled.

### Player helpers in a local world

The additional Player switches are off by default. Inventory helpers require
**local Creative mode and operator permissions**. `Build Reach`, `Nbt`, and
`NbtReadFix` keep their existing controls.

| Module | Controls and behavior |
|---|---|
| **AutoArmor** | Equip armor with higher native defense. Moves the replaced piece back to the source slot; keeps equipped items with custom tags and does not replace elytra. |
| **TotemSwap** | Move one Totem of Undying from your inventory to an empty offhand. It does not replace a shield or any other item. |
| **StackLimit** | Merge compatible plain stacks up to `Merge limit`, never above the native item limit. This does not make unstackable items stack. |
| **InventoryCleaner** | Choose which categories to keep. `.inv clean` queues one pass through backpack slots 9–35 after you close chat; unkept stacks are dropped, not deleted. `.inv stop` cancels. Hotbar slots, totems, and tagged items are not dropped. `AutoSort` optionally moves a stronger known sword to the first hotbar slot. |
| **ChestAssist** | Look at a nearby regular chest with an empty selected slot. Uses the vanilla interaction; look away before opening the same chest again. |
| **QuickEat** | Shortens a normal 32-tick use of recognized food or honey to `Eating ticks` (5–20). It does not edit shared item definitions. |
| **MidClick, FriendFilter** | Middle-click a player to add or remove them. When FriendFilter is on, a normal attack on a listed player is blocked for the local host. Use `.friend add <name>`, `.friend remove <name>`, `.friend list` or `.friend clear`. The list lasts while the world is open. |
| **EntityFilter** | Filter entity markers drawn by the Visual tools; right-click for `Players only` and `Require name`. It does not affect normal entity interaction. |
| **SwingAnim** | Hides the local player's swing animation without changing whether an attack or mining action succeeds. |

`AutoLoot` is not part of this x86 pass. ChestAssist opens the chest but does
not move its contents.

### Movement in a local world

All 24 Movement modules registered in the original have x86 implementations.
They are off by default and act only on the host of the current locally hosted
world. ClickGUI, TabGui and ArrayList share the same switches. Movement uses the
default keyboard keys (**W/A/S/D**, **Space**, **Shift**, **Ctrl**) plus the
controls below; it does not read remapped movement keys or gamepad input.

| Modules | Controls and behavior |
|---|---|
| **AutoSneak, AutoSprint** | Crouch visibly or sprint automatically. Right-click AutoSprint for `All directions`. |
| **AirFreeze, AirGlide, CubeSlide** | Hold still in midair, steer during a gradual descent, or slide in the direction of the movement keys. CubeSlide has a speed setting. |
| **Hover, SlowFall** | Hover holds altitude; **Space** rises and **Shift** descends. In SlowFall, those keys temporarily adjust the configured descent speed. |
| **HopAssist, JumpBoost, JumpHeight** | Hop while moving, press **Space** again in the air, or set the power of a native ground jump. JumpBoost's `Hold to repeat` allows periodic air jumps while holding Space. |
| **QuickClimb, WallClimb, Step** | Climb ladders faster, climb a wall by moving toward it, or increase the height climbed by a normal automatic step. |
| **Thrust, SprintPlus, SpeedKeep** | Hold **F** to move in the direction you are looking. SprintPlus adjusts ground speed; SpeedKeep reduces the walking slowdown while using an item. |
| **WaterWalk, WebPass** | Rise to the liquid surface (hold **Shift** to dive) or ignore the cobweb slowdown. WaterWalk does not protect against lava damage. |
| **FallGuard, VelocityTune, VoidGuard** | Suppress fall damage, scale horizontal and vertical knockback, or return to the last clear footing when falling into the void. VoidGuard needs a previously recorded safe position in the same dimension. |
| **InvMove** | Hold **Alt** with **W/A/S/D** or **Space** while the inventory, crafting table, or a chest is the active screen. It does not run in chat, pause, or ClickGUI. |
| **Spectator** | In local Creative, start on clear footing. Move with **W/A/S/D**, rise with **Space**, or descend with **Shift**. Lets you pass through loaded blocks without switching game mode; the inside-block overlay still draws. |
| **FollowPath** | Use `.path xz <x> <z>`, `.path xyz <x> <y> <z>`, or `.path y <y>` (`.joe` is an alias). Close chat to start walking. Manual movement, `.path stop`, or switching the module off cancels the route. |

FollowPath only searches nearby loaded blocks (up to 32 blocks along each
horizontal axis and 16 vertically). It can walk and jump up one-block steps,
but does not build bridges, swim, use ladders or jump gaps. The x86 port uses
native movement and damage handling rather than fabricated packets. It does
not include AutoSneak's `silent` or Thrust's `Bypass` modes.

### Item SNBT in a local world

| Chat command | What it does |
|---|---|
| `.nbt read [slot]` | Copies a full stack or just its custom `tag`, depending on `NbtReadFix`. |
| `.nbt save [slot]` | Always copies a complete inventory stack as SNBT, regardless of `NbtReadFix`. |
| `.nbt load [slot] [SNBT]` | **Replaces** the stack in that slot. Omit `SNBT` to read it from the clipboard. |
| `.nbt give [SNBT]` | Adds the stack to the first empty inventory slot without replacing anything. Omit `SNBT` to read it from the clipboard. |

Slots `0–8` are the hotbar and `9–35` are the main inventory. If a slot is
omitted for `read`, `save` or `load`, the selected hotbar slot is used. For a longer
edit, copy the stack with `.nbt save`, edit it as text, then copy the result
and use `.nbt load` or `.nbt give`. The editor accepts up to 32 KiB of SNBT.
`load` and `give` require **local Creative mode and operator permissions**.
The game still decides which item IDs, block states, and block-entity fields
are supported in 1.16.40.02. The editor does not add new block combinations
or support editing on remote worlds.

The earlier manual planner remains available in ordinary chat (`.bh help`):

| Command | What it does |
|---|---|
| `.coords` | Reads the local player's feet position. |
| `.bh pos1 [x y z]`, `.bh pos2 [x y z]` | Selects corners, defaulting to the block at your feet. |
| `.bh fill <block> [data]` | Plans a cuboid fill. Splits it into commands of at most 32,768 blocks each. |
| `.bh line <block> <direction> <length> [repeat [gap [data]]]` | Plans a line or a repeating pattern from your feet. Directions include `+x` and `-z`. |
| `.bh set <block> [data]` | Plans to place a single block at your feet. |
| `.bh preview`, `.bh next`, `.bh cancel` | Shows the next command, submits one planned command, or clears the plan. |
| `.bh copy` | Retries copying the most recent AutoCords, item or mob SNBT export in this world. |
| `.bh reach <7–200>`, `.bh reach off` | Changes or disables Build Reach immediately in the local world; also updates the ClickGUI setting. |
| `.bh reach trace`, `.bh reach` | Samples for ten seconds, then reports the real ray hit (`clip`), final cursor hit (`cursor`), and the number of local host block actions that reached the native distance check. `beyond stock` counts actions beyond vanilla but within the selected distance, not guaranteed successful placements. |
| `.wp add <name> [x y z]`, `.wp remove <name>`, `.wp list`, `.wp removeall` | Manage session-local Waypoints. `.waypoint` is an alias. Omitting coordinates uses your current block. |
| `.path xz <x> <z>`, `.path xyz <x> <y> <z>`, `.path y <y>`, `.path stop` | Start or cancel a short FollowPath route. `.joe` is an alias. |
| `.friend add <name>`, `.friend remove <name>`, `.friend list`, `.friend clear` | Manage the session-local friend list used by MidClick and FriendFilter. |
| `.inv clean`, `.inv stop` | Start or cancel an explicit InventoryCleaner run with its current keep settings. |
| `.bh diag` | Reports native bindings for World, Visual, Movement and Player, Build Reach and TimeScale activity, whether RainbowSky reached the renderer, and the log path. |

To test reach, set `Local reach` to around 32 in ClickGUI, or use `.bh reach 32`.
In a disposable local Creative world, run `.bh reach trace`, then place against
an unobstructed block 16–20 blocks away and try breaking the placed block.
Wait for any correction before judging the result. Run `.bh reach` for the
trace, and `.bh reach off` to compare without reloading the DLL.

If **Insert** does nothing during normal play, try `.coords`, close chat, press
**Insert** once more, and then enter `.bh diag`. The DLL writes
`BuildHelperWin32.log` to the package's `LocalState` (normally
`%LOCALAPPDATA%\Packages\Microsoft.MinecraftUWP_8wekyb3d8bbwe\LocalState` for this
x86 package). If that folder cannot be opened, it tries the game's temporary
folder. The log starts when the DLL is loaded; `.bh diag` appends a summary
and shows its location. The log is replaced on the next launch of the DLL;
it does not record chat or build contents.

The x86 profile in [`Source/Win32/GameProfile.h`](Source/Win32/GameProfile.h)
contains the verified function addresses and layout ([IDA mapping notes](docs/win32-profile.md)).
A mismatched PE leaves the DLL inactive; if only the ClickGUI profile fails,
chat can still be used. To check the signatures without running Minecraft:

```bat
python tests\verify_x86_profile.py "path\to\x86\Minecraft.Windows.exe"
```

## Running the x64 build

1. Start Minecraft Bedrock Edition **1.16.40.02** and join a world.
2. Load `BuildHelper.dll` with the companion injector (shipped separately).
3. The mod prints its prefix in chat; open the menu with the built-in key or use `.help`.

BuildHelper only draws its own overlay and never modifies world files. All world
changes go through normal game actions and commands.

## Configuration

Settings and module state are stored as JSON profiles and can be switched with
`.config save <name>` / `.config load <name>`. Profiles are plain JSON, so they can
be copied between machines or edited by hand.

## Extending

A module is one `.cpp`/`.h` pair deriving from `IModule`:

```cpp
class MyModule : public IModule {
public:
    MyModule() : IModule(0, Category::WORLD, "Short description") {
        registerIntSetting("radius", &radius, radius, 1, 16);
    }
    const char* getModuleName() override { return "MyModule"; }
    void onTick(C_GameMode* gm) override { /* ... */ }
private:
    int radius = 4;
};
```

Register it in `Source\Module\ModuleManager.cpp` (and add both files to
`BuildHelper.vcxproj`) and it appears in the menu automatically.

## Troubleshooting

- **Nothing happens after injection** — check the log written next to the DLL.
- **A module does nothing on this game build** — the mod fails soft: if a runtime
  signature is missing, the affected hook stays inactive instead of crashing.
- **Wrong game version** — the SDK and signatures target 1.16.40.02 only.

## License

CC BY-NC 4.0 — see `LICENSE`. Third-party components and their licenses are listed
in `THIRD_PARTY_NOTICES.md`.
