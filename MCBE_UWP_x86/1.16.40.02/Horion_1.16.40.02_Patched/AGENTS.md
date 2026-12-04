# BuildHelper: handoff for contributors

## Scope and layout

- This snapshot is not a Git worktree. Review existing files before replacing them; do not use old archives to roll back working changes.
- The active port targets **Minecraft Bedrock UWP 1.16.40.02, Win32/x86**. Its code lives under `Source/Win32/`; the original x64 modules in `Source/Module/Modules/`, `Source/Loader.cpp`, and `Memory/Hooks.cpp` are behavioral references. Do not share x64 offsets or types with the x86 build.
- Keep the x86 tools scoped to the locally hosted world. Inventory writes still require local Creative mode and operator permissions. Use native game calls rather than faking packets.
- `Source/Win32/GameProfile.h` defines the exact x86 profile. Record new RVAs, object fields and ABI evidence in `docs/win32-profile.md`, and extend `tests/verify_x86_profile.py` when adding native bindings. A failed optional binding should not stop unrelated tools.
- Register x86 detours through `HookLifetime::create`. Do not free trampolines while native callbacks can still use them. Keep game-object cleanup on the game thread and asynchronous clipboard work accounted for by `Clipboard::idle()` so Ctrl+L can drain it.

## Build and verify

Run from the project root with Visual Studio 2022 (v143), the Windows SDK and `minhook/MinHook.x86.lib`:

```bat
cmake -S . -B cmake-build-win32 -G "Visual Studio 17 2022" -A Win32
cmake --build cmake-build-win32 --config Release
ctest --test-dir cmake-build-win32 -C Release --output-on-failure
msbuild BuildHelper.sln /p:Configuration=Release /p:Platform=x86
python tests\verify_x86_profile.py "path\to\x86\Minecraft.Windows.exe"
```

Keep the CMake and Visual Studio source lists in sync. Release DLLs are `cmake-build-win32/Release/BuildHelper.dll` and `Win32/Release/BuildHelper.dll`. The profile checker and CTest do not run Minecraft. Record in-game results separately; use a disposable local world for inventory, construction, tick-rate and movement tests. `.bh diag` gives the path to `BuildHelperWin32.log`.

If the x86 retail package is installed on this machine, `Get-AppxPackage -Name Microsoft.MinecraftUWP` gives the `InstallLocation` containing `Minecraft.Windows.exe`. Check that it is x86 `1.16.4002.0` before using it as a reference.

## Handoff

- The x86 port already has native ClickGUI, AutoBuilder, AutoCords, item SNBT commands, FullBright, Build Reach and Compass. The user confirmed Build Reach works past the vanilla cursor and placement limits, and confirmed Compass in-game. Preserve both when extending the port.
- 2026-12-02: Added Ctrl+L with client-thread cleanup, Nbt/NbtReadFix, NightMode/RainbowSky, Zoom, and TimeScale. Both x86 Release builds, the exact PE profile check, and all 10 automated checks passed at that stage. The user confirmed Ctrl+L, both NBT switches, NightMode, Zoom and TimeScale in-game; RainbowSky was the exception.
- Completed the six-module World window by adding AutoBridge, AutoPillar, AreaBreak and FastBreak. `WorldTools.cpp` computes targets; `NativeWorldTools.cpp` runs actions on the verified local game path. RainbowSky's ownership check now uses `Dimension + 0x24` rather than the zero-initialized `+0x2C`. Both x86 Release builds, the PE profile check, and 11/11 CTest cases passed at that stage.
- Restored AutoBridge's `Spoof` as a real native hotbar selection, not a fabricated equipment packet. Completed the 17-module Visual menu and expanded HUD settings. `NativeVisual.cpp` owns the version-specific camera, actor and terrain bindings; `Visual.cpp` and `Hud.cpp` implement rendering and UI logic. The port uses equipment labels and session-only waypoints. Both x86 Release builds, the PE profile check, and all 12 CTest cases passed. Run the in-game smoke tests in `docs/win32-profile.md`; do not mark an effect game-verified from CTest or the PE checks alone.
- 2026-12-02: Added all 24 registered Movement modules to the x86 port. `Movement.cpp` covers input and route decisions; `NativeMovement.cpp` owns physics bindings, local-host scoping and client-thread cleanup. Movement uses the shared player tick independently of the construction renderer. Both x86 Release builds, 13/13 CTest cases, and the exact PE profile check passed. Movement in-game smoke tests are pending; `.bh diag` now reports the installed Movement binding count.
- 2026-12-04: Added ten Player helpers; `AutoLoot` is the only remaining registered Player module without an x86 implementation. `NativePlayerTools.cpp` shares the authoritative player tick with the NBT editor and keeps all inventory mutations local Creative/operator only. `.inv clean` explicitly arms cleanup. Both x86 Release builds, the exact PE profile check, and 14/14 CTest cases passed. The new Player helpers still need the in-game smoke test in `docs/win32-profile.md`. The user reported that most Movement modules appeared to work but did not identify individual modules.
- Update this section when behavior or verification status changes. Keep user-facing controls in `README.md` and the native mapping in `docs/win32-profile.md` rather than duplicating them here.
