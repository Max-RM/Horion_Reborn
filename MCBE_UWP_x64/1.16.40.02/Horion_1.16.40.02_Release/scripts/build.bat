@echo off
setlocal EnableExtensions
rem Repeatable build for this version tree.
rem Usage: build.bat [Release^|Debug^|BetaConf]   (default: Release)

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

set "PROJECT=%ROOT%\BuildHelper.vcxproj"
if not exist "%PROJECT%" set "PROJECT=%ROOT%\Horion.vcxproj"
if not exist "%PROJECT%" set "PROJECT=%ROOT%\HorionMcChinaDev.vcxproj"
if not exist "%PROJECT%" set "PROJECT=%ROOT%\BuildHelperMcChinaDev.vcxproj"
if not exist "%PROJECT%" for %%F in ("%ROOT%\*.vcxproj") do set "PROJECT=%%~fF"
if not exist "%PROJECT%" (
    echo [ERROR] No .vcxproj found in "%ROOT%"
    exit /b 1
)

set "PLATFORM=x64"
echo "%ROOT%" | findstr /i /c:"MCBE_UWP_x86" >nul && set "PLATFORM=Win32"
echo "%ROOT%" | findstr /i /c:"MCBE_Win32" >nul && set "PLATFORM=Win32"

set "MSBUILD="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%I"
if not defined MSBUILD if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" set "MSBUILD=C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe"
if not defined MSBUILD for /f "delims=" %%I in ('where msbuild 2^>nul') do set "MSBUILD=%%I"
if not defined MSBUILD (
    echo [ERROR] MSBuild not found.
    exit /b 1
)

echo Project : "%PROJECT%"
echo Config  : %CONFIG%
echo Platform: %PLATFORM%
echo MSBuild : "%MSBUILD%"
echo.

if exist "%ROOT%\packages.config" (
    echo === NuGet restore ===
    "%MSBUILD%" "%PROJECT%" /t:Restore /p:RestorePackagesConfig=true /p:RestoreIgnoreFailedSources=true /p:Configuration=%CONFIG% /nologo /v:m
    if errorlevel 1 (
        echo [ERROR] NuGet restore failed.
        exit /b 1
    )
    echo.
)

echo === Build ===
"%MSBUILD%" "%PROJECT%" /p:Configuration=%CONFIG% /p:Platform=%PLATFORM% /p:PlatformToolset=v143 /m /nologo /v:m
if errorlevel 1 (
    echo [ERROR] Build failed.
    exit /b 1
)

echo.
echo [OK] Build finished (%CONFIG% ^| %PLATFORM%).
for %%D in ("%ROOT%\%PLATFORM%\%CONFIG%" "%ROOT%\%CONFIG%" "%ROOT%\Win32\obj\%CONFIG%") do (
    if exist "%%~fD" for %%F in ("%%~fD\*.dll") do echo   %%~fF  (%%~zF bytes)
)
endlocal
exit /b 0