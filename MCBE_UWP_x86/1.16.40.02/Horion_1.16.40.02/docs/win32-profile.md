# Minecraft 1.16.40.02 Win32 profile

`Horion/Win32/GameProfile.h` is specific to the PE32 executable with MD5
`828a5114e3c7c8a1fda5d3b621cc1980`, the same input recorded in the x86 IDA
database. The supplied x64 database and x64 executable have different input
hashes, so the referenced x64 function entries were also compared with the
actual executable before using them as anchors.

The DLL reads the process's main PE32 executable. Its filename and exact
`SizeOfImage` are not part of profile identity. The stock image (`0x02DAE000`)
and Win32Craft's 1.16.40.02 x86 image (`0x02DAF000`, with an extra `.d3imp`
section) use the same profile. Start-up logs the host timestamp and PE size,
checks that the image covers the profile's RVAs, and requires the verified
timestamp, executable `.text` layout, and native signatures. A patched host
with a different layout needs its own profile before any hook is installed.

| Reference path | x64 IDA VA | x86 RVA |
|---|---:|---:|
| `ChatScreenController::sendChatMessage` (reference only) | `0x1402EC320` | `0x00299120` |
| `ClientInstanceScreenModel` regular chat | `0x1406825A0` | `0x005C9360` |
| `ClientInstanceScreenModel` slash command | `0x1406820C0` | `0x005C8ED0` |
| `GuiData::displayClientMessage` | `0x14025A700` | `0x00218660` |
| `ClientInstance` client level getter | `0x14012F420` | `0x00119010` |

The chat caller passes the model in `ECX` and the string address on the stack;
the callee pops four bytes and returns its status in `AL`. The Win32 detour
uses `__fastcall` with an unused `EDX` argument, then calls the native methods
as `__thiscall`. Native strings use the game's 24-byte layout and its own
assignment and destruction routines. No x64 SDK type is reused by the DLL.

The profile checks `ClientInstance`, `LocalPlayer`, and `GuiData` against their
primary vtables. `ClientInstance + 0x60` holds the secondary `IMinecraftGame`
base, not the complete `MinecraftGame` object. The x86 factory passes the base
at `MinecraftGame + 0x18`, consistent with RTTI. The DLL verifies the secondary
vtable before adjusting the pointer back to the owner, then checks the owner's
primary vtable before reading its local `ServerInstance` at `+0x1C0`.

`.coords` uses the position vector and the lower Y of the player's bounding
box. The `HUD > Coordinates` setting uses the original `Actor::getPos()`
rounding. Planning and submission still require an active local world and
player. The DLL never substitutes a sender object or registers network hooks.

## ClickGUI

The Win32 overlay draws into Minecraft's native HUD context. It does not use
the x64 renderer, create a window, or poll system-wide keyboard/mouse state.
The x86 bindings (RVA) are:

| Binding | RVA |
|---|---:|
| HUD screen-view render | `0x00690940` |
| `ClientInstance` update (virtual slot 17) | `0x001120B0` |
| Native key feed | `0x00C3E4C0` |
| Native mouse feed | `0x0167FD00` |
| UI text measurement, text, text flush, and rectangle | `0x009C61F0`, `0x009C6240`, `0x009C6360`, `0x009C8320` |

`GuiData` supplies input dimensions at `+0xC` and UI dimensions at `+0x1C`.
The HUD's `ScreenView` retains its screen controller at `+0x38`; the controller
retains its native `ClientInstanceScreenModel` at `+0x600`. Only a verified HUD
in a local world can open the overlay. The client update controls menu focus
and cursor ownership. Settings never submit commands from the renderer. If the
optional overlay signatures or vtable checks fail, chat is unaffected.

Win32Craft 1.16.40.02 checks the top `UIScene` after each frame and can
recapture the mouse over a gameplay HUD even after `ClientInstance::releaseMouse`.
When `win32craft.dll` is loaded, Horion also hooks the verified
`UIScene::isShowingMenu` (`0x006A71F0`, slot `0x2F`, `this` in ECX and the
result in AL). It answers true only for Win32Craft's call on the active HUD
scene while ClickGUI is open. Win32Craft then shows and routes the normal
desktop cursor. Closing the menu, changing scenes or unloading resumes the
normal scene result and capture behavior.

Compass uses this same HUD path and the verified local player's yaw, without
installing a new game hook. A yaw of `0` faces `Z+`; `-90` faces `X+`. It does
not require the construction bindings or the coordinates HUD to be enabled.

### Ctrl+L shutdown

The native key feed recognizes Ctrl+L before ClickGUI handles typing.
Win32Craft also samples the chord while a window in the game process has focus,
including its file picker. The client update closes the overlay, releases its
HUD model reference, returns the mouse to the same HUD and posts `Uninjected.`
in the local world. The worker
stops new movement, item and clipboard operations and detaches the MinHook patches; the
last callbacks can still call vanilla while their trampolines are valid.
`Horion/Win32/HookLifetime.cpp` checks the other threads' instruction pointers
and live stacks for DLL or trampoline addresses after detaching. Clipboard
delegates must have released the C++/WinRT module lock before that check. The
worker logs delays and continues waiting for the client and native callbacks
before releasing the DLL.

