# McChinaDev desktop x86 profile

This is the first desktop-specific Horion target. Its native adapter and
profile live in `Horion/McChinaDev/`, with independent CMake and Visual Studio
outputs. It shares the ClickGUI, HUD, Compass and construction logic, MSVC x86 string
layout, diagnostic writer and `HookLifetime` with the 1.16.40.02 port. It
does not link the UWP adapter or the Windows Runtime libraries.

## Reference image

The supplied `unpacked_Minecraft.Windows.exe` is PE32/`0x014C`, timestamp
`0x60B77733`, base `0x00420000`, `SizeOfImage` `0x0859B000`, entry RVA `0x5754`.
Its executable `.text` starts at RVA `0x1000` (virtual size `0x04F61000`;
raw size `0x04F60800`). The checked SHA-256 values are:

- Stock: `b69a4cfeda3ec7756f25b295db5e34e8d620fc294f931cb14b5e2ecd920c85cb`.
- EPPL additional performance patch only: `b7968a917aceec8c70d4f5539fc5f444c269980db693cbece46fee97d6e45b6c`.
- Six `!Mods` groups applied: `309fb635ff083c9e671bb1121d14f5778c29624e2b0516d821212e7703ad8ae5`.

The supplied IDA database has a different stored input hash. The previously
patched `.text` differed from the database at 42 bytes. The database was used as a map;
the bindings below were checked against the local EXE, including the call
sites, RTTI, and return instructions. The runtime checks PE metadata, the
preferred mapping base (relocations are stripped), and native signatures.
The offline verifier also compares the full file hash.

## Native chat adapter

| Binding | RVA and ABI |
|---|---|
| Chat send registration | `0x00671910` installs the `button.send` callback vtable `0x04FAB4BC`. Its invoke slot points to `0x0066C620`, which calls `0x00672490`. |
| Common chat submit | `0x00672490` takes `ChatScreenController` in ECX with no stack arguments. The hook sees the editable string at `+0x610` before routing. The controller vtable is `0x04FAA464`; the primary model pointer is at `+0x600`. |
| Routes after submit | Regular and alternate chat reach `0x00ACC410` and `0x00B454C0`. Regular and alternate slash commands reach `0x00AC8BC0` and `0x00B2E6E0`. Horion consumes its own commands before any of these paths and forwards other input intact. |
| Client and GUI data | `ClientInstanceScreenModel` vtable `0x0501E744`, client pointer at `+0x10`. `ClientInstance` vtable `0x04F7B484`, slot `0xCE` via `0x00105F32` to `0x00406BE0`, reads `GuiData*` at `+0x4BC`. `GuiData` primary vtable is `0x04F9C96C`. |
| Native chat feedback | `0x005CA320`; the native caller at `0x00ACC790` passes `GuiData` in ECX and two string references on the stack. The second is an empty string; the callee uses `ret 8`. |
| Native string ownership | `0x0034CA50` assigns text with the game's allocator (`ret 8`), and `0x0033F8F0` destroys the string. Both use the verified 24-byte x86 layout. |

For recognized commands, Horion clears the submitted string's length
and first character, as at `0x00672A59`, and retains the game's allocation.
Matching folds Latin case, pasted spaces and full-width Latin input. Ordinary
game input is forwarded untouched. The diagnostic log records the first
native submit, the length/capacity and prefix category of the first eight
forwarded submissions, Horion responses and unload. It does not record
ordinary chat text. An unverified game feedback path still leaves the
response in the log.

## Desktop unload shortcut

**Ctrl+L** is checked by the existing unload worker while a window owned by
the game process has focus. The worker waits on the same event as `.bh unload`
and checks the keys on each 16 ms timeout. Losing focus disarms the shortcut;
releasing it in the focused game re-arms it. The shortcut is available even
if chat or ClickGUI cannot be installed. With ClickGUI open, the unload worker
waits for the client update to close the menu and restore the mouse if it
still owns the active HUD. After mouse and camera cleanup, the live client
update posts `Uninjected.` to the same local world's chat. If the client or
chat feedback is unavailable, the worker continues unloading. It disables
the native hooks and waits for callbacks to leave before freeing trampolines.
If cleanup has not finished, the worker retains the DLL and accepts a fresh
**Ctrl+L** press.

## Local coordinates

The factory at `0x00457694` passes the `MinecraftGame + 0x18` interface to
`ClientInstance`; the constructor stores it at `ClientInstance + 0x64`. The
profile checks the primary (`0x04F800CC`) and secondary (`0x04F80190`) vtables.
The local server start at `0x004990EC` stores the `ServerInstance`
(`0x0515AE38`) at `MinecraftGame + 0x1DC`. The client player getter (slot
`0x1B`, `0x004072A0`) reads `ClientInstance + 0xB4`. The profile requires
both the local host and a `LocalPlayer` (`0x05072840`). Actor slot `0xE`
(`0x02218A10`) reads the current three-component vector at `+0x3EC`, also
stored by `0x0222EAAB`. These bindings are optional and read-only.

