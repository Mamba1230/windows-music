# Сборщик Windows Music. Запускать через build.bat в корне проекта.
param([string]$Action, [string]$Value)

$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location -LiteralPath $Root
$Cfg = 'RelWithDebInfo'
$Spec = Join-Path $Root 'buildspec.json'
$Dist = Join-Path $Root 'dist'

# --- версия -----------------------------------------------------------------
function Get-Version { (Get-Content -LiteralPath $Spec -Raw -Encoding UTF8 | ConvertFrom-Json).version }

function Set-Version([string]$New) {
    if (-not $New) { $New = Read-Host "Новая версия (сейчас $(Get-Version), Enter - не менять)" }
    if (-not $New) { return }
    if ($New -notmatch '^\d+\.\d+\.\d+$') { throw "Версия должна быть вида 1.2.3, а не '$New'" }
    $text = [IO.File]::ReadAllText($Spec)
    # только версия плагина (после displayName), версии зависимостей не трогаем
    $re = [regex]'("displayName"\s*:\s*"[^"]*"\s*,\s*"version"\s*:\s*")[^"]*(")'
    if (-not $re.IsMatch($text)) { throw 'Не нашёл версию плагина в buildspec.json' }
    $text = $re.Replace($text, ('${1}' + $New + '${2}'))
    [IO.File]::WriteAllText($Spec, $text, (New-Object Text.UTF8Encoding $false))
    Write-Host "Версия: $New" -ForegroundColor Green
}

# --- поиск инструментов -----------------------------------------------------
function Find-Exe([string]$Name, [string[]]$Places) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($p in $Places) { if ($p -and (Test-Path $p)) { return $p } }
    return $null
}

function Find-VS {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }
    & $vswhere -latest -products * -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}

function Get-Tools {
    $vs = Find-VS
    $vsCmake = $null
    if ($vs) { $vsCmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
    $dotnet = Find-Exe 'dotnet' @("$env:ProgramFiles\dotnet\dotnet.exe")
    if ($dotnet) {
        $sdk = & $dotnet --list-sdks | Where-Object { [int]($_.Split('.')[0]) -ge 8 }
        if (-not $sdk) { $dotnet = $null }
    }
    [ordered]@{
        'Visual Studio 2022 (C++)' = $vs
        'CMake'                    = Find-Exe 'cmake' @("$env:ProgramFiles\CMake\bin\cmake.exe", $vsCmake)
        '.NET SDK 8+'              = $dotnet
        'Inno Setup 6'             = Find-Exe 'iscc' @(
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
            "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
            "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe")
    }
}

function Test-Tools {
    $tools = Get-Tools
    $missing = @()
    foreach ($name in $tools.Keys) {
        if ($tools[$name]) { Write-Host "  [OK]  $name - $($tools[$name])" -ForegroundColor Green }
        else { Write-Host "  [НЕТ] $name" -ForegroundColor Red; $missing += $name }
    }
    if (-not $missing) { return }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
        Write-Host 'winget не найден - поставь недостающее вручную.'; return
    }
    if ((Read-Host 'Установить недостающее через winget? (y/n)') -ne 'y') { return }
    $ids = @{
        'Visual Studio 2022 (C++)' = 'Microsoft.VisualStudio.2022.BuildTools'
        'CMake'                    = 'Kitware.CMake'
        '.NET SDK 8+'              = 'Microsoft.DotNet.SDK.8'
        'Inno Setup 6'             = 'JRSoftware.InnoSetup'
    }
    foreach ($name in $missing) {
        if ($name -like 'Visual Studio*') {
            winget install -e --id $ids[$name] --override '--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --passive --wait'
        } else {
            winget install -e --id $ids[$name]
        }
    }
    Write-Host 'Готово. Закрой это окно и запусти build.bat заново.' -ForegroundColor Yellow
}

# --- очистка ----------------------------------------------------------------
function Remove-Dir([string]$Rel) {
    $p = Join-Path $Root $Rel
    if (Test-Path -LiteralPath $p) {
        Remove-Item -LiteralPath $p -Recurse -Force
        Write-Host "  удалено: $Rel"
    }
}

function Clear-Junk([switch]$Full) {
    'build_x64', 'release', 'watcher/bin', 'watcher/obj', 'data/watcher' | ForEach-Object { Remove-Dir $_ }
    if ($Full) { Remove-Dir '.deps' }
    Write-Host 'Очищено. Папку dist (готовые файлы) не трогаю.' -ForegroundColor Green
}

# --- сборка -----------------------------------------------------------------
function Assert-Ok([string]$Step) { if ($LASTEXITCODE -ne 0) { throw "Ошибка на шаге: $Step" } }

