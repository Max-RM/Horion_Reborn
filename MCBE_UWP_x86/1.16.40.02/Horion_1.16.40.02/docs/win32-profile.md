# Minecraft 1.16.40.02 Win32 profile

`Source/Win32/GameProfile.h` is specific to the PE32 executable with MD5
`828a5114e3c7c8a1fda5d3b621cc1980`, the same input recorded in the x86 IDA
database. The supplied x64 database and x64 executable have different input
hashes, so the referenced x64 function entries were also compared with the
actual executable before using them as anchors.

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

Compass uses this same HUD path and the verified local player's yaw, without
installing a new game hook. A yaw of `0` faces `Z+`; `-90` faces `X+`. It does
not require the construction bindings or the coordinates HUD to be enabled.

### Ctrl+L shutdown

The native key feed recognizes Ctrl+L before ClickGUI handles typing. The
client update closes the overlay, releases its HUD model reference and returns
the mouse if ClickGUI owns it and the same HUD is still active. The worker
stops new movement, item and clipboard operations and detaches the MinHook patches; the
last callbacks can still call vanilla while their trampolines are valid.
`Source/Win32/HookLifetime.cpp` checks the other threads' instruction pointers
and live stacks for DLL or trampoline addresses after detaching. Clipboard
delegates must have released the C++/WinRT module lock before that check. If
cleanup cannot be confirmed, the worker logs the reason and retains the DLL
rather than freeing executable code a game thread might still return to.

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
at `Commands/tick` using a retained, verified HUD model. A world or dimension
change clears incomplete selections, commands, and replay history.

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

AutoBridge's `Spoof` checkbox is bound independently. Vanilla `button.slot1`
calls the x86 hotbar selector at `0x001085E0` with `IClientInstance` in `ECX` and
the 1-based slot in `EDX`. Its checked store (`0x0010861C`) uses the player's
`PlayerInventory + 0x8`. The port probes slots 0–8 using the existing native
inventory getter, calls the selector if the player is not holding a block,
then defers placement until a later tick. No item is inserted or replaced.

AreaBreak records the hit state before the original start-mining call and
queues the sweep only when native Creative mining succeeds. Automatic sweeps
need the separate `Auto destroy` switch. Each local player tick checks at most
96 cells and attempts at most four eligible blocks via virtual slot 1. The
job is discarded on a world/participant change, menu pause, or disable. No
server network hooks, forged packets, or extended mining range are needed.
FastBreak scales the computed positive mining delta in `XMM1` immediately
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
heading sync while enabled. ShakeControl removes roll from the quaternion at
`Camera + 0x80` using the native Euler convention around the same sync call.
They do not use a network hook. Waypoints are keyed by the active world and
are cleared when it is left or replaced. Nether/Overworld projection optionally
converts X and Z by the native 8:1 ratio.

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
stack layout with a fastcall adapter. FallGuard passes zero to the two native
fall-damage methods. VelocityTune adjusts the native change in motion before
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

For `InvMove`, the game thread reads the current top `UIScene` only while Alt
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
and the existing inventory sync. StackLimit consults the native compatibility
predicate and per-item limit, ignores user tags (`ItemStack + 0x10`), and only
changes counts in temporary copied stacks before calling the setters. Cleanup
uses the native drop result before clearing the slot.

ChestAssist uses the fresh native crosshair block hit, loaded-chunk lookup,
and ordinary `GameMode::buildBlock` interaction with an empty hand. MidClick
uses the same post-pick point as the mob SNBT reader but only accepts a
RemotePlayer in the current local Level. FriendFilter guards the local
GameMode's attack entry against those session names only. EntityFilter
filters the actor sample used by Visual. QuickEat alters the per-use timer
argument, not an Item definition; SwingAnim supplies a zero presentation value
without intercepting input or swing events. The adapters do not fabricate
packets or apply to LAN guests, dedicated servers, or remote worlds.

Player smoke test (pending in-game): try the new options separately in a
disposable local Creative world with operator permission. Give the inventory
two plain armor pieces of the same kind, a totem, and two compatible ordinary
stacks. Verify item counts and old gear after each operation. Repeat with a
shield in the offhand, customized armor, or tagged stacks to check they stay
unchanged. Queue `.inv clean` with a single unkept category; verify drops
appear in the world and `.inv stop` cancels. Approach a regular chest with an
empty hand, compare food timing, and check that SwingAnim does not suppress
mining. Check `.bh diag`, the friend roster, and Ctrl+L. AutoLoot's native
quick-transfer entry is not part of this pass.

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
and the location of `BuildHelperWin32.log`.
Startup and first-use messages are also sent to `OutputDebugString`.

For the new modules, right-click a pig with `Nbt` enabled; test `.nbt read`
and `.nbt save` with `NbtReadFix` off. Compare an Overworld daytime scene with
NightMode and RainbowSky, and check that holding/releasing C leaves the hand
projection alone. Start a redstone clock at 5, 20 and 40 TPS and compare its
period in real time; `.bh diag` reports whether both timers were reached.
Finally, try Ctrl+L both during play and with ClickGUI open, and check mouse
capture, native timing and whether the DLL can be loaded again.

World smoke test: use plain blocks in a disposable world. Bridge off a stone
edge, then hold Space on a clear column with AutoPillar and blocks selected.
Use a one-block-radius `Veinminer` sweep on mixed blocks in Creative, then
compare mining identical blocks with the same tool and FastBreak off/on in
Survival. `.bh diag` reports the native binding and action count for each.

Visual smoke test: hold a tool with stone elsewhere in the hotbar, enable
`AutoBridge > Spoof`, and approach a safe edge. Check the slot really changes
and that no block appears when the hotbar is empty. In the local world enable
HUD FPS/CPS, TabGui, ArrayList and armor; test the arrows and visible-cursor
clicks. Spawn a visible mob or add a waypoint with `.wp add test`, test the
overlay/minimap, and compare the visible sky with TimeChanger enabled. In
Freelook, walk forward while looking sideways, then turn it off; check native
camera behavior before and after ShakeControl. Use `.bh diag` if a row is
missing, and check unloading again with Ctrl+L.

Movement smoke test (pending in-game): in a disposable local world check
`.bh diag` for `24/24`, then try a nearby `.path xz` route over a one-block stair
and cancel it with **W**. Use **Alt** to walk in an open chest; repeat without
Alt and with chat open to check that neither moves. In Survival, compare a safe
fall and a source of knockback with FallGuard and VelocityTune off/on. Test a
ladder, a web, and a shallow pool before trying the other air effects one at a
time. In Creative, enable Spectator from clear footing, move through a single
wall, and disable it both outside and inside the wall. Check Ctrl+L while
AutoSneak is active; then reload and confirm the switches start off.
