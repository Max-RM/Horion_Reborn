# Packaging / hand-off

`scripts\pack.bat [name] [--symbols]` creates `dist\<name>.7z` containing the
source tree and the **main built DLL only**. It uses 7-Zip from PATH (or
`%ProgramFiles%\7-Zip`); without 7-Zip it builds a `.zip` via PowerShell.

`--symbols` additionally adds the main `*.map` and `*.pdb` (needed to decode
AutoBuilder VEH RVA log lines). Everything else stays out.

## Never pack (manual checklist)

- `packages\` - ~250 MB of restorable NuGet packages (`build.bat` restores them).
- `x64\` (build output) and `Win32\Release`, `Win32\Debug`, `Win32\obj`; only
  the main DLL is added explicitly. On the x86 tree keep `Source\Win32`.
- `out\`, `build`, `build-arm32\`, `cmake-build-*\`, `.vs\`, `ipch\`, `dist\`.
- `*.obj`, `*.o`, `*.pch`, `*.ipch`, `*.tlog`, `*.idb`, `*.ilk`, `*.sbr`,
  `*.bsc`, `*.recipe`, `*.Up2Date`, `*.lastbuildstate`, `*.res`, `*.exp`.
- `*.user` (machine-specific paths), `*.log`, `*.VC.db`, `*.VC.opendb`,
  `*.sdf`, `*.suo`, `*.sln.docstates`.
- `*.pdb`, `*.map` unless debugging (then use `--symbols`).
- Old DLL backups: `*_old_*.dll`, `*.dll.old_*`, `*_P2.dll` (they live in
  `x64\Release` and are excluded with the directory).
- x86 tree only: `mcbe-1-16-40-02-x86.json` (5.5 MB dialogue dump that still
  contains old brand/cheat words) - delete or exclude before handing off.

## Always pack

- Sources: `Source\` (or `Horion\`), `SDK\`, `Memory\`, `Utils\`, `include\`,
  `resources\`, and `minhook\` **including** `MinHook.x64.lib` / `.x86.lib`.
- Project files: `*.sln`, `*.vcxproj`, `CMakeLists.txt`, `packages.config`,
  `resource.h`, `*.rc`.
- Docs/licences: `README.md`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, `scripts\`.
- Exactly one built DLL:
  - x64: `x64\Release\Horion.dll` / `x64\Release\BuildHelper.dll`
  - x86: `Win32\Release\BuildHelper.dll`
  - Win32Craft / McChinaDev (standalone Win32 projects): `Release\Horion.dll`,
    `Release\HorionMcChinaDev.dll`
  - ARM32: `Horion_ARM32.dll` (version folder root)

`x64\Release\xaudio2_9redist.dll` is a NuGet redist file copied to the output
folder, not part of the mod source. Add it by hand only when the target system
does not provide XAudio2 2.9 (Windows 10/11 do). The same goes for
`xaudio2_9redist.pdb` (8.5 MB, never pack it).

## What `--symbols` adds

Only the files sitting next to the main DLL: `<name>.map` and `<name>.pdb`
(whichever exists). `Horion.map` (~3 MB) is needed to decode AutoBuilder VEH
RVA log lines; there is usually no `.pdb` for Release.

## Doing it by hand

1. `cd` into the version project directory.
2. `7z a -t7z -mx=9 ..\dist\name.7z . -xr!packages -xr!.vs -xr!ipch -xr!out
   -xr!build -xr!build-arm32 -xr!cmake-build-* -xr!dist -xr!.git -xr!x64
   -xr!Win32\Release -xr!Win32\Debug -xr!Win32\obj -xr!Release -xr!obj
   -xr!*.obj -xr!*.pch -xr!*.tlog -xr!*.idb -xr!*.ilk -xr!*.res -xr!*.exp
   -xr!*.user -xr!*.pdb -xr!*.map -xr!*.log`
3. `7z a -t7z -mx=9 ..\dist\name.7z x64\Release\BuildHelper.dll`
4. Verify: `7z l ..\dist\name.7z | findstr /i "packages\|\.obj\|\.tlog"` must
   print nothing.

Do **not** exclude a bare `Win32` directory: on the x86 tree `Source\Win32`
holds the port sources. Exclude only `Win32\Release`, `Win32\Debug`,
`Win32\obj`. Likewise `-xr!build*` would also match `BuildHelper.vcxproj`,
so use the exact `-xr!build` / `-xr!build-arm32`.

The `.zip` fallback is produced by `System.IO.Compression` with `/` separators,
so it also opens correctly with Linux `unzip`. It is a flat "copy of the tree"
archive: no 7-Zip-only exclusion globs, `robocopy` does the filtering.

ARM32: run from the version folder; the archive includes
`Horion_1.16.40.02_Patched\`, `Horion_ARM32.dll`, `build-arm32.bat`,
`ARM32_PORT.md`, `SIGMAP_ALL.md`, `OriginalSource.txt` and excludes
`build-arm32\`.