For the in-game smoke test, load `HorionMcChinaDev.dll` into the supplied
desktop executable and open game chat in a local test world with **T**. Try
`.bh diag`, `.bh help` and `.coords`, send an ordinary message, then run
`.bh unload`. Reload the DLL and use **Ctrl+L** with the game focused, then
check for `Horion McChinaDev unloaded.` in the log and reload again.
Paths and build commands are in the
[README](../../README.md#mcchinadev-desktop-x86).

## ClickGUI: comparison with UWP 1.16.40.02 x86

The comparison used `Minecraft.Windows.exe_1.16.40.02.i64` from the x86 UWP
package and `unpacked_Minecraft.Windows.exe.i64` from the McChinaDev 9.5
directory. MSVC RTTI identifies the primary vtables; virtual slots, call
sites and stack cleanup were then checked on the two EXEs. The addresses
below are RVAs. The desktop entries refer to the function bodies after
following the linker jump thunks. The runtime keeps ClickGUI optional:
if a required binding fails validation, native chat and the unload shortcut
are still available.

| Method | UWP 1.16.40.02 | McChinaDev 1.16.12.2 |
|---|---:|---:|
| `ScreenView::setupAndRender` | `0x00690940` | `0x00C5CFC0` |
| `ClientInstance::update` (slot `0x11`) | `0x001120B0` | `0x00406010` |
| Measure text (context slot `0x1`) | `0x009C61F0` | `0x012F9730` |
| Draw text (context slot `0x4`) | `0x009C6240` | `0x012F74A0` |
| Flush text (context slot `0x6`) | `0x009C6360` | `0x012F9300` |
| Fill rectangle (context slot `0xD`) | `0x009C8320` | `0x012F82A0` |
| `ClientInstance` mouse grab state | `0x001188E0` | `0x004073A0` |
| `ClientInstance` grab / release | `0x0011E160` / `0x0011E180` | `0x00408E30` / `0x004104F0` |
| `MouseDevice::feed` | `0x0167FD00` | `0x03D98A60` |

### Desktop HUD and viewport

- Desktop `UIScene` (`0x0502D4D0`) slots `0x1B` and `0x1D` construct a
  `MinecraftUIRenderContext` on the stack with `0x012F4F80`, then reach
  `ScreenView::setupAndRender`. The first path calls through `0x00C5C3D0`.
  `setupAndRender` takes `ScreenView` in ECX and one context reference on
  the stack (`ret 4`). `ClientInstance::update` also takes one frame
  argument on the stack (`ret 4`).
- The context constructor installs vtable `0x05096F40` and stores the
  client at `+0x4`, the render `ScreenContext` at `+0x8`, and the `UIScene`
  at `+0x94` (UWP uses `+0x70` for the scene). Both desktop callers load
  `ScreenView` from `UIScene + 0x18`. The view loads its controller at
  `+0x38`; the HUD's primary `HudScreenController` vtable is `0x04FC6124`.
- The four UI methods clean `0x10`, `0x1C`, `0x4` and `0xC` stack bytes,
  respectively. Text drawing calls `FontHandle::getFont` (`0x005BC5B0`)
  with `context + 0x50`. The width helper dispatches through font slot
  `0x8`; the corresponding UWP helper uses font slot `0x6`. Desktop text
  queuing copies the string with the game's constructor (`0x0033DDC0`).
- The `_updateScreenSizeVariables` path writes the raw size at
  `GuiData + 0xC` and the scaled size at `+0x1C` through `0x005CD440`.
  Both pairs are floats. `SceneStack` (`0x0502A028`) slot `0x9`
  (`0x00C0CE80`) returns the last scene from its eight-byte entries
  or null when empty.
- `ClientInstance` slot `0xD4` (`0x00408680`) checks its stack at `+0x480`
  first. When that stack is empty, it uses the main stack at `+0x15C`
  relative to the `MinecraftGame` interface. ClickGUI follows that order
  and opens only when the top scene is the matching local HUD.
- Compass reads the current yaw at `Actor + 0xDC`. The `LocalPlayer`
  vtable at slot `0x13` leads to `0x0222EDC0`, which stores the second
  rotation component at this offset and the first at `+0xD8`.

### Desktop input

The `ClientInstance` mouse methods use slots `0x90`, `0x111` and `0x112`.
They dispatch into the verified `MinecraftGame` interface in
`ClientInstance + 0x64` and read or update its capture byte at `+0x168`
relative to the interface. The client update uses these methods to release
the mouse and to return it to the same active HUD. The window's button path
reaches the primary `MouseDevice` (RVA `0x0613FAC8`) through `0x03D989D0`;
raw movement reaches it through `0x03D98A00`. The shared feed takes
`MouseDevice` in ECX and seven stack arguments (`ret 0x1C`).

ClickGUI detours the registered Win32 window procedure at `0x01541280`
(`__stdcall`, `ret 0x10`) before it calls the `MainWindow` message handler
at `0x0153F9C0`. For normal key-down/up, that handler calls slots `1` and `2` of the
keyboard handler at `MainWindow + 0x40`, passing `wParam`. A separate
queue helper at `0x01541620` takes `key` and `pressed` on the stack
(`__cdecl`), whereas the UWP feed at `0x00C3E4C0` passes them in CL and EDX
(`__fastcall`). The desktop helper is reached by the app-command path.
ClickGUI receives normal window key, button and wheel messages directly.
It maps client pixels to the scaled HUD viewport, uses the desktop cursor
for hover and drag, and leaves other windows and native menus alone.

### In-game check

In a locally hosted world, press **Insert** during play. Expand **HUD** with
the right mouse button and enable **Coordinates**. Drag the Visual header,
then close with **Esc** and check that gameplay input and look resume.
Try **Insert** again, enable **Compass**, and turn while watching the
heading. Finally unload with **Ctrl+L** while ClickGUI is open; check that
the mouse returns to the game and the DLL can be loaded again. The log
records the verified HUD, the first drawn menu frame and mouse transitions.

## Local visual modules

`Horion/McChinaDev/NativeLocalView.cpp` uses the desktop-specific render
bindings with the same lightmap, tint and zoom calculations as the UWP port.
The client must still own the integrated `ServerInstance` and `LocalPlayer`.
Client slot `0xA2` (`0x00407130`) follows `ClientInstance + 0x68` to the
verified `Minecraft` (`0x0529DDDC`); `0x03009520` gets the level through the
handle at `+0x6C`. The camera paths also match the embedded
`LevelRendererPlayer` (`0x05091434`) at `LevelRenderer + 0x230` and its
back-pointer at `+0x14F0` to the same `ClientInstance`.

| Binding | Desktop evidence and ABI |
|---|---|
| Base and Nether light-data builders | Slot `0x4`, `0x012BE870` (base, Overworld and End) and `0x035B6100` (Nether). ECX is the builder, with an output `unique_ptr`, client and frame argument on the stack (`ret 0xC`). The returned temporary `BaseLightData` (`0x04F7BBE8`) holds gamma at `+0x14` and skylight at `+0x18`. Both participate in the native refresh comparison (`0x012BE070`). |
| Night skylight | The base builder reads `Dimension*` from `+0x4` at `0x012BE92E` and stores the returned skylight at `0x012BE940`. The cap only applies to the local Overworld's builder. |
| Overworld camera fog | `LevelRendererPlayer::setupFog` calls `LevelRendererCamera::setupFog` (`0x0127CDD0`, ECX and two stack arguments) at `0x01296FCD`. The camera dispatches slot `0x27` of `Dimension*` at renderer `+0x978`, with return RVA `0x0127D7B4`. `OverworldDimension` (`0x05330838`) uses `0x0396B9D0` with three stack arguments (`ret 0xC`); its owning level is at `+0x24`. The tint is scoped to that camera call and matching dimension. |
| World FOV | `LevelRendererPlayer` in ECX, interpolation float and options flag on the stack at `0x0128D740` (`ret 8`). FOV is returned in **ST0**. Only the world call (`0x003665D8`) is adjusted before the radians conversion. The hand call (`0x00A84805`) continues through the vanilla result. |

FullBright, sky and zoom are opt-in and update from ClickGUI or TabGui.
NightMode and RainbowSky share one selection. The changes affect transient
renderer values; the next native sample after disable or unload is vanilla.
The log reports which bindings were installed and the first time each effect
was applied.

### In-game check

In a local Overworld, compare a dark area with FullBright on and off. Try
NightMode and RainbowSky separately in daylight; then disable them and
check that the sky and lighting return. Hold and release **C**, and compare
fixed Zoom with different magnifications and **Smooth** settings. Verify
that the held item keeps its normal projection. Unload with effects on and
check that the camera, tint and lighting return to vanilla.

## AutoBuilder and AutoCords

`Horion/McChinaDev/NativeConstruction.cpp` binds the desktop game to the
desktop copy of the planner in `Horion/Common/Construction.cpp`. The UWP and desktop x86
IDA databases identify the equivalent paths. The desktop bindings below
were checked on the patched EXE with `tests/verify_mcchinadev_profile.py`.
The selection and item paths have different desktop layouts and call sites.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Game tick and local scope | `LocalPlayer` slot `0x28` leads to `0x00FA2910` (ECX, no stack arguments). Its constructor stores the client at `+0x25D8`. The tick checks the client's own local player after the original call. The level getter must return `Level` (`0x05275DE0`) or `MultiPlayerLevel` (`0x0504F660`), with the integrated `ServerInstance` present. |
| Dimension ownership | `Actor::getRegion` (`0x02218D70`) loads `Actor + 0x2D8`. The `BlockSource` (`0x0526E054`) dimension load at `0x02CBF981` reads `+0x18`. The dimension holds its level at `+0x24` and its ID at `+0x8C` (`0x02D39180`). |
| Solid hit | `InGamePlayScreen::_pick` calls `0x02D7E8F0` for `Level + 0xBA0` and assigns the solid hit via `0x00A80530` (`ret 4`). The copy loads kind at `+0x18` (block is `0`, miss is `3`), face byte at `+0x1C`, and integer `BlockPos` at `+0x20`. |
| Origin block type | `BlockSource` slot `0x2` uses `0x02CBF190` (ECX and `BlockPos&`, `ret 4`). `Block` vtable `0x052306B0`, slot `0x1` at `0x02AB8A70`, dereferences the legacy holder at `+0x8`. Command and structure blocks have legacy vtables `0x0523D158` and `0x05260F74`. |
| HUD command model | The HUD constructor calls `0x0067E820` at `0x00757321`, passing its shared screen model. The base stores the model pointer at `HudScreenController + 0x600`. `ClientInstanceScreenModel::executeCommand` (`0x00AC8BC0`) takes the model in ECX and a native string reference on the stack (`ret 4`); the native chat handler calls the same entry at `0x00672958`. It reads its client at `+0x10` and returns status in AL (`0` on normal submission, `4` when commands are disabled). |
| Held block and wooden axe | `Player::getSelectedItem` (`0x026DE9B0`) reads inventory at `+0x1080` and jumps to `0x026EE020`, where slot `0x5` looks up the selected index in the container. `ItemStack` vtable `0x0520D928`; the native empty check `0x028C3430` and item holder at `+0x8` guard the read. Item ID is at `+0x5A`; registration at `0x02903175` pairs `wooden_axe` with `0x10F`. `BlockItem` uses the holder at `+0x124`; `BlockLegacy` constructs its separate name and namespace strings at `+0x20` and `+0x38` at `0x02ABBEC7`. |
| Pose restore | `LocalPlayer` slot `0xD` (`0x00FA6080`) passes the `Vec3&` to `0x0222EAA0` and invokes the local position notification. Slot `0x13` (`0x0222EDC0`) takes the saved pitch and yaw pair. Both setters receive `this` in ECX and clean one stack argument. |
| 3D selection pass | The play-screen caller at `0x00A85505` passes the native solid `BlockPos` into `0x01296450` (renderer in ECX, four stack arguments, `ret 0x10`). That pass can use the outline drawing path at `0x01288A50`. The render context's `ScreenContext*` is at `+0x1C`; its tessellator and color holder are at `+0x68` and `+0x1C`. `LevelRendererPlayer` holds the camera position at `+0x5D4` and outline material at `+0x14B0`. |
| 3D box drawing | `0x01298070` tessellates an AABB (`__cdecl`, two arguments); `0x012B3160` flushes the screen, tessellator and material (`__cdecl`, three arguments). The caller adjusts the tessellator translation with `0x01301150` and the screen color with `0x015D43D0` (both `ret 4`). The native begin path at `0x012FFAA0` checks the busy bytes at `+0x139` and `+0x16C`. Horion restores the previous translation and color after drawing. |

Right-button presses are captured from the foreground game window over the
active local HUD. The client tick checks the same player, level, integrated
server and dimension before using the click. AutoBuilder gets the live HUD
model for each batch and records the commands accepted for submission. The
game still controls permissions and final execution. A world or dimension
change clears clicks, queued commands, history and the last export.
The single **Import schematic** action shows `IFileOpenDialog` with the game
window as owner and waits for the file selection. A worker runs the picker and
conversion; client update accepts the result only in the captured world,
enables AutoBuilder, and closes ClickGUI to start placing.
Ctrl+L cancels an open native dialog and drains the worker.
The build uses the desktop available-chunk method `0x02CD3420` (source in ECX,
reference output and column on the stack, `ret 8`) from the shared authoritative
player tick (`0x020EF9A0`). It matches the integrated ServerLevel, actor ID and
dimension. The command-area factory call at `0x01F314F2` reaches `0x02D38E50`,
which reads the main chunk source at `Dimension + 0xA4`. The native state
check at `0x02CD347E` reads `LevelChunk + 0x4C` through `0x02CE56B0`. The probe
requires state nine or higher and releases each returned reference on the
server thread. For a distant build, the DLL records the exact temporary ticking
area name against that save before sending the add command. Ctrl+L attempts
removal on client update. A pending removal survives a closed world and is
retried in its original save and dimension.
AutoCords uses synchronous Win32 `CF_UNICODETEXT` clipboard export; `.bh copy`
retries when the clipboard is busy. Both construction detours use `HookLifetime`
for **Ctrl+L** cleanup. The log records the installed features and the first
verified local tick and click.

### In-game check

In a disposable local world with commands enabled:

1. Open **World → AutoBuilder**. Change **Block length** and **Repeat**,
   close with **Insert**, and right-click a face with a block selected in
   the hotbar. Compare the preview with the completed line. Try **Undo**
   and **Redo**, then two corners in **Sticky** mode. Test a solid cube and
   hollow sphere in **Shapes**. Set an explicit origin outside loaded terrain,
   leave AutoBuilder disabled, and import a small classic gzip `.schematic`
   through the system picker. Confirm file selection enables AutoBuilder and
   starts the build automatically.
2. Enable **AutoCords**. Use a command block and one target for a **SetBlock**
   export; use a structure block and two corners with **Struct SAVE**.
   Paste the outputs to compare the relative coordinates. Test **Axe tool
   mode**, **TP back**, and `.bh copy`.
3. Change dimension with a selection or queue active and check that it is
   cleared. Return to check for the removed area in `/tickingarea list`. Press
   **Ctrl+L** with ClickGUI open and load the DLL again in the same process.
   Check the mouse, selected hotbar slot, native chat, and saved keybinds.

## ModManager

`Horion/McChinaDev/NativeModManager.cpp` binds the McChinaDev profile.
Stock sites expose switches in **World → ModManager**; the supported `!Mods`
groups already present in the EXE are read-only. The supplied **EPPL
additional perfomance patch** uses file offsets `0x0117390F`, `0x01173AB6`,
`0x01173AD3`, `0x01173AE1`, and `0x01173B0B` (add `0xA00` for `.text` RVAs).
All five edits belong to `MovingBlockActorRenderer`. The previous candidate
required a piston actor at the moving-block site and so fell through to vanilla.

| Group | Desktop RVA evidence |
|---|---|
| EPPL piston limit | The boolean count and plan checks at `0x02A9B6DC` / `0x02A9B96E` read the limit from EAX; both frames take `BlockSource&` at `[EBP+8]`. The local path uses the native success result or the unblocked planner continuation. |
| EPPL optimization | Renderer slot 2 of `MovingBlockActorRenderer` (`0x05086A90`) resolves to `0x011741B0`. The call at `0x0117430F` reaches `0x02A96E20` with a `MovingBlockActor*` in ECX, `BlockSource*` saved at `[EBP-0x68]` and the result address in EAX at `[EBP-0x30]`. The local variant supplies the native zero-offset result and consumes three stack arguments (`ret 0xC`). Both draw passes and all other callers of the helper remain native. |
| Brison infinite water | `LiquidBlockDynamic` vtable `0x0524F528` slot 1 (`0x02B97D70`) reaches `0x02B97110`, which calls `0x02B97AE0` for the four horizontal directions. Its eligibility test at `0x02B97AFA` reaches `0x02B96870`. At `0x02B97C13`, with the integrated server region in EBX and the dynamic liquid block at `[EBP-4]`, the detour selects depth zero via `[EBP+0x10]`. The native state selector (`0x012843A0`), placement (`0x02CC30F0`) and tick scheduler (`0x02CB8A90`) still run. |
| Structure limits | The three editor calls (`0x0354D4CE`, `0x03552DAA`, `0x0355795E`) pass positions/settings embedded in `StructureEditorScreenController`. On the verified active local editor, `0x02F090AB` bypasses the horizontal 64-block clamp and hands the size to the native setter at `0x02F09112`. The normal vertical limit and positive sizes are preserved. |
| Nether height | The push at `0x0396AB90` supplies the height to native constructor `0x02D31350`; the outer `[EBP+8]` level is the constructor's first argument, stored in `Dimension + 0x24`. |
| `/fill` | `FillCommand` slot 1 leads to `0x01FC74C0`: origin at `[EBP+8]`, sorted corners at `[EBP-0x48]` / `[EBP-0x3C]`, volume in EAX. The limit at `0x01FC761F` continues at `0x01FC7745` for a validated local fill. |
| `/tickingarea` | The detour at `0x030020E8` precedes the empty-list branch and both stock caps. The dimension and name are at `[EBP+8]` and `[EBP+0xC]`; the native success path at `0x0300212F` expects the dimension in ECX. |
| Max players | SetMaxPlayersCommand slot 1 reaches `0x020025F0` via a thunk. Its call at `0x0200269C` reaches `0x01E278D0`. The check at `0x01E278F0` loads the cap from `0x0515DC9C`. The detour requires this caller, the verified handler table, and the integrated origin level. The game's normal store at `0x01E2790C` remains in use. |
| Unlimited sponges | Native BFS holds `BlockSource&` in ESI (`0x02C3765A`, `[EBP+8]`). It limits expansion at `0x02C3778F`, `0x02C37870`, `0x02C3793B` and consumption at `0x02C379E6`. Only the matching host `Dimension + 0x24` can bypass those checks. |

Player, server, and virtual command origin slot 5 resolves respectively to
`0x01F36210`, `0x01F36280`, and `0x01F362A0`; their reads verify the same
`+0x20`, `+0x18`, and delegated `+0x24` ownership as the UWP variant.
The game still enforces the `/setmaxplayers` lower bound and command permissions.
End gateway and village size have no verified desktop binding in this build.
The stock, EPPL-only and full `!Mods` variants are checked offline. For a
gameplay check, compare slime blocks moved by a piston with the optimization
off and on in the stock EXE. Check that isolated water creates new sources with
Brison on in the integrated world.

## Windows 7 and the toolset

The McChinaDev Release DLL is PE32/x86 with subsystem version 6.0 (MSVC
v143 14.39.33519). It has no WinRT imports. The native file picker uses
[`IFileOpenDialog`](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-ifileopendialog),
available since Windows Vista. Its MSVC dependencies are the x86 `MSVCP140.dll`,
`MSVCP140_2.dll`, `VCRUNTIME140.dll`, and the Universal CRT API sets. Windows 7
SP1 with the [Universal CRT update](https://learn.microsoft.com/en-us/cpp/windows/universal-crt-deployment)
and an x86 VC++ runtime compatible with the build is a candidate; the current
DLL loaded and released in an x86 test process on the build machine. The DLL
and exact executable/dependency set have not been load-tested on Windows 7.
[VS 2022 can target Windows 7 desktop](https://learn.microsoft.com/en-us/visualstudio/releases/2022/compatibility),
while the [latest 2026 VC++ redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)
targets Windows 10 and later.

[LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw) with its `msvcrt` flavor and
static C++ support can reduce the DLL's deployment dependencies. The default
UCRT flavor would still require UCRT on Windows 7. The host EXE itself imports
MSVC and UCRT, and this port uses MSVC x86 calling conventions and inline
assembly at the native boundary. Keep the verified MSVC builds; a different
toolchain would need its own x86 hook, exception ABI, and load verification.

## Build Reach

`Horion/McChinaDev/NativeBuildReach.cpp` uses the range and ray calculations
shared with UWP 1.16.40.02. The two x86 IDA databases identify the equivalent
stages; the addresses, stack layout and callers below are verified on the
patched desktop EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Normal pick frame | `InGamePlayScreen` (`0x0501B06C`) render preparation (slot `0x67`, `0x00A856C0`) calls `_pick` (`0x00A81DA0`) at `0x00A85DD1`. ECX is the screen and the stack holds the interpolation float (`ret 4`). The screen owns `ClientInstance*` at `+0x128`. The frame stores its Level and ray actor at `[EBP-0x18C]` and `[EBP-0x188]`. |
| Block ray calls | The solid and liquid-inclusive calls to `BlockSource::clip` (`0x02CB9D40`, `ret 0x24`) return to `0x00A82183` and `0x00A8225B`. The separate ground fallback ray at `0x00A82FEE` follows the original path. Each result is `0x5C` bytes. The two `Level` buffers start at `+0xBA0` and `+0xBFC`. In the liquid result, the liquid flag, face and block position are at `+0x3C`, `+0x3D` and `+0x40`. |
| Final local cursor | At `0x00A8309D`, the game has finished its vanilla entity selection. Horion can re-run a missed block ray with a longer endpoint using the same region and options. When it fills a solid miss, it raises the frame range at `[EBP-0x1AC]`. Vanilla compares actor-to-block distance with the squared range at `0x00A83153` and retains its follow-up direction check. An existing vanilla block or entity hit keeps its original result and range. |
| Host identity | The integrated `ServerInstance` owns `Minecraft*` at `+0x54`; the native call at `0x020DB583` follows that object to its `ServerLevel` (`0x0515BB3C`). The actor's 64-bit unique ID at `+0xC8` is read by `0x02219D90`. Authority is scoped to the same server level, actor ID and dimension using a recent local pick frame. |
| Block action compare | `ItemUseInventoryTransaction` (`0x051F18B4`) slot `0x3` leads to `0x0280A810` (`ret 8`). At `0x0280A944`, EBX holds the `ServerPlayer` (`0x0515C4DC`), EDI holds the transaction and XMM0 contains linear actor-to-block distance. The native allowance at `[EBP-0xB8]` is `7.0` or `12.0` plus `0.5`. The adapter can raise this allowance for use-on-block (`+0x34` kind `0`) and destroy (`kind 2`) at the transaction's `BlockPos` (`+0x38`). The entity interaction class has a separate vtable and validator. |

Build Reach leaves the original game-mode, item and world checks in place.
The two instruction-level detours preserve the native stack, flags and
FP/SIMD registers; Ctrl+L waits for in-flight callbacks before freeing their
trampolines. The log distinguishes the first extended cursor, placement/use
and break distance checks. A block still needs to be in loaded terrain.

### Build Reach in-game check

In a disposable local world, put a block face about 20 blocks away in loaded
terrain. Enable **Player → Build Reach** with **Local reach** set to 30, or
use `.bh reach 30`. Aim, place an adjacent block and break it past the vanilla
limit. Compare an entity near the crosshair with reach on and off, and test
`.bh reach off` and **Ctrl+L** to restore the stock block range.

## World placement and mining helpers

`Horion/McChinaDev/NativeWorldTools.cpp` uses the existing local-player tick
and the desktop copies of terrain planning and sweep logic in `Horion/Common/WorldTools.cpp`.
The UWP and desktop x86 IDA databases were compared, and the desktop methods,
virtual slots and calling conventions below were checked on the patched EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| GameMode ownership | `Player + 0x1770` is written at `0x026E79BC`. `GameMode` constructor `0x027BFD00` stores its owning `Player*` at `+0x8`. The adapter checks both directions and accepts `GameMode` (`0x051F1854`) or `SurvivalMode` (`0x051F1BD8`) on the verified `LocalPlayer`. |
| Native placement | Slot `0x6` calls `0x027C5CC0` or the `SurvivalMode` wrapper `0x027C8C10` (ECX, `BlockPos&`, face, `ret 8`). The wrapper keeps its trial-mode check. The AABB lower Y is at `Actor + 0x3CC`, stored at `0x022076F4`. The motion setter is slot `0x26`, `0x0221F9A0` (`ret 4`), with a three-float vector at `+0x404`. |
| Loaded terrain | `BlockSource::getBlock` tests the native height at `+0x1C` and calls the loaded chunk lookup (`0x02CBF410`, `ret 4`) at `0x02CBF1BB`. The chunk coordinates come from `BlockPos` via `0x02D2DCC0`. `BlockLegacy` slot `0x6E` (`0x02ABE4C0` in the base and Air tables) tests replaceability with a `BlockSource&` and position on the stack (`ret 8`). |
| Block filters | The legacy block's material is at `+0xA0`. The motion-blocking flag (`Material + 0x10`) is read by `0x02F4D650`; the liquid flag (`+0x8`) by `0x02F4D7C0`, used by the vanilla liquid ray. `0x02AC0510` reads hardness at `BlockLegacy + 0xC0`. Air and bedrock have vtables `0x0522CF34` and `0x0522F354`. |
| Hotbar selection | `button.slot1` registers callback table `0x0503AA40`. Its invoke slot reaches `0x00D1E3F0`, which calls the selector `0x003EA120` (`__cdecl`, client and one-based slot). That method checks the client, converts to zero-based and calls `0x026EE2E0` to select in `PlayerInventory`. The selected slot is at `+0x8`, the backing `Inventory` at `+0xA4`. `Inventory` slot `0x5` (`0x027CC490`, `ret 4`) reads slots 0–8. |
| Creative mining start | Slot `0x1` calls `0x027C7960` or the `SurvivalMode` wrapper `0x027C8D80` (`BlockPos&`, face, `bool&`, `ret 0xC`). The native path calls the player's Creative virtual slot `0xD5` (`0x026E03F0`) and sets the out-boolean at `0x027C7A6A` after a successful Creative action. |
| Continuous mining | Both modes use `0x027C6200` at slot `0x3`. At `0x027C6597`, EDI is `GameMode` and XMM0 contains the computed mining delta. The bridge scales that positive delta; vanilla adds it to `GameMode + 0x1C` and uses its normal progress threshold and block action. |

Scaffold and Tower act on the active local HUD. The pillar waits for
the target block state to change before setting vertical motion. Nuker
requires Creative, checks at most 96 cells and attempts at most four breaks
per player tick. Manual sweeps use a successful native start action as the
origin; automatic sweeps keep the player's supporting column intact. The
port uses native placement, hotbar selection and mining calls. The four
modules start disabled and each optional binding is checked independently.

### World helpers in-game check

In a disposable local world, test a held block at an edge with **Scaffold**
and use **Spoof** with a tool held and a block in another hotbar slot. Switch
to **Tower**, hold **Space**, and check that the player rises only after a
block is placed. Test **Nuker** and **Veinminer** on mixed blocks in
Creative, then try **Auto destroy** separately. In Survival compare the same
block/tool combination with **InstaBreak** off and on. Open ClickGUI and unload
with **Ctrl+L**; native gameplay and cursor capture should resume.

## Local simulation time and daylight

`Horion/McChinaDev/NativeTime.cpp` implements Timer and TimeChanger
independently. Both x86 IDA databases show the corresponding simulation and
daylight paths. The desktop RVAs and x86 frame layout were verified directly
on the patched EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Client timer owner | `MinecraftGame::update` (`0x004BF150`) receives the `+0x8` subobject (`0x04F800FC`, slot `0xB`) as shown by the main window call at `0x0153F1DB`. EDI holds this subobject. The primary client lookup at `0x004BFC53` takes the `+0x18` interface and returns the native `ClientInstance*`. Simulation and auxiliary timers are at `+0x238` and `+0x23C` relative to EDI. Their calls return to `0x004BFC99` and `0x004BFCB2`. |
| Integrated server timer | The server update at `0x020DBDC0` holds `ServerInstance` in ESI. The timer calls load `+0x60` and `+0x64`, returning to `0x020DBE92` and `0x020DBEA2`. Both simulation timer pointers match the `Timer*` stored by the `Minecraft` constructor at `+0x70`. Client initialization forwards `MinecraftGame + 0x240`; server initialization forwards `ServerInstance + 0x60`. |
| Tick input and cap | `Timer::advanceTime` (`0x021BD840`, `ret 4`) stores the caller's ESI at `[EBP-0x18]`. At `0x021BD9E5`, ESI is the timer, EDI is restored, and XMM1 contains the elapsed contribution multiplied by the native rate at `Timer + 0x0`. The bridge changes this contribution before the fractional remainder is added. Native pause, step and catch-up paths remain in place, including the cap of ten ticks per advance. |
| Daylight query | `OverworldDimension` slot `0x35` calls `0x02D3A180` with an integer time and interpolation float on the stack (`ret 8`), returning the daylight fraction in ST0. The adapter returns the configured fraction for the local client's verified Overworld only. The dimension's owning level at `+0x24` must match the active client level and be distinct from the integrated `ServerLevel`. |

The client simulation frame checks the current primary client, integrated
server and both timer identities. That frame grants a short-lived scope for
the corresponding server timer. The server callback rechecks the live server
level and timer. Auxiliary clocks keep their native rate. TimeChanger updates
its scope from the client update and has no saved or server-side effect.
Both detours are retired through `HookLifetime` on **Ctrl+L**.

### Time modules in-game check

In a local world, test **Misc → Timer** at 5 and 40 TPS. Compare the
speed of a redstone clock and player movement, then disable the module and
confirm the stock rate. In the Overworld, switch **Visual → TimeChanger**
on and move its **modifier** slider while watching the sky. Compare the
server's `/time query daytime` values with the displayed time. Change
dimension and try **Ctrl+L** with the modules active.

## Camera heading and roll

`Horion/McChinaDev/NativeCamera.cpp` ports Freelook and NoHurtcam through
the desktop local-input path. The two x86 IDA databases identify the shared
Euler convention; the desktop signatures and x86 ABI were checked on the
patched EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Active gameplay camera | `ClientInstance` slot `0xB1` (`0x004062D0`) gets the camera manager at `+0xA8`. The input frame calls `0x003651C0` at `0x0045302B`; its normal camera is embedded at `CameraManager + 0x218`. The adapter requires this camera and its native heading-sync byte at `Camera + 0xE9`. |
| Camera-to-player sync | The input frame calls the native camera update at `0x0045306E`, then calls `LocalPlayer::_updateFromCamera` (`0x00FA73C0`, `ret 4`) at `0x0045307F`. After the native event dispatch, `0x00FA7441` holds `LocalPlayer*` in ESI and `Camera*` in EDI. Freelook skips the body and head heading writeback by returning through the original epilogue at `0x00FA7488`. The bridge preserves the game stack, flags and FP/SIMD registers. |
| Orientation | `0x0035EF60` decodes the quaternion at `Camera + 0x80` into pitch, yaw and roll. `0x003612C0` stores the native quaternion (`ret 4`). `0x0035F7C0` converts the camera angles to actor degrees using the front-facing byte at `+0xE8` and pitch/yaw biases at `+0xEC` and `+0xF0`. Reattachment inverts that conversion using the current player's heading. |
| Live look controller | Camera composition at `0x003664A2` looks up the `HashedString` key at `CameraManager + 0x1D0` in the map at `+0xC` using `0x00364D20` (`ret 8`). It uses the node's controller at `+0x28`, or the manager's fallback controller at `+0x50` when the result equals the sentinel at `+0x10`. `0x00362390` verifies the behavior list at controller `+0x110` through `+0x114`. |
| Persistent heading | `FirstPersonLookBehavior` (`0x04F7143C`) and `OrbitBehavior` (`0x04F71638`) each expose slot `0x6` (`0x00357CB0` and `0x0035A6A0`, both `ret 8`). Their setters take polar angle and azimuth in degrees. The first-person update at `0x003580B9` consumes the pending yaw at `+0x10`. The orbit update at `0x0035AD70` smooths current azimuth and polar angle at `+0x18`/`+0x1C` toward the targets at `+0x24`/`+0x28`, with angular velocities at `+0x34`/`+0x38`. Reattachment seeds the native look behavior as well as the final camera so its alignment survives the next frame. |

Both modules operate on the active HUD in a locally hosted world. NoHurtcam
changes roll only. Freelook restores camera alignment on the client thread
when gameplay loses focus or mouse capture, or when the module is disabled.
On **Ctrl+L**, unloading waits for reattachment before retiring the native hook; a camera
that no longer owns the same world is discarded without writing to it. If
the look controller binding is unavailable, NoHurtcam can still load.

### Camera modules in-game check

In a local world, enable **Visual → Freelook**, close ClickGUI and look to the
side while holding **W**. The player should continue on the original heading.
Repeat in both **F5** third-person views, then confirm the camera reattaches
when you open ClickGUI, switch focus or disable Freelook. Compare a camera roll
effect with **NoHurtcam** off and on. With Freelook active and the view
turned aside, press **Ctrl+L** and check the camera, mouse and reload in the
same process.

## Item SNBT and local inventory

`Horion/McChinaDev/NativeInventory.cpp` uses the shared SNBT codec and inventory
planners with the desktop EXE's item, tag and player methods. The UWP database
provides the reference behavior; the layouts and call conventions below were
checked against the desktop database and patched EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Authority | `ServerPlayer` slot `0x28` (`0x020EF9A0`, no stack arguments) owns the inventory callback. The target matches the integrated `ServerLevel`, the actor's unique ID at `+0xC8`, and the dimension. `Actor + 0x2E0` is its level. The host actor's Creative slot is `0xD5` (`0x026E03F0`); permission slot `0xBE` (`0x026DD1B0`) uses the permissions handler at `+0x980` and returns the command permission byte. |
| Slots and sync | Player inventory at `+0x1080` contains selected slot `+0x8` and `Inventory*` at `+0xA4`. Inventory slots `0x5`, `0xA`, and `0xE` resolve to `0x027CC490`, `0x026B9300`, and `0x027CC380`. Slot setter has stack arguments `(index, ItemStack const&, bool)`, `ret 0xC`. `ServerPlayer` slot `0x146` (`0x020F2850`, `ret 4`) syncs the native inventory with an optional hotbar update. |
| Native tags | `0x01D32870` is a caller-cleanup factory with output pointer and tag type on the stack. Type `10` allocates a `CompoundTag` (`0x0510D1F8`). Virtual slots `2`/`3` (`0x01D2E870`/`0x01D2CA30`, `ret 4`) write/read little-endian bytes through the desktop `StringByteOutput`/`StringByteInput` vtables (`0x0510E39C`/`0x0510E3D8`). Input has cursor `+0x4`, length `+0x8`, data `+0xC`; output has its string pointer at `+0x4`. |
| Stack lifetime and count | The inventory index and scalar destructor prove the `0x90`-byte stack size. Native stack copy/destroy are `0x028B2F10`/`0x028B80D0`. `0x028C4150` saves the compound, and `0x028C3A60` loads it into an initialized stack. The user tag is `+0xC`, damage `+0x14`, and the encoded count object `+0x18`. `0x033887E0` reads the count; `0x03388520` takes a byte reference (`ret 4`) and writes it on a temporary stack. `0x028C1100` and `0x028C35E0` supply the native size limit and compatibility check. |
| Equipment | ServerPlayer armor setter slot `0x8F` (`0x020F2E20`, `ret 8`) and getter slot `0x90` (`0x02214BD0`) use `Actor + 0x4E8`. `ArmorItem` has slot and defense at `+0x1A8` and `+0x1AC`. Offhand setter slot `0x98` (`0x020F38B0`, `ret 4`) pairs with `0x02218650`, which reads slot `1` of the hand container at `+0x4EC`. The totem registration writes the item holder at `0x067FC684`. |
| Mob SNBT | The native pick builds entity hits at `0x00A82DDA` and `0x00A82F0B`. `0x0300FD00` stores the actor at hit `+0x38`. The reader runs after picking, checks the actor's level, uses slot `0x9F` to identify a mob, and invokes the verified `Actor::save` slot `0x9B` (`0x0222AD10`, `ret 4`). |

The explicit item requests get priority over the automatic inventory modules.
All writes and equipment changes require the matching local Creative operator.
AutoCords gives one block through the same native setter and selects a hotbar
slot through the regular client hotbar action after the item reaches the client.
SNBT exports use Unicode desktop clipboard text. Signed byte literals and
their legacy unsigned forms (`-1b` and `255b`, for example) import as the same
native byte. **Ctrl+L** cancels queued
inventory jobs; `HookLifetime` keeps active callbacks and trampolines alive
until they retire.

### Inventory modules in-game check

1. In a disposable local world, use `.nbt save` on a renamed item; paste it
   into an editor and try `.nbt give` from the clipboard. Compare `.nbt read`
   with **NbtReadFix** on and off. Use `.nbt load 0` to try explicit replacement.
   Import fireworks containing `Flight:255b` and compare them with `Flight:-1b`.
2. Turn on **Nbt** and right-click a pig. Check the exported SNBT and `.bh copy`.
3. In local Creative, enable **AutoCords → Give block item**. Generate a
   command and a structure template. With a held item and a free hotbar slot,
   verify that the new block is selected and the held item remains in its slot.
   Place it and open the block to see its configuration. Try a full hotbar
   with one free backpack slot as well.
4. Try **AutoArmor**, **AutoTotem** and **StackableItem** with ordinary items and
   customized gear or stacks. Switch to Survival or remove operator permission
   and confirm the inventory stops changing. Test **Ctrl+L** and reload.

## Chest interaction and swing animation

`Horion/McChinaDev/NativeWorldTools.cpp` shares the verified local player and
terrain path for ChestAura. `ChestBlock` has vtable `0x0523B704`, stored at
`0x02B2821E`. An empty hand, loaded chest hit, range and the local player's
Creative/operator checks are required before forwarding the hit to native
`GameMode::buildBlock` (slot `0x6`, ECX with position and face on the stack).
The same target stays latched until the player looks away.

NoSwing detours `Mob::getAttackAnim` (`0x02688A00`, slot `0x120` on Mob and
LocalPlayer). Native interpolation returns through ST0 and consumes the
partial-tick float with `ret 4`. Only the local actor during active gameplay
gets a zero swing interpolation.

In a local Creative world, look at a chest with the hand empty, close it, then
look away and back. Try outside the configured range and while holding a block.
Toggle NoSwing while swinging and compare the local hand animation.

## Local movement

`Horion/McChinaDev/NativeMovement.cpp` feeds the shared x86 movement and route
logic from the desktop client's local player tick. The UWP IDA database and
port define the reference behavior; the desktop routine, slot and object
layouts below were checked against the patched EXE.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Motion and state | `Actor::setMotion` (`0x0221F9A0`, local slot `0x26`, `ret 4`) writes the vector at `Actor + 0x404`. Ground slot `0xEF` (`0x02230840`) reads `+0x15C`. Water and lava use slots `0x41` and `0x45` (`0x0221DEF0` and `0x0221DB90`). Alive and sleeping use local slots `0x5F` and `0x5A`. |
| AutoSneak and AutoSprint | Local setters `0x00FA60B0`/`0x00FA6140` (slots `0x5C`/`0x109`, `ret 4`) compare state through `0x0221EF30`/`0x0268E1E0` before applying their native input actions. Client update releases input owned by the modules when gameplay closes, and before Ctrl+L retires the hooks. |
| Native jump | Local slot `0x156` (`0x00FA1960`) dispatches to `0x026D5390`, which reaches the common jump at `0x0267F360`. The jump reads power through `DirectMobMovementProxy` slot `0x82` (`0x026899E0`), forwarding to Mob slot `0x111` (`0x026899F0`, ST0) before the vertical motion store. HighJump checks the local actor or the matching integrated server actor. |
| Ladders and item use | Mob slot `0x151` (`0x026834B0`) obtains the StateVector at `Actor + 0x3EC` through `0x02219800` and writes vertical motion at StateVector `+0x1C`. FastLadder keeps the native return and changes the vertical speed for the scoped actor. NoSlowDown uses `Player` slot `0x121` (`0x026DDE20`), which reads the item-use timer at `+0x1550`. |
| Native inventory movement | InventoryMove checks the active scene's controller. The native stores at `0x006B5B8C` and `0x0350E017` identify the crafting and chest controllers (`0x04FB2DBC`, `0x052F7E28`). The Alt chord is accepted only while the foreground game window owns the native screen. |
| Terrain and safe poses | Spider, FollowPath and AntiVoid use the existing loaded-chunk, block and material bindings. Feet Y is at `Actor + 0x3CC`. AntiVoid restores a checked pose through local slot `0xD` (`0x00FA6080`), zeroes motion and resets the fall distance at `+0x158`, as in the native clear at `0x0220355D`. |
| NoFall | Player slot `0xAD` reaches `0x00F9F4F0` on the client and `0x02684550` on the integrated server. Both take the fall distance at `[EBP+8]` and return with `ret 4`. NoFall passes zero for a positive distance on the matched player. |
| Velocity / NoWeb | Mob slot `0x105` is `0x0268E510`, also called by the integrated wrapper `0x020EF830` before its motion notification. The seven stack arguments use `ret 0x1C`; the native impulse changes the motion at `Actor + 0x404`. WebBlock slot `0x6A` (`0x02CA9E10`, `ret 0xC`) receives the actor as its third stack argument and applies the native cobweb slowdown. |
| Step | LocalPlayer and Player move slot `0x14` reach the common desktop `Actor::_move` at `0x02205000`. Both Player movement proxies dispatch slot `0x30` to `0x00FA97F0`, returning the override at `Actor + 0x1B0` when positive or the fallback at `+0x1AC` through ST0. Step applies at the four verified move call sites without changing those fields. |
| Spectator | `Actor::_move` keeps the Player movement proxy in EDI, its actor at `+0x8`, and the displacement at `[EBP-0x100]`. The bridge at `0x0220515C` changes the returned collision flag (47) for the scoped Creative actor when the destination bounds remain in loaded terrain. The native compare selects the movement path; the client thread restores safe footing when exiting inside a block, including before Ctrl+L unload. |
| Spectator block overlay | PlayScreen calls `FullScreenEffectRenderer` (`0x0120EA30`) at `0x00A873A2`. The renderer aligns ESP while keeping the argument frame in EBX; the viewed actor stays at `[EBX+0x10]`. The detour at `0x0120EF04` bypasses the inlined block tint and draw at `0x0120F156` through the stock no-draw exit `0x0120F18A` (`ret 0x10`). Other screen effects run before the detour. |

Movement requires the live client level and integrated `ServerLevel`. The
native jump and ladder hooks also match actor ID and dimension before editing
the authoritative actor. A route checks each loaded step again, and a change
in world, obstacles, or manual movement can cancel it.

### Movement in-game check

The user tested the Movement batch and reported no issues. The live log also
records a completed Ctrl+L unload after that session.

1. **Air and jumps:** try AirStuck, AirSwim, CubeGlide, Fly, Glide and
   Jetpack from a low platform. Compare Bhop, AirJump and HighJump on
   open ground. Toggle them one at a time to see the different physics.
2. **Ground and terrain:** check AutoSneak and AutoSprint, then open ClickGUI
   or switch focus to check that their input releases. Try Speed and
   NoSlowDown, then a ladder, a solid wall, a pool and a disposable void test.
3. **Inventory and route:** use Alt in a crafting or chest screen, then check
   that chat does not accept inventory movement. Queue `.path xz <x> <z>` on a
   short loaded route, close chat, and test cancellation with manual movement.
4. With AutoSneak active, press **Ctrl+L** and reload without restarting the
   game. Check that crouching and the mouse return to normal.

### Final Movement batch in-game check

The user confirmed this batch in game. The live log recorded the full
Movement binding mask `0xFFFFFF` and a successful **Ctrl+L** unload.

1. **Step and Spectator:** compare a full-block ledge with Step on and off.
   In a local Creative world, start Spectator on solid footing and move into
   a nearby loaded wall. In first person, check that the inside-block texture
   is hidden during the flight. Disable the module or press **Ctrl+L** while
   inside it; check that the player returns to clear footing and normal
   collision and rendering resume.
2. **Fall and knockback:** in a disposable local Survival world compare a
   short damaging fall with NoFall off and on. Compare knockback with the
   horizontal and vertical Velocity settings at 1 and at 0.5.
3. **Cobweb:** walk through a cobweb with NoWeb off and on, then disable it
   and confirm normal slowdown resumes.

## Visual overlays and per-save Waypoints

`Horion/McChinaDev/NativeVisual.cpp` uses the desktop game's client level and
renderer, then passes snapshots to the shared x86 HUD renderer. These bindings
only read native state while the local HUD is active; the overlay owns its
copies of names, equipment and positions.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Nearby actors | `PlayScreen::pick` calls `0x02CBD6C0` at `0x00A825E6` with the region in ECX. The desktop arguments are output span, excluded actor, AABB and a flag (`ret 0x10`). The span stores count and data pointer. Bounds are at `Actor + 0x3C8`, as seen at `0x0220D840`; native alive and invisibility checks use slots `0x5F` and `0x35`. |
| Names and equipment | Actor slot `0x39` (`0x02218540`) gets the synchronized name string. `RemotePlayer` has primary vtable `0x05078AF4`. Armor uses the existing slot `0x90`; item labels come from `Item + 0x74`, read by the native stack's name-save method at `0x02898B68`. |
| Terrain | `BlockSource`'s verified loaded-chunk and block queries feed a bounded scan. It reads the block name at `BlockLegacy + 0x20` from the existing construction profile. |
| Camera | The world setup call at `0x00A8580E` reaches `0x01296A80`. It stores the view and perspective matrices at `LevelRendererPlayer + 0x1334/+0x1374` and uses the same relative origin at `+0x5D4` as the native selection renderer. The perspective at `0x0035F8D0` uses the column-major matrix and `w = -z`. The HUD checks the renderer's owning client and current dimension before using these fields. |
| Waypoints | Integrated `ServerLevel` slot `0x1C` (`0x020E4D50`) uses the storage pointer at `+0x21E8`. For `DBStorage` (`0x05294970`), the snapshot slot `0x15` (`0x02F9AD90`) reads the save directory string at `+0x70`, as witnessed at `0x02F9B036`. This string keys the separate Horion waypoint file for the world. |

### Visual and settings in-game check

1. **Entities:** enable ESP with MobEsp, Tracer, NameTags
   and Radar near a named mob. Try AntiBot, then equip armor and enable
   HUD → Show ArmorHUD.
2. **Terrain:** place a chest and an ore block nearby. Check ChestESP and
   Xray with the default camera, Zoom and both third-person views.
3. **Waypoints:** add a named point with `.wp add home`, show it in Waypoints and
   Compass, rejoin the same save and use `.wp list`. Check a second save has its
   own list.
4. **Settings:** change HUD Coordinates and Build Reach, close ClickGUI, press
   **Ctrl+L** and reload the same DLL. Verify the settings before opening
   ClickGUI and confirm that another host has its own settings file.

## Friends, inventory cleanup, food and chest moves

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| NoFriends / MidClick | Both game modes use attack slot `0xE`. SurvivalMode's wrapper `0x027C8BE0` reaches `GameMode::attack` at `0x027C5980` (`thiscall`, `ret 4`, AL). The hook verifies the live local player's GameMode and the target's client level before comparing the name. MidClick reads the existing native pick after it returns, using the verified `RemotePlayer` name slot `0x39`. |
| InventoryCleaner | Player slot `0xD8` (`0x026DB680`, `ret 8`, AL) drops the supplied stack. The integrated branch reaches `0x0278F380` at `0x026DB81D`. The authoritative inventory tick keeps a native stack copy, confirms the slot cleared, then calls the drop path; a rejected drop restores the copy. Cleanup is armed by chat for the current world, not by the saved toggle. |
| FastEat | The food caller at `0x0288EC93` reaches `Player::startUsingItem` at `0x026E98E0` (`thiscall`, `ret 8`). The duration at `[EBP+0xC]` is stored at `Player + 0x1550` by `0x026E9A02`. Client use needs current permission from the matching integrated actor; server use checks that actor directly. The hook changes the 32-tick duration only for recognized food. |
| ChestStealer screen | The top `ChestScreenController` (`0x052F7E28`) uses `ClientInstanceScreenModel` at `+0x600` for ownership. Its manager (`0x0532B63C`) is stored at `+0x88C`. Slot `0x24` (`0x03506420`) checks the native chest interaction state, and slot `0xD` (`0x007DF560`) sets the leave flag at `+0x5B8`. |
| ChestStealer move and bounds | Stack lookup uses screen slot `0x33` (`0x00696920`), manager slot `0x2` (`0x0273F3C0`) and `LevelContainerModel` slot `0xA` (`0x02777380`, bounds checked). The native auto-place callback `0x0068FBC0` calls `0x00696DB0` with `INT_MAX`, collection name and slot (`ret 0xC`). ChestStealer uses the game's `container_items` collection, waits for the source slot to change and leaves the chest open if eligible stacks cannot fit. |

### Player helpers in-game check

1. **Friends:** use `.friend add <name>` in a locally hosted world. With a guest
   on the world, enable NoFriends and compare an attempted hit with the
   module off. With MidClick enabled, middle-click the guest, then check
   `.friend list` and confirm the roster clears after leaving the world.
2. **Backpack:** in a disposable local Creative world as an operator, turn off
   one **Keep** category and run `.inv clean`. Check that the other categories,
   tagged stacks and the hotbar are preserved, and that `.inv stop` cancels
   pending steps. Test **AutoSort** separately.
3. **Food and chests:** compare the use time of a golden apple with FastEat at
   **5 ticks**. Open a chest with ChestStealer on, compare the useful-stack filter,
   then fill the player inventory and confirm the chest stays open. **Ctrl+L**
   should end the helpers while leaving the native screen usable.

## Misc helpers

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Fucker / Teleport | Fucker shares the verified `GameMode` Creative start action at `0x027C7960` and the loaded-terrain probe. The bounded scan filters `BlockLegacy + 0x20`, skips the player's footing and keeps vanilla reach. Teleport checks solid support and two clear loaded cells before sending `/tp @s` through `0x00AC8BC0`. |
| Spammer | The ordinary chat submit call at `0x006729B6` reaches `0x00ACC410` (`thiscall`, AL, `ret 4`). The native sender reads its client at `+0x10`; the adapter uses the live local HUD's verified model and sends only the configured plain text. |
| Freecam / Derp | The survey uses the verified local `setPos` slot `0xD` (`0x00FA6080`), motion slot `0x26` and bounds-derived feet Y at `+0x3CC`. It accepts clear loaded destinations up to 16 blocks from the origin. Client update restores the saved pose, with zero motion and fall distance, when the survey ends or before unload. Derp and the return path update the existing first-person or orbit heading controller. |
| AntiImmobile | Desktop Player slot `0x56` (`0x026E0830`, AL, plain `ret`) checks Mob immobility and calls sleeping slot `0x5A`. The detour checks the exact local player, active HUD, alive state and native sleeping state. |
| NoPaintingCrash | PaintingRenderer primary vtable `0x05080698`, slot `0x2`, leads to `0x010BF640` (`ret 8`). The native call at `0x010BF6F8` gets the painting actor from the first field of render data. Filtering also checks the actor's vtable `0x051D2D80` and the live client level. |
| Vanilla+ | FlyingItemRenderer primary vtable `0x04F90054`, slot `0xF`, leads to `0x00503480` (`ret 0x14`). The elapsed check at `0x00503504` consumes XMM0 and stores it into `[EBP-0x2AC]`, just before the native 0.15-second branch. The scoped bridge restores all native registers after adjusting the saved XMM0 lane, so the original comparison and interpolation still run. |

### Misc in-game check

1. **Blocks:** in a local Creative world, enable one Fucker category and
   compare it with a nearby unselected block. Try Teleport with and without two
   blocks of headroom, and test **Only Hand** with an item selected.
2. **Survey and input:** start Freecam from solid footing, steer with
   W/A/S/D, rise with Space and descend with Shift. Opening ClickGUI, losing
   focus or pressing **Ctrl+L** should return to the starting pose while it
   remains safe. Check Derp and AntiImmobile separately.
3. **Chat and rendering:** enter a short line in Spammer and check that it
   pauses when gameplay loses focus. Compare paintings and pickup animations
   with their toggles enabled and disabled.

## Combat

`Horion/McChinaDev/NativeCombat.cpp` uses the shared x86 aim, ray-box and color
helpers. It takes current targets from the desktop `BlockSource` actor span
and runs native actions in the focused local HUD. The shared `ServerPlayer`
tick confirms the integrated level, local actor ID and dimension. The client
uses that confirmation without reading server actor objects across threads.

| Binding | McChinaDev RVA and ABI evidence |
|---|---|
| Cursor and occlusion | PlayScreen's solid ray at `0x00A8217E` calls `BlockSource::clip` (`0x02CB9D40`, `ret 0x24`). Combat observes the stock ray after native picking and uses the original clip for occlusion. `0x00A82DDA` and `0x00A82F0B` call `HitResult`'s entity constructor (`0x0300FD00`, `ret 0x10`) before copying to the solid hit at `Level + 0xBA0`. The contact is at hit `+0x2C`, and the actor is at `+0x38`. A nearer block keeps its native hit. |
| Actions and Teams | The common `GameMode` attack and SurvivalMode wrapper are shared with NoFriends. LocalPlayer's swing slot `0xCC` reaches `0x00FA6D20` with no stack arguments. The name getter in slot `0x39` is common to LocalPlayer and RemotePlayer. Crystal and right-click use go through the normal block-use slot `0x6`. Criticals uses the verified ground jump and looks up the target by ID on descent. |
| Bow and view | `BowItem` (`0x05200714`) runs the base duration setup at `0x028D2C51` with 72,000 ticks. Player slot `0x121` (`0x026DDE20`) reads remaining use ticks at `+0x1550`. Aiming uses actor rotation slot `0x13` (`0x0222EDC0`, `ret 4`) and the existing first-person/orbit controller setters. The marker uses the native world projection. |
| Crystals and held items | `EnderCrystal` and `EndCrystalItem` have primary vtables `0x0532983C` and `0x0532F12C`. Automatic placement requires the held crystal and an aimed loaded obsidian or bedrock top face. The native item-use rules decide if placement succeeds. AutoWeapon uses the checked hotbar selection callback at `0x003EA120`. |

Combat leaves vanilla hit distance checks in place. Build Reach still handles
only block reach. Losing gameplay focus clears pending jumps and the aim marker;
**Ctrl+L** stops Combat before the shared hooks are retired.

### Combat in-game check

1. **Attacks:** test AutoClicker with **Hold** on and off, including **Right click**
   on an ordinary block. Aim at a nearby mob with TriggerBot. With Killaura,
   put a better sword in another hotbar slot, enable **AutoWeapon** and confirm it
   selects that slot before hitting.
2. **Aim and selection:** test Aimbot in first person and with **F5**.
   Draw a bow with BowAimbot, **Predict** and **Visualize** on. Try Reach on a
   mob beyond the normal cursor, then Hitbox on one just off the crosshair.
   Place a block in front of the mob to check occlusion. Compare distant block
   selection with `.bh reach` on and off.
3. **Jump, crystals and teams:** in local Survival, hit a nearby mob from level
   ground with Criticals and check that the hit follows the jump. Use CrystalAura
   on a crystal and then aim at an obsidian top face with an end crystal held.
   With a local guest whose name has the same color as yours, compare Teams with
   NoFriends. Press **Ctrl+L** during gameplay and reload in the same process.