function Invoke-Build {
    $tools = Get-Tools
    if (@($tools.Values | Where-Object { -not $_ }).Count) {
        Test-Tools
        throw 'Не хватает инструментов для сборки'
    }
    $cmake = $tools['CMake']
    $ver = Get-Version

    # кеш CMake привязан к пути: после переноса проекта на другой ПК или в другую папку он ломается
    $mark = Join-Path $Root 'build_x64/.origin'
    $same = (Test-Path -LiteralPath $mark) -and ((Get-Content -LiteralPath $mark -Raw -Encoding UTF8).Trim() -eq $Root)
    if (-not $same) {
        Remove-Dir 'build_x64'
        Get-ChildItem (Join-Path $Root '.deps') -Directory -Filter 'obs-studio-*' -ErrorAction SilentlyContinue |
            ForEach-Object { Remove-Item (Join-Path $_.FullName 'build_x64') -Recurse -Force -ErrorAction SilentlyContinue }
    }
    New-Item -ItemType Directory -Force (Join-Path $Root 'build_x64') | Out-Null
    Set-Content -LiteralPath $mark -Value $Root -Encoding UTF8

    Remove-Dir 'data/watcher'
    Remove-Dir 'release'

    Write-Host "`n[1/4] MusicWatcher" -ForegroundColor Cyan
    & $tools['.NET SDK 8+'] publish watcher/MusicWatcher.csproj -c Release -o (Join-Path $Root 'data/watcher')
    Assert-Ok 'dotnet publish'

    Write-Host "`n[2/4] Настройка CMake (первый раз долго: качаются исходники OBS)" -ForegroundColor Cyan
    & $cmake --preset windows-x64
    Assert-Ok 'cmake configure'

    Write-Host "`n[3/4] Плагин" -ForegroundColor Cyan
    & $cmake --build --preset windows-x64 --config $Cfg
    Assert-Ok 'cmake build'
    & $cmake --install build_x64 --config $Cfg --prefix (Join-Path $Root "release/$Cfg")
    Assert-Ok 'cmake install'

    Write-Host "`n[4/4] Установщик" -ForegroundColor Cyan
    & $tools['Inno Setup 6'] "/DAppVersion=$ver" "/O$Dist" installer/windows-music.iss
    Assert-Ok 'Inno Setup'
    Write-Host "`nГотово: dist\windows-music-$ver-setup.exe" -ForegroundColor Green
}

# --- архив для GitHub -------------------------------------------------------
# Берём только перечисленное здесь. Новый файл в корне или новую папку добавь в эти списки.
$RootFiles = '.gitignore', 'build.bat', 'buildspec.json',
             'CMakeLists.txt', 'CMakePresets.json', 'LICENSE', 'README.md'
$Folders = 'cmake', 'data', 'docs', 'installer', 'scripts', 'src', 'watcher'
$Skip = '^(data/watcher|watcher/bin|watcher/obj)/|\.(pdb|user|suo|log|tmp|bak|zip|exe|dll|obj)$|(^|/)(Thumbs\.db|desktop\.ini|\.DS_Store|\.CMakeBuildNumber)$'

function New-GitHubZip {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem

    $files = @()
    foreach ($f in $RootFiles) {
        if (Test-Path -LiteralPath (Join-Path $Root $f)) { $files += $f }
        else { Write-Host "  внимание: нет файла $f" -ForegroundColor Yellow }
    }
    foreach ($d in $Folders) {
        Get-ChildItem -LiteralPath (Join-Path $Root $d) -Recurse -File -Force | ForEach-Object {
            $rel = $_.FullName.Substring($Root.Length + 1).Replace('\', '/')
            if ($rel -notmatch $Skip) { $files += $rel }
        }
    }

    New-Item -ItemType Directory -Force $Dist | Out-Null
    $out = Join-Path $Dist "windows-music-$(Get-Version)-github.zip"
    if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Force }
    $zip = [IO.Compression.ZipFile]::Open($out, 'Create')
    try {
        foreach ($rel in $files) {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $Root $rel), $rel)
        }
    } finally { $zip.Dispose() }

    $known = $RootFiles + $Folders + @('.clang-format', '.gersemirc', 'build_x64', 'release', 'dist', '.deps', '.git', '.vs')
    Get-ChildItem -LiteralPath $Root -Force | Where-Object { $known -notcontains $_.Name } |
        ForEach-Object { Write-Host "  не вошло в архив: $($_.Name)" -ForegroundColor Yellow }
    Write-Host "Готово: $out (файлов: $($files.Count))" -ForegroundColor Green
}

# --- меню -------------------------------------------------------------------
function Invoke-Action([string]$Name, [string]$Arg) {
    switch ($Name) {
        'version' { Set-Version $Arg }
        'build'   { Invoke-Build }
        'zip'     { New-GitHubZip }
        'release' { Set-Version $Arg; Invoke-Build; New-GitHubZip }
        'clean'   { Clear-Junk }
        'fullclean' { Clear-Junk -Full }
        'tools'   { Test-Tools }
        default   { throw "Неизвестная команда: $Name" }
    }
}

if ($Action) {
    try { Invoke-Action $Action $Value } catch { Write-Host $_.Exception.Message -ForegroundColor Red; exit 1 }
    exit 0
}

$menu = @{ '1' = 'release'; '2' = 'version'; '3' = 'build'; '4' = 'zip'; '5' = 'clean'; '6' = 'fullclean'; '7' = 'tools' }
while ($true) {
    Write-Host "`n=== Windows Music, версия $(Get-Version) ===" -ForegroundColor Cyan
    Write-Host ' 1. Новый релиз (версия + установщик + архив для GitHub)'
    Write-Host ' 2. Сменить версию'
    Write-Host ' 3. Собрать установщик'
    Write-Host ' 4. Собрать архив для GitHub'
    Write-Host ' 5. Удалить мусор сборки'
    Write-Host ' 6. Полная очистка (ещё и .deps, потом всё скачается заново)'
    Write-Host ' 7. Проверить инструменты'
    Write-Host ' 0. Выход'
    $choice = Read-Host 'Выбор'
    if ($choice -eq '0') { break }
    if (-not $menu.ContainsKey($choice)) { continue }
    try { Invoke-Action $menu[$choice] '' } catch { Write-Host $_.Exception.Message -ForegroundColor Red }
}