## Construction input and 3D outlines

The level hit kind, face, and block coordinates are at `+0x61C`, `+0x620`, and
`+0x624`. These are the fields read by the game's normal block interaction
path; kind zero is a block hit. `Actor::setRot` writes pitch and yaw at
`+0xD8`/`+0xDC`. `AutoBuilder` snaps that view to the original axis and uses the
adjacent placement cell. `AutoCords` uses the block hit itself and checks the
origin's native `BlockLegacy` type.

The mouse callback takes one snapshot per physical right press before vanilla
handles it. `LocalPlayer::normalTick` (`0x00842AB0`) only consumes that press
from the same client/world while playing. It drains pending native commands
at `Commands/tick` using a retained, verified HUD model. `ClientInstanceScreenModel::executeCommand`
at `0x005C8ED0` returns AL with `ret 4`; the result is taken from `[EBP-0x5D]`
at `0x005C932F` (zero for submission, e.g. four on the disabled-command path).
A world or dimension change clears incomplete selections, commands, and replay
history. The separate recovery entry for a submitted `bh_build_…` area is keyed
by the integrated DBStorage path and dimension.

Schematic import captures the options, coordinates, and world before opening
the picker. **Import schematic** always requires a selection, through WinRT on
UWP or `IFileOpenDialog` on Win32Craft. Client update enables AutoBuilder and
closes ClickGUI once the plan has been accepted in the same world.

Distant batches use the main `ChunkSource` owned by `Dimension + 0xA4`, as in
the native command-area factory at `0x00F7B607`. The authoritative player tick
(`0x0102B0D0`) checks the integrated `ServerLevel`, actor ID, and `Dimension + 0x8C`
to sample the requested columns, including those beyond the player's chunk view.
`0x01517960` uses ECX for the source, fills a two-pointer native reference,
and returns with `ret 8`. It requires `LevelChunk + 0x4C` state nine or higher
at `0x015179B0`. Horion releases each reference on the server thread.
The deadline extends when additional chunks are ready. The HUD sender removes
the temporary area after the last fill has had time to execute, on Ctrl+L when
available, or upon return to the save.
ClickGUI holds the selected index at `PlayerInventory + 0x8` by invoking the
same native hotbar selector at `0x001085E0` used by Scaffold Spoof.

### ModManager bindings

The x86 detours check the owning world from the native command or region and
use MinHook trampolines for the stock paths. Ctrl+L removes all DLL-owned
detours. No RVA from the x64 reference is used.

| Option | 1.16.40.02 UWP / Win32Craft RVA and ABI evidence |
|---|---|
| `/fill` | `FillCommand::execute` (`0x00FC7670`, vtable `0x025514A8` slot 1) checks the signed volume in ECX at `0x00FC77CE`. The valid branch continues at `0x00FC792F`. The detour recomputes the volume from the two corners at `[EBP-0xC8]` and `[EBP-0x48]` and checks the level of the command origin at `[EBP+8]`. |
| `/tickingarea` | The manager loads the dimension into EDI, the name string into ESI, and the bounds into a local at `0x01646881`. The checks at `0x01646899` and `0x016468AB` limit area count to ten and rectangle size to 100 chunks. The native add path resumes at `0x016468B8` for the verified host `Dimension + 0x24`. |
| EPPL piston limit | The two unsigned 12-block checks are at `0x013F20C4` and `0x013F256A`. Both functions get `BlockSource&` at `[EBP+8]`; the constructor at `0x01508DCF` stores its dimension at `+0x18`. The native results are enabled only for the integrated world or its client counterpart. |
| EPPL optimization | `PistonBlockActorRenderer` slot 2 (`0x00932530`) loads the region at `[EBP-0x14]` and actor at `[EBP-0x44]`. At `0x009326D1` the detour uses end-of-tick interpolation (`XMM1 = 1`) for the head. `MovingBlockActorRenderer` slot 2 (`0x00931CB0`) calls the offset helper `0x013EEDB0` at `0x00931DB6`, with the actor in ECX, the region in EDI (also pushed), and the output in EAX at `[EBP-0x58]`. The detour uses the native zero result and consumes the two stack arguments (`ret 8`). Other callers of the helper keep their original motion and collision calculations. |
| Brison infinite water | `LiquidBlockDynamic` slot 1 (`0x014651E0`) reaches the tick path and its four horizontal spread calls. At `0x014651BF`, after the native eligibility check in `0x014650F0`, the detour sets the depth argument at `[EBP+0x10]` to zero, only for the integrated server's region in EDI and a verified liquid block at `[EBP-4]`. The native call to `0x01465040` selects the source state and schedules the next update. |
| Nether height | `NetherDimension` passes 128 at `0x019709D0` to the native dimension constructor. The local adapter supplies 256 when the level argument at `[EBP+8]` is the integrated server level or its tracked client counterpart. The switch applies when a dimension is created. |
| Max players | The native execute entry `0x00FE9010` calls the setter `0x00F01B00` at `0x00FE9076`. The cap check at `0x00F01B20` can use the ordinary native store at `0x00F01B36` when the setter's return address, NetworkHandler vtable, and integrated command origin match. The lower bound is unchanged. |
| Unlimited sponges | The native sponge traversal keeps the region at EDI (`0x014CAECE`, `[EBX+8]`). Expansion checks at `0x014CAFFE`, `0x014CB067`, `0x014CB0B6` and count check at `0x014CB0F4` can continue for the authoritative world. |

