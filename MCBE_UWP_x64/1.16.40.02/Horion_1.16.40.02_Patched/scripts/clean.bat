@echo off
setlocal EnableExtensions
rem Remove compile caches and IDE state. Sources, DLLs, PDBs and restored
rem NuGet packages are kept by default; build.bat restores packages if dropped.
rem Usage: clean.bat [--all] [--drop-packages]
rem   --all            also removes generated *.pdb files
rem   --drop-packages  also remove packages\ (~250 MB, restored by build.bat)

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "ALL=0"
set "DROP_PACKAGES=0"
if /I "%~1"=="--all" set "ALL=1"
if /I "%~1"=="--drop-packages" set "DROP_PACKAGES=1"
if /I "%~2"=="--all" set "ALL=1"
if /I "%~2"=="--drop-packages" set "DROP_PACKAGES=1"

echo Cleaning caches in "%ROOT%"
set "CLEAN_ROOT=%ROOT%"
set "BEFORE=0"
for /f "usebackq delims=" %%A in (`powershell -NoProfile -Command "$s=0; foreach($f in Get-ChildItem -LiteralPath $env:CLEAN_ROOT -Recurse -File -Force -ErrorAction SilentlyContinue){$s+=$f.Length}; $s"`) do set "BEFORE=%%A"

if exist "%ROOT%\.vs" rmdir /s /q "%ROOT%\.vs"
if exist "%ROOT%\ipch" rmdir /s /q "%ROOT%\ipch"
if exist "%ROOT%\out" rmdir /s /q "%ROOT%\out"
if exist "%ROOT%\build" rmdir /s /q "%ROOT%\build"
rem MSBuild intermediate directory of the standalone Win32 projects (Horion.vcxproj).
if exist "%ROOT%\obj" rmdir /s /q "%ROOT%\obj"
if exist "%ROOT%\cmake-build-win32" rmdir /s /q "%ROOT%\cmake-build-win32"
if exist "%ROOT%\cmake-build-x64" rmdir /s /q "%ROOT%\cmake-build-x64"
if exist "%ROOT%\CMakeCache.txt" del /f /q "%ROOT%\CMakeCache.txt" 2>nul
for %%F in ("%ROOT%\*.VC.db" "%ROOT%\*.VC.opendb" "%ROOT%\*.sdf" "%ROOT%\*.suo" "%ROOT%\*.sln.docstates") do if exist "%%~fF" del /f /q "%%~fF" 2>nul

for /d /r "%ROOT%" %%D in (*.tlog) do rmdir /s /q "%%~fD" 2>nul
for /r "%ROOT%" %%F in (*.obj *.o *.iobj *.pch *.ipch *.idb *.ilk *.sbr *.bsc *.recipe *.Up2Date *.lastbuildstate *.res *.exp) do call :kill "%%~fF"
if "%ALL%"=="1" for /r "%ROOT%" %%F in (*.pdb) do call :kill "%%~fF"

if "%DROP_PACKAGES%"=="1" if exist "%ROOT%\packages" (
    echo   - packages\ [restored by build.bat]
    rmdir /s /q "%ROOT%\packages"
)

set "AFTER=0"
for /f "usebackq delims=" %%A in (`powershell -NoProfile -Command "$s=0; foreach($f in Get-ChildItem -LiteralPath $env:CLEAN_ROOT -Recurse -File -Force -ErrorAction SilentlyContinue){$s+=$f.Length}; $s"`) do set "AFTER=%%A"
set /a "FREEDMB=(BEFORE-AFTER)/1048576"
if %FREEDMB% LSS 0 set "FREEDMB=0"
echo [OK] Cache cleaned. Reclaimed %FREEDMB% MB.
endlocal
exit /b 0

:kill
echo "%~1" | findstr /i /c:"\packages\" /c:"\minhook\" /c:"\.git\" >nul || del /f /q "%~1" 2>nul
exit /b 0