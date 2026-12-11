<#
.SYNOPSIS
Archives the BuildHelper source tree without IDE, CMake, or compiler caches.
.DESCRIPTION
Writes a timestamped ZIP beside the project by default. If present, the two
x86 Release DLLs are included, along with the source and bundled dependencies.
Use -SourceOnly to omit the two DLLs, or -DestinationDirectory to save elsewhere.
#>
[CmdletBinding()]
param(
    [string]$DestinationDirectory,
    [switch]$SourceOnly
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem

$root = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
if (-not $DestinationDirectory) { $DestinationDirectory = Split-Path -Parent $root }
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($DestinationDirectory)
$null = [IO.Directory]::CreateDirectory($destination)
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$name = (Split-Path -Leaf $root) + '-win32-snapshot-' + $stamp + '.zip'
$archive = Join-Path $destination $name
$prefix = $root.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar

# Root-only exclusions preserve Source/Win32 and the build inputs in minhook/.
$rootOutputDirs = @('Win32', 'Win64', 'x86', 'x64', 'ARM', 'ARM64', 'packages')
$generatedDirs = @('.git', '.vs', '.idea', '.vscode', '.cache', '__pycache__', 'CMakeFiles', 'CMakeScripts',
                   'Testing', 'TestResults', '_deps', 'Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel',
                   'build', 'bin', 'obj', 'out', 'logs', 'log')
$generatedNames = @('CMakeCache.txt', 'cmake_install.cmake', 'CTestTestfile.cmake', 'compile_commands.json', 'install_manifest.txt')
$generatedExtensions = @('.dll', '.exe', '.pdb', '.obj', '.pch', '.ilk', '.idb', '.ipch', '.tlog', '.exp',
                         '.lib', '.o', '.pyc', '.suo', '.user', '.log', '.dmp', '.zip', '.7z', '.rar', '.i64', '.id0', '.id1')
$extraDlls = @('Win32/Release/BuildHelper.dll', 'cmake-build-win32/Release/BuildHelper.dll')

function Add-ArchiveFile($file, $zip) {
    $entry = $file.FullName.Substring($prefix.Length).Replace('\', '/')
    $null = [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $file.FullName, $entry, 'Optimal')
}

function Add-SourceTree([string]$directory, $zip) {
    foreach ($item in (Get-ChildItem -LiteralPath $directory -Force)) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        if ($item.PSIsContainer) {
            if ($generatedDirs -contains $item.Name -or $item.Name -like 'cmake-build-*' -or
                ($directory -eq $root -and $rootOutputDirs -contains $item.Name)) { continue }
            Add-SourceTree $item.FullName $zip
        } elseif (($generatedNames -notcontains $item.Name -and $generatedExtensions -notcontains $item.Extension) -or
                  $item.FullName -in @((Join-Path $root 'minhook\MinHook.x86.lib'), (Join-Path $root 'minhook\MinHook.x64.lib'))) {
            Add-ArchiveFile $item $zip
        }
    }
}

# Never overwrite an earlier snapshot. Remove only our own incomplete ZIP.
$stream = [IO.File]::Open($archive, 'CreateNew', 'ReadWrite', 'None')
try {
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, 'Create', $true)
        try {
            Add-SourceTree $root $zip
            if (-not $SourceOnly) {
                foreach ($relative in $extraDlls) {
                    $path = Join-Path $root $relative
                    if (Test-Path -LiteralPath $path -PathType Leaf) {
                        Add-ArchiveFile (Get-Item -LiteralPath $path) $zip
                    }
                }
            }
        } finally {
            $zip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
} catch {
    [IO.File]::Delete($archive)
    throw
}

Write-Output $archive