Command origin slot 5 returns the level for `PlayerCommandOrigin + 0x20` or
`ServerCommandOrigin + 0x18`. `VirtualCommandOrigin + 0x24` delegates to the
same slot on its underlying origin. AutoBuilder's temporary allowances match
its exact fill rectangle or ticking-area name and are consumed by the native
check. The rest of command execution, including permissions, remains native.

The byte matcher supports full-byte and half-byte masks. On 1.14.3002.0 x86,
the piston checks match uniquely at `0x0132F082` and `0x0132F5B3`, the ticking-area
check at `0x0155D609`, and the max-player check at `0x00E270A0`. The sponge
frame and four checks also match uniquely. The surrounding ownership and fill
layouts differ; the DLL still requires the 1.16.40.02 profile. Structure
limits, End gateway, and village size have no verified UWP binding in this build.

The user confirmed long lines into unloaded terrain in game. For regression
checks, import a small classic schematic and check `/tickingarea list`,
Undo/Redo, and Ctrl+L during a distant build. Rejoin the same save if it closes
during area cleanup. To verify the new ModManager switches in game, compare
slime blocks moved by a piston with **EPPL optimization** off and on, and
check whether an isolated water stream creates source blocks with **Brison
infinite water** enabled.

### Native 3D outlines

The native selection pass (`0x00994B30`) provides the live
`LevelRendererPlayer` and a `BaseActorRenderContext`. Like the vanilla call
site at `0x00994BB9`, the outline renderer obtains the `ScreenContext*` from
`BaseActorRenderContext + 0x1C` first. The tessellator (`+0x68`) and color
state (`+0x1C`) are fields of that inner object. Reading them directly from
the outer object gave the tessellator access violation in the earlier x86
build. The outline uses the game's box tessellator (`0x00993EE0`) and
selection material; it flushes through `0x009AF370` using the x86
caller-cleaned ABI and restores translation and color after drawing.

## Local cursor reach and lighting

| Binding | x86 RVA |
|---|---:|
| Play-screen pick frame (virtual slot 97) | `0x0059BF00` |
| Solid and liquid block cursor calls into `BlockSource::clip` | `0x0059E31F`, `0x0059E3EB` |
| `BlockSource::clip` | `0x0150DF50` |
| Final play-screen cursor limit load and out-of-range result | `0x0059F40A`, `0x0059F4B3` |
| Native block-use/break validator and distance comparison | `0x012DF5D0`, `0x012DF796` |
| Overworld/End `BaseLightData` builder (virtual slot 4) | `0x009B3140` |
| Nether `BaseLightData` builder (virtual slot 4) | `0x0185EAF0` |

Build Reach validates the client from the play screen at `+0x128`. The pick
scope is thread-local and requires the camera actor to match the current
local player. Only the two block-cursor calls on that player's region can
use a farther endpoint; the start, direction, and filtering stay vanilla.
After entity picking, the same routine re-reads the old range from `ESP+0x54`
and discards any hit beyond it. The adapter raises that final cursor limit
only if the `Level` in `ESI` is the scoped local level and the current solid
block and face match the extended ray's result. It preserves the original
comparison, follow-up view-direction check, and native register state. The
entity ray and entity hits are unchanged.

The cursor limit is separate from the integrated world's authoritative block
action limit. `ItemUseInventoryTransaction` checks block use and completed
breaks against the stock 12.5/7.5-block thresholds. The action bridge changes
only the scalar extent fed to that comparison. It requires a recent local
client frame and a `ServerPlayer` with the matching `ServerLevel`, actor ID,
and dimension. It leaves item use in air, entity interactions, other players,
and remote servers untouched. The game still runs its normal comparison and
the other action checks; no packets are rewritten.

`.bh reach` changes the same settings as ClickGUI without reloading. The
ten-second `.bh reach trace` records actual solid-ray and final cursor hits
from the same pick frame, with origin-to-hit distance and block coordinates.
It also counts matching host actions that reach the distance comparison.
The trace is local and scoped to the selected range and dimension.

Both light-data builders read the native gamma and write it to
`BaseLightData + 0x14`. FullBright raises that field to at least `10.0` in
the local world's temporary lightmap data. Disabling FullBright leaves the
next lightmap update unmodified. It does not write the `gfx_gamma` option
or add a gameplay effect. The two modules are bound independently and hidden
if their own bindings fail validation.

## World placement and mining helpers

| Binding | x86 RVA |
|---|---:|
| `GameMode` constructor writes its `Player*` at `+0x8` | `0x012C23C0` |
| `Player` stores its `GameMode` at `+0xE28` | `0x0124ECA9` |
| `GameMode::buildBlock` and `SurvivalMode` wrapper (slot 6) | `0x012C3C90`, `0x012C59B0` |
| Native placement-target helper and replaceability virtual call (slot 108) | `0x012C54D0` |
| `Actor::lerpMotion` stores velocity at `+0x3D4` (slot 37) | `0x010C49E0` |
| `GameMode::startDestroyBlock` and `SurvivalMode` wrapper (slot 1) | `0x012C2AF0`, `0x012C5930` |
| `GameMode::continueDestroyBlock` and the Survival progress addition | `0x012C34C0`, `0x012C378E` |
| `BlockSource` chunk lookup shared with `getBlock` | `0x01509910` |

`WorldTools.cpp` computes placements and nearby sweep cells without a game
dependency. `NativeWorldTools.cpp` accepts only the verified local player and
its own `GameMode`; it checks the chunk and dimension height before looking up
a `Block`. It recognizes Air directly and uses the same `BlockLegacy` slot
and material field (`+0xA0`) as the native placement path for other blocks.
Bridge and Pillar call the native placement method with the held stack and
an adjacent support face, preserving the SurvivalMode wrapper. Pillar reads
Space from the native key feed and sets vertical motion only if placement
actually changed the target.

Scaffold's `Spoof` checkbox is bound independently. Vanilla `button.slot1`
calls the x86 hotbar selector at `0x001085E0` with `IClientInstance` in `ECX` and
the 1-based slot in `EDX`. Its checked store (`0x0010861C`) uses the player's
`PlayerInventory + 0x8`. The port probes slots 0–8 using the existing native
inventory getter, calls the selector if the player is not holding a block,
then defers placement until a later tick. No item is inserted or replaced.

Nuker records the hit state before the original start-mining call and
queues the sweep only when native Creative mining succeeds. Automatic sweeps
need the separate `Auto destroy` switch. Each local player tick checks at most
96 cells and attempts at most four eligible blocks via virtual slot 1. The
job is discarded on a world/participant change, menu pause, or disable. No
server network hooks, forged packets, or extended mining range are needed.
InstaBreak scales the computed positive mining delta in `XMM1` immediately
before native code adds it to progress at `GameMode (EDI) + 0x1C`. The stock
hardness, progress threshold, and server validation still run. All new tools
are disabled when the DLL starts.

## Overworld appearance, camera and tick rate

| Binding | x86 RVA |
|---|---:|
| `OverworldDimension` fog color, virtual slot 39 | `0x01971450` |
| `Dimension` constructor's level store (`+0x24`) and the daylight lookup that reads it | `0x01543E5B`, `0x015455F0` |
| Skylight input written to `BaseLightData + 0x18` | `0x009B31EA` |
| World-camera FOV call and result before radians conversion | `0x000ED556`, `0x000ED55B` |
| Separate hand FOV call (unchanged) | `0x005A08B8` |
| Shared `Timer::advanceTime` and elapsed-tick adjustment site | `0x010A9330`, `0x010A9456` |

NightMode and RainbowSky override the verified local Overworld's fog tint.
The first port compared the active level against `Dimension + 0x2C`, which
the constructor zeros. The corrected comparison matches the level pointer
used by the daylight lookup at `+0x24`. `.bh diag` shows `RainbowSky applied`
once the local renderer has consumed the tint.
NightMode also caps the temporary skylight input at the vanilla night floor;
neither changes the saved world clock. Zoom runs after `getFov` returns degrees
in `XMM0`, before the camera converts it to radians. `EBP-0x78` retains the
`ClientInstance` for that render frame. The separate hand projection does
not pass through the hook.

The client and embedded `ServerInstance` each advance a simulation timer.
The DLL matches the live pointers at `Minecraft + 0x70` and cross-checks the
server timer against `ServerInstance + 0x60`. The bridge adjusts the elapsed
tick contribution in `XMM1`, before vanilla adds the fraction and computes
the tick count. `ESI` holds the timer and its native rate is at offset zero.
The game retains its pause path and catch-up cap. No persistent timer field
is overwritten, so when disabled or detached the next call uses vanilla timing.

## Visual overlays and HUD

