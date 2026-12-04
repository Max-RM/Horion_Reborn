# MinHook

`MinHook.x86.lib` is the static Win32 build of [upstream MinHook v1.3.4](https://github.com/TsudaKageyu/minhook/tree/v1.3.4), built in Release with MSVC v143 (`/MD`). `LICENSE.txt` contains the upstream notices, including those for HDE.

To rebuild, extract the upstream release and run:

```bat
cmake -S <minhook-1.3.4> -B minhook-build -G "Visual Studio 17 2022" -A Win32
cmake --build minhook-build --config Release
```

Copy `minhook-build\Release\minhook.x32.lib` here as `MinHook.x86.lib`. The existing `MinHook.x64.lib` is separate and is not used by the Win32 target.
