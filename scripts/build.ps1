# Run from the repo root in "x64 Native Tools" / any PowerShell with VS 2022, CMake 3.28+, .NET 8 SDK, Inno Setup 6 (iscc on PATH).
$ErrorActionPreference = 'Stop'
$root = Resolve-Path "$PSScriptRoot/.."
Set-Location $root
$cfg = 'RelWithDebInfo'

# 1) watcher -> data/watcher/MusicWatcher.exe (ends up in <plugin>/data/watcher/)
dotnet publish watcher/MusicWatcher.csproj -c Release -o "$root/data/watcher"
Remove-Item "$root/data/watcher/*.pdb" -ErrorAction SilentlyContinue

# 2) plugin DLL
cmake --preset windows-x64
cmake --build --preset windows-x64 --config $cfg

# 3) stage files exactly as they will live in ProgramData\obs-studio\plugins
cmake --install build_x64 --config $cfg --prefix "$root/release/$cfg"

# 4) installer
$ver = (Get-Content buildspec.json -Raw | ConvertFrom-Json).version
$iscc = (Get-Command iscc -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    $iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") |
        Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $iscc) { throw "Inno Setup 6 (ISCC.exe) not found. Install it from jrsoftware.org" }
& $iscc "/DAppVersion=$ver" installer/windows-music.iss
Write-Host "Done: release/windows-music-$ver-setup.exe"