| Binding | x86 RVA |
|---|---:|
| `BlockSource` actor query and vanilla caller | `0x0150B4A0`, `0x0059E80E` |
| `Actor::getNameTag` and `Actor::getArmor` | `0x010C8F60`, `0x010C4C20` |
| BlockLegacy name store at `+0x8` | `0x01404102` |
| Overworld time-of-day virtual function, slot 53 | `0x01547C10` |
| Local camera-to-player sync and native Euler conversion | `0x00849420`, `0x000EAD50` |
| Waypoint save identity | `ServerLevel` slot `0x1C` (`0x01029390`) reads `LevelStorage*` at `+0x1C24`. `DBStorage` (`0x025BCF5C`) snapshot slot `0x15` (`0x01610640`) reads the directory string at `+0x70`, including the length and SSO capacity at `+0x80`/`+0x84`. |

The actor query returns a native `{count, pointer}` span via caller-provided
storage; the query takes the same AABB, flags and excluded-actor span as
vanilla picking and pops 20 stack bytes. The array belongs to the game. The
sampler copies positions, bounds and strings on the local update path; the
HUD never owns or retains actor pointers. Container/ore scanning uses loaded
chunks, samples at most 400 cells per tick, and clears on world changes.
World markers use the checked render origin and the camera's actual FOV, with
an angle-based screen projection. Armor is displayed as text in the x86 HUD
and extra nameplates, not as native item icon rendering.

TimeChanger matches the local client dimension via `Dimension + 0x24`; it
does not touch the server clock. Freelook skips the verified local camera
heading sync while enabled. NoHurtcam removes roll from the quaternion at
`Camera + 0x80` using the native Euler convention around the same sync call.
They do not use a network hook. Waypoints follows the integrated `ServerLevel`
chain and reads the immutable DBStorage directory used by the snapshot routine.
The directory is a key into Horion's own files under `LocalState` on UWP
or `%AppData%\MinecraftPE\games\Horion` on Win32Craft. The file header
verifies the full key; commands replace the previous data after a complete
write. Missing storage bindings leave session-local waypoints available.
Nether/Overworld projection optionally
converts X and Z by the native 8:1 ratio. Compass displays current-dimension
waypoints at their bearings, independent of the projected overlay.

Win32Craft uses the `win32craft.dll`/`Win32Bootstrap` identity check to choose
its settings directory and cursor adapter. UWP uses package `LocalState`.
`Horion/Win32/Settings.cpp` loads `settings.json` before the overlay becomes
active and replaces it after a complete write. Keybind changes persist on
`.config save` or on Ctrl+L after client cleanup.

`Hud.cpp` draws the additional HUD widgets. FPS samples native HUD frames;
CPS counts mouse-down edges in the last real-time second. Keystrokes use the
default W/A/S/D/Space keys. TabGui and ArrayList operate the same settings as
ClickGUI; an ArrayList click is accepted only while the game cursor is free.
`Always show` is restricted to an active local HUD, not the title screen.

## Local Movement

| Binding / ABI evidence | x86 RVA or layout |
|---|---|
| `LocalPlayer::normalTick` (slot 39, ECX player, `ret`) | `0x00842AB0` |
| `Actor::setMotion` and `LocalPlayer::setPos` (`Vec3 const&`, `ret 4`) | `0x010C49E0` (slot 37), `0x00845080` (slot 12) |
| `Actor::move`, LocalPlayer and Player entries (slot 19, `ret 4`) | `0x010BA9F0`, `0x00843B50`, `0x012443B0`; direct calls at `0x00843BE3`, `0x012443BB` |
| Ground, step-height and fall-distance evidence | `0x010BBEEC` stores on-ground at `Actor + 0x15C`; `0x010BADD9` reads step height at `+0x1AC`; `0x010C179E` clears fall distance at `+0x158` |
| `Actor` water and lava predicates (AL); `Player` sleeping and item-use timer | `0x010BA080` (slot 64, reads `+0x1C9`), `0x010BA2B0` (slot 68); `0x01241850` (slot 89, reads `+0x18B8`), `0x012440C0` (slot 285, EAX from `+0xCC8`) |
| Sneak/sprint getters and LocalPlayer setters (`bool`, `ret 4` for setters) | `0x010C5200` / `0x008453F0` (slots 91–92); `0x0121FDA0` / `0x008454D0` (slots 262–263) |
| Native ground jump; `Mob` jump power (x87 ST0) and ladder ascent | `0x00848F20` (slot 337); `0x0121FB10` (slot 271, consumed at `0x0121ED39`), `0x012256C0` (slot 333, writes `Actor + 0x3D8`) |
| Client and host fall damage (slot 173, one float, `ret 4`) | `0x00847770`, `0x0121B0F0` |
| `Mob::knockback` / `ServerPlayer::knockback` (slot 258, `ret 0x1C`) | `0x0121A400` / `0x0102AB20`; server calls Mob at `0x0102AB8B` before reading the three motion components |
| `WebBlock::entityInside` (slot 104, actor is the third stack argument, `ret 0xC`) | `0x015042D0`, `WebBlock` vtable `0x025B6690` |

