@echo off
setlocal EnableExtensions
rem Pack the source tree + the main built DLL into dist\<name>.7z (7-Zip from
rem PATH or %ProgramFiles%\7-Zip). If 7-Zip is unavailable a .zip is built with
rem PowerShell instead. See PACKING.md for the manual exclusion checklist.
rem Usage: pack.bat [archive-name] [--symbols]
rem   --symbols  also add the main *.map and *.pdb next to the DLL

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"

set "NAME="
set "SYMBOLS=0"
if /I "%~1"=="--symbols" set "SYMBOLS=1"
if /I "%~2"=="--symbols" set "SYMBOLS=1"
if not "%~1"=="" if /I not "%~1"=="--symbols" set "NAME=%~1"
if not "%~2"=="" if /I not "%~2"=="--symbols" set "NAME=%~2"
if not defined NAME for %%I in ("%ROOT%") do set "NAME=%%~nxI"
if /I "%NAME:~-3%"==".7z" set "NAME=%NAME:~0,-3%"
if /I "%NAME:~-4%"==".zip" set "NAME=%NAME:~0,-4%"

set "DIST=%ROOT%\dist"
if not exist "%DIST%" mkdir "%DIST%"

set "MAINDLL="
set "MAINDIR="
set "DLLSTEM="
if not defined MAINDLL if exist "%ROOT%\x64\Release\BuildHelper.dll" call :pick "x64\Release\BuildHelper.dll" "x64\Release\"
if not defined MAINDLL if exist "%ROOT%\x64\Release\Horion.dll" call :pick "x64\Release\Horion.dll" "x64\Release\"
if not defined MAINDLL if exist "%ROOT%\Win32\Release\BuildHelper.dll" call :pick "Win32\Release\BuildHelper.dll" "Win32\Release\"
if not defined MAINDLL if exist "%ROOT%\Win32\Release\Horion.dll" call :pick "Win32\Release\Horion.dll" "Win32\Release\"
if not defined MAINDLL if exist "%ROOT%\Release\Horion.dll" call :pick "Release\Horion.dll" "Release\"
if not defined MAINDLL if exist "%ROOT%\Release\HorionMcChinaDev.dll" call :pick "Release\HorionMcChinaDev.dll" "Release\"
if not defined MAINDLL if exist "%ROOT%\Release\BuildHelper.dll" call :pick "Release\BuildHelper.dll" "Release\"
if not defined MAINDLL if exist "%ROOT%\Release\BuildHelperMcChinaDev.dll" call :pick "Release\BuildHelperMcChinaDev.dll" "Release\"
if not defined MAINDLL (
    echo [ERROR] Built DLL not found - run scripts\build.bat first.
    exit /b 1
)
echo Main DLL: "%MAINDLL%"

set "SEVENZ="
for /f "delims=" %%I in ('where 7z.exe 2^>nul') do if not defined SEVENZ set "SEVENZ=%%I"
if not defined SEVENZ if exist "%ProgramFiles%\7-Zip\7z.exe" set "SEVENZ=%ProgramFiles%\7-Zip\7z.exe"
if defined PACK_FORCE_ZIP set "SEVENZ="

if not defined SEVENZ goto zip

set "OUT=%DIST%\%NAME%.7z"
if exist "%OUT%" del /f /q "%OUT%"
echo Packing "%ROOT%" -^> "%OUT%"
pushd "%ROOT%"
set "EXCL=-xr!packages -xr!.vs -xr!ipch -xr!out -xr!build -xr!build-arm32 -xr!cmake-build-* -xr!dist -xr!.git -xr!x64 -xr!Win32\Release -xr!Win32\Debug -xr!Win32\BetaConf -xr!Win32\obj -xr!Release -xr!Debug -xr!BetaConf -xr!obj -xr!*.obj -xr!*.o -xr!*.pch -xr!*.ipch -xr!*.tlog -xr!*.idb -xr!*.ilk -xr!*.sbr -xr!*.bsc -xr!*.recipe -xr!*.Up2Date -xr!*.lastbuildstate -xr!*.res -xr!*.exp -xr!*.user -xr!*.VC.db -xr!*.VC.opendb -xr!*.sdf -xr!*.suo -xr!*.log"
if "%SYMBOLS%"=="0" set "EXCL=%EXCL% -xr!*.pdb -xr!*.map"

"%SEVENZ%" a -t7z -mx=9 -bso0 -bsp0 "%OUT%" ".\*" %EXCL% >nul
if errorlevel 1 goto fail
"%SEVENZ%" a -t7z -mx=9 -bso0 -bsp0 "%OUT%" "%MAINDLL%" >nul
if errorlevel 1 goto fail
if "%SYMBOLS%"=="1" call :add_symbols
popd
goto done
:add_symbols
for %%E in (map pdb) do if exist "%ROOT%\%MAINDIR%%DLLSTEM%.%%E" "%SEVENZ%" a -t7z -mx=9 -bso0 -bsp0 "%OUT%" "%MAINDIR%%DLLSTEM%.%%E" >nul
exit /b 0

:pick
set "MAINDLL=%~1"
set "MAINDIR=%~2"
for %%A in ("%~2%~nx1") do set "DLLSTEM=%%~nA"
exit /b 0

:zip
set "OUT=%DIST%\%NAME%.zip"
if exist "%OUT%" del /f /q "%OUT%"
set "STAGE=%TEMP%\bhp_pack_%RANDOM%%RANDOM%"
echo Packing "%ROOT%" -^> "%OUT%"
robocopy "%ROOT%" "%STAGE%" /E /XD packages .vs ipch out dist x64 obj Release Debug BetaConf .git cmake-build-win32 cmake-build-x64 /XF *.obj *.o *.pch *.ipch *.tlog *.idb *.ilk *.sbr *.bsc *.recipe *.Up2Date *.lastbuildstate *.res *.exp *.user *.VC.db *.VC.opendb *.sdf *.suo *.log /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 goto fail
if not exist "%STAGE%\%MAINDIR%" mkdir "%STAGE%\%MAINDIR%" >nul 2>nul
copy /y "%ROOT%\%MAINDLL%" "%STAGE%\%MAINDLL%" >nul
if "%SYMBOLS%"=="1" for %%E in (map pdb) do if exist "%ROOT%\%MAINDIR%%DLLSTEM%.%%E" copy /y "%ROOT%\%MAINDIR%%DLLSTEM%.%%E" "%STAGE%\%MAINDIR%%DLLSTEM%.%%E" >nul
powershell -NoProfile -Command "Add-Type -AssemblyName System.IO.Compression; Add-Type -AssemblyName System.IO.Compression.FileSystem; $s='%STAGE%'; $a=[IO.Compression.ZipFile]::Open('%OUT%','Create'); foreach($f in Get-ChildItem -LiteralPath $s -Recurse -File -Force){$r=$f.FullName.Substring($s.Length+1).Replace([char]92,'/'); [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($a,$f.FullName,$r)|Out-Null}; $a.Dispose()"
if errorlevel 1 goto fail
rmdir /s /q "%STAGE%"
goto done

:fail
echo [ERROR] Packing failed.
endlocal
exit /b 1

:done
for %%F in ("%OUT%") do echo [OK] Archive: "%%~fF"  (%%~zF bytes)
endlocal
exit /b 0