`NativeMovement.cpp` derives a short-lived scope from the checked LocalPlayer
and active integrated ServerLevel. It matches client actor and level pointers
and dimension; the host callback can act only on a `ServerPlayer` with the
same unique ID (`Actor + 0xC8`), dimension and integrated Level (`+0x2BC`). LAN
guests, remote servers, other entities, and the dedicated server are unchanged.
The input-controlled effects write the native motion vector at `Actor + 0x3D4`
through the verified setter on the client tick. Detours use the x86 thiscall
stack layout with a fastcall adapter. NoFall passes zero to the two native
fall-damage methods. Velocity adjusts the native change in motion before
the ServerPlayer wrapper reads it. No packet is constructed by the port.

`Step` temporarily sets `Actor + 0x1AC` for the scoped native move and restores
it on return. For `Spectator`, `Actor::move` reads `HAS_COLLISION` (flag 47) at
`0x010BAB1F`. The bridge at `0x010BAB2E` receives Actor in EDI and the flag in
AL. It can clear only AL for the verified Creative host; MinHook's continuation
executes the native test and branch. A false flag takes the vanilla direct-move
path; saved metadata and game mode are not changed. The port requires a
revalidated fallback position before phasing and attempts to restore it if
the player's bounding box is blocked when phasing ends. Client update cleans
up owned sneak/sprint state and an active phase before Ctrl+L detaches hooks.

Spectator also skips the inside-block draw for the active local phase actor.
PlayScreen calls `FullScreenEffectRenderer` at `0x005A050C`, passing the viewed
actor as the third stack argument (`[EBP+0x10]` in `0x00958A30`). The detour at
`0x00958EC8` skips the tint lookup and `0x009590C0` block draw by using the
renderer’s original no-draw exit at `0x00958EF2` (`ret 0x10`). The other
fullscreen effects have already run. This is the x86 counterpart of the
inside-block draw skipped by the original x64 Spectator.

For `InventoryMove`, the game thread reads the current top `UIScene` only while Alt
is held. The client stack getter at `0x0011A7F0` (slot 206, `ClientInstance +
0x340`) precedes the main stack getter `0x0011A800` (slot 207), following
`ClientInstance::getTopScreenName` at `0x00117800` and its choice at
`0x0067FA97`. `SceneStack::top` at `0x0067ED00` (slot 9) checks the begin/end
fields at `+0x4`/`+0x8`. Only a `UIScene` with a live `ScreenView` at `+0x18`
and a crafting or chest controller at `ScreenView + 0x38` qualifies. Their
vtables (`0x024F5564`, `0x025C10C4`) are verified at PE-relocated constructor
stores `0x002D9EC6`, `0x0180B8AF`. A lower rendered scene cannot qualify.

`Movement.cpp` keeps movement math and the bounded walking search independent
of Minecraft. FollowPath uses at most 700 search visits by default, checks
loaded blocks on the game thread, and validates the next step again while
walking. World, dimension or player changes discard the route and saved
footing. `Win32Movement` checks input priorities, route limits, head clearance,
and cancellation; `Win32ClickGui` and `Win32Visual` check the full catalog and
HUD switches. `.bh diag` reports how many native Movement bindings installed,
not whether those modules have been exercised in the game.

## Local Player helpers

| Binding / ABI evidence | x86 RVA or layout |
|---|---|
| `GameMode::attack` and the SurvivalMode wrapper (slot 14, AL result, `ret 4`) | `0x012C2850`, `0x012C58A0`; the wrapper jumps to the shared attack method |
| Local `Mob::getAttackAnim` (slot 284, partial tick on stack, x87 ST0, `ret 4`) | `0x0121F730` |
| Start using item (stack reference and duration, `ret 8`) | `0x012436A0`; second argument is stored to `Player + 0xCC8` at `0x0124371A` |
| ServerPlayer armor setter and shared armor getter | `0x0102D8A0` (slot 143, `ret 8`), `0x010C4C20` (slot 144); ArmorItem stores slot/defense at `+0x140`/`+0x144` in `0x012E7DE0` |
| ServerPlayer offhand setter (slot 152, `ret 4`) | `0x0102D980`; `0x01250460` fetches slot 1 from `Actor + 0x498` before checking whether it contains a totem |
| Hand container constructor and indexed accessor | `0x010B5595` initializes the hand container through `0x010D3810`; vtable store `0x01663467`; slot 5 at `0x016634B0` |
| Player native drop (slot 216, stack and flag, AL result, `ret 8`) | `0x0124D180` |
| ItemStack copy constructor and compatibility predicate (`ret 4`) | `0x013379D0`, `0x0133A550`; the copy constructor includes the native variant at `+0x58` |
| Native empty stack and recognized ChestBlock | Empty-stack RVA `0x02B27228` is loaded by the selected-item getter; chest constructor store at `0x01435496` identifies vtable `0x02599C64` |

`NativePlayerTools.cpp` publishes a short-lived local-player scope (level,
authoritative ServerLevel, unique ID, dimension, and input state). The shared
`ServerPlayer::normalTick` hook (`0x0102B0D0`) verifies that identity again at
the server callback and gives any queued Item NBT operation priority. Each
inventory effect rechecks Creative and command permission on that actor. Gear
changes use native ItemStack copies, the native equipment/inventory setters
and the existing inventory sync. StackableItem consults the native compatibility
predicate and per-item limit, ignores user tags (`ItemStack + 0x10`), and only
changes counts in temporary copied stacks before calling the setters. Cleanup
uses the native drop result before clearing the slot.

ChestAura uses the fresh native crosshair block hit, loaded-chunk lookup,
and ordinary `GameMode::buildBlock` interaction with an empty hand. MidClick
uses the same post-pick point as the mob SNBT reader but only accepts a
RemotePlayer in the current local Level. NoFriends guards the local
GameMode's attack entry against those session names only. AntiBot
filters the actor sample used by Visual. FastEat alters the per-use timer
argument, not an Item definition; NoSwing supplies a zero presentation value
without intercepting input or swing events. The adapters do not fabricate
packets or apply to LAN guests, dedicated servers, or remote worlds.

Player smoke test (pending in-game): try the new options separately in a
disposable local Creative world with operator permission. Give the inventory
two plain armor pieces of the same kind, a totem, and two compatible ordinary
stacks. Verify item counts and old gear after each operation. Repeat with a
shield in the offhand, customized armor, or tagged stacks to check they stay
unchanged. Queue `.inv clean` with a single unkept category; verify drops
appear in the world and `.inv stop` cancels. Approach a regular chest with an
empty hand, compare food timing, and check that NoSwing does not suppress
mining. Check `.bh diag`, the friend roster, and Ctrl+L. ChestStealer's native
quick-transfer smoke test is below.

## ChestStealer, Combat and remaining Misc modules

| Binding | x86 evidence |
|---|---|
| Open chest slot lookup | `0x002BF820` (`ChestScreenController` slot `0x32`, `ret 8`). The controller's `+0x85C` points to `ChestContainerManagerController` (`0x025D0A10`); its slot 2 (`0x01279C60`) resolves the collection. `LevelContainerModel` slot 8 (`0x012A0640`) checks the slot against the vector of 96-byte stacks. |
| Native chest quick-move and close | `0x002C9190` calls `0x002BE860` with count, string reference and slot (`ret 0xC`). Quick-move checks slot `0x23` (`0x005452B0`) before transferring. Slot `0xD` (`0x003AAEC0`) sets the normal leave-screen flag at `+0x5B8`. |
| Combat entity selection | The virtual call at `0x015042DB` verifies actor type slot `0x9F` beyond the NoWeb detour. The native entity constructor `0x0164D6F0` writes the 92-byte result with four arguments (`ret 0x10`). Attack and the SurvivalMode fallback are shared with NoFriends. |
| Native combat swing | `LocalPlayer` slot `0xCC` (`0x008452C0`, no stack arguments) starts the normal swing at `Mob + 0x574` and resets its timer at `+0x578`. |
| AntiImmobile and NoPaintingCrash | Player slot `0x55` (`0x01244990`) reports immobility. `PaintingRenderer` slot 2 (`0x008BC290`, `ret 8`) reads the painting at the start of its render data. |
| Vanilla+ | `FlyingItemRenderer`'s render entry is `0x001AD630`. `0x001AD6CC` compares the transient XMM1 age with the stock 0.15-second duration; the bridge scales age without modifying item state. |

ChestStealer checks the top client-first scene and the chest's own interaction
predicate for a local Creative operator. It waits for the earlier slot change
before sending another native UI action and only closes when eligible stacks
are gone. Combat checks the current local actor span and uses the player's own
game mode. It traces visibility through the original block-ray function, using
the Build Reach trampoline if installed, so the visibility ray keeps its own
range. Selection tuning does not write mob dimensions or change authoritative
attack limits. The local Teams filter uses name colors; the native alliance slot
returns false in this profile.

Fucker and Teleport reuse the loaded-region block checks. Teleport submits the
ordinary `/tp` command via the verified local HUD sender. Freecam applies
the existing Creative Spectator controls to the local avatar and validates its
saved footing again before restoring the starting pose. Ctrl+L restores that
pose on the client thread when the same clear local world is still active.

New-module smoke tests (pending in-game): separately try ChestStealer with both a
small and a double chest, an almost full backpack, and the close delay. Test
Combat helpers on mobs in a disposable local world, including a target behind
a block and a fully drawn bow. Check an ordinary attack with Teams enabled on
matching and different name colors. Test Teleport with teleport permission and
verify the return from Freecam after both toggling it off and pressing
Ctrl+L. Compare item pickup and painting presentation before and after the
respective Misc switch. `.bh diag` reports binding counts for Combat, Misc
and Player.

## Clipboard and item NBT

AutoCords and item SNBT use `Windows.ApplicationModel.DataTransfer.Clipboard`
on the UWP main-view dispatcher, not the render or server thread. Results
are collected without blocking the game; no exported text is written to logs.

Item NBT resolves the integrated `ServerLevel` through `ServerInstance + 0x54`,
then `Minecraft + 0x6C`, then the level handle at `+0x4`. Each request is
short-lived and keyed by that `ServerLevel`, the local actor's unique ID, and
dimension. Only a matching `ServerPlayer::normalTick` (`0x0102B0D0`) can process
it. Before writing, it checks the server player's Creative mode and command
permission. The same inventory setter and sync used by the vanilla `/replaceitem`
path apply the already parsed stack. There are no synthetic inventory packets
or changes to the remote client path.

The SNBT codec exchanges a bounded little-endian `CompoundTag` payload with
the verified native string input/output vtables. Minecraft constructs, saves,
and destroys the actual `ItemStack` and tags using its own ABI and allocator.
AutoCords uses that same path for a single `BlockEntityTag` item, independently
of whether clipboard export succeeds. The profile hides `Give block item` if
the required bindings are unavailable.

`NbtReadFix` changes only the export selection: the same saved stack is
formatted either as the full compound or as its `tag` child. `.nbt save`
always exports the full compound. `Nbt` handles a single physical right-button
press after native picking in the same local world. An entity hit has kind
`1`, with the actor at `Level + 0x63C` (hit result `+0x38`). The reader checks
the actor's level and `Actor::save` (`0x010C5260`, virtual slot 155) before
serializing. It never retains the native actor pointer across frames. It
does not intercept the normal mouse action or write back to the entity.

`tests/verify_x86_profile.py` checks PE identity, the `IMinecraftGame` base
adjustment, and that each runtime pattern resolves uniquely to its declared
RVA. It also checks the nested selection context, the two block ray call
targets, both gamma stores, and the local-authority and item/tag bindings.
It also verifies the stock cursor limit and the authoritative block-action
range inputs. `Win32CursorLimitBridge` checks the x86 stack, registers, SIMD,
and flags using synthetic cursor, action, FOV, timer, mining and collision frames.
The collision test also exercises MinHook's relocation of the short branch.
`Win32HookLifetime` checks that a detached hook with an active callback
cannot release its trampoline early. These checks do not run the game.
In a disposable local world, aim at a block with
AutoBuilder's `Render selection` enabled to check the outline, try Build Reach
against a distant block, and
compare lighting with FullBright on and off at night. Try `.nbt read` on a
known item, then `.nbt give` to an empty slot, and verify persistence after
reopening the world. `.bh diag` reports the stages observed since DLL startup
and the location of `HorionWin32.log`.
Startup and first-use messages are also sent to `OutputDebugString`.

For the new modules, right-click a pig with `Nbt` enabled; test `.nbt read`
and `.nbt save` with `NbtReadFix` off. Compare an Overworld daytime scene with
NightMode and RainbowSky, and check that holding/releasing C leaves the hand
projection alone. Start a redstone clock at 5, 20 and 40 TPS and compare its
period in real time; `.bh diag` reports whether both timers were reached.
Finally, try Ctrl+L both during play and with ClickGUI open, and check mouse
capture, native timing and whether the DLL can be loaded again.

World smoke test: use plain blocks in a disposable world. Bridge off a stone
edge, then hold Space on a clear column with Tower and blocks selected.
Use a one-block-radius `Veinminer` sweep on mixed blocks in Creative, then
compare mining identical blocks with the same tool and InstaBreak off/on in
Survival. `.bh diag` reports the native binding and action count for each.

Visual smoke test: hold a tool with stone elsewhere in the hotbar, enable
`Scaffold > Spoof`, and approach a safe edge. Check the slot really changes
and that no block appears when the hotbar is empty. In the local world enable
HUD FPS/CPS, TabGui, ArrayList and armor; test the arrows and visible-cursor
clicks. Spawn a visible mob to test the overlay/minimap. Add a point with
`.wp add test`, turn toward it with `Compass > Show Waypoints` on, then rejoin
the world and check `.wp list`. A second save should have its own list.
Compare the visible sky with TimeChanger enabled. In Freelook, walk forward
while looking sideways, then turn it off; check native
camera behavior before and after NoHurtcam. Use `.bh diag` if a row is
missing, and check unloading again with Ctrl+L.

Movement smoke test (pending in-game): in a disposable local world check
`.bh diag` for `24/24`, then try a nearby `.path xz` route over a one-block stair
and cancel it with **W**. Use **Alt** to walk in an open chest; repeat without
Alt and with chat open to check that neither moves. In Survival, compare a safe
fall and a source of knockback with NoFall and Velocity off/on. Test a
ladder, a web, and a shallow pool before trying the other air effects one at a
time. In Creative, enable Spectator from clear footing, fly through a thick
wall in first person, and check that the block texture no longer fills the
screen. Disable Spectator both outside and inside the wall and compare ordinary
rendering. Check Ctrl+L while AutoSneak is active; then reload and confirm the
switches start off.
