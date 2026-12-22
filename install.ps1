param(
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\TrackMania Nations Forever",
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

$dllSrc = Join-Path $PSScriptRoot "build\x86-$Config\dinput8.dll"
if (-not (Test-Path $dllSrc)) {
    throw "Built DLL not found at $dllSrc. Run .\build.ps1 first."
}

if (-not (Test-Path (Join-Path $GameDir "TmForever.exe"))) {
    throw "TmForever.exe not found in '$GameDir'. Pass -GameDir <path> to your TMNF folder."
}

Copy-Item -Path $dllSrc -Destination (Join-Path $GameDir "dinput8.dll") -Force

# Also install dinput8.dll alongside TMLoader's modded TmForever.exe (2.12.0 / 2.12.0-compat)
# so TMNFPlanet loads automatically when launching with Competition Patch via TMLoader.
$tmLoaderProducts = Join-Path $env:LOCALAPPDATA "TMLoader\database\TmForever\products\TmForever"
if (Test-Path $tmLoaderProducts) {
    Get-ChildItem -Path $tmLoaderProducts -Directory | ForEach-Object {
        if (Test-Path (Join-Path $_.FullName "TmForever.exe")) {
            Copy-Item -Path $dllSrc -Destination (Join-Path $_.FullName "dinput8.dll") -Force
            Write-Host "Installed dinput8.dll into TMLoader profile: $($_.FullName)" -ForegroundColor Cyan
        }
    }
}

$dataDst = Join-Path $GameDir "TMNFPlanet"
$pluginsDst = Join-Path $dataDst "Plugins"
New-Item -ItemType Directory -Path $pluginsDst -Force | Out-Null

# One-time migration from legacy OpenplanetTMNF folder if present
$legacyDir = Join-Path $GameDir "OpenplanetTMNF"
if (Test-Path $legacyDir) {
    $legacyPluginData = Join-Path $legacyDir "PluginData"
    $newPluginData = Join-Path $dataDst "PluginData"
    if ((Test-Path $legacyPluginData) -and -not (Test-Path $newPluginData)) {
        Copy-Item -Path $legacyPluginData -Destination $newPluginData -Recurse -Force
        Write-Host "Migrated PluginData from OpenplanetTMNF to TMNFPlanet." -ForegroundColor Yellow
    }
    foreach ($cfgFile in @("hud_layout.ini", "plugins_state.ini", "imgui.ini")) {
        $srcCfg = Join-Path $legacyDir $cfgFile
        $dstCfg = Join-Path $dataDst $cfgFile
        if ((Test-Path $srcCfg) -and -not (Test-Path $dstCfg)) {
            Copy-Item -Path $srcCfg -Destination $dstCfg -Force
        }
    }
}

# Remove deprecated/removed plugins
foreach ($oldPlugin in @("Speedometer", "HelloOpenplanet")) {
    $oldPath = Join-Path $pluginsDst $oldPlugin
    if (Test-Path $oldPath) {
        Remove-Item -Path $oldPath -Recurse -Force
    }
}

Copy-Item -Path (Join-Path $PSScriptRoot "plugins\*") -Destination $pluginsDst -Recurse -Force

$extSrc = Join-Path $PSScriptRoot "browser-extension\tmx-replay-bridge"
if (Test-Path $extSrc) {
    $extDst = Join-Path $dataDst "BrowserExtension\tmx-replay-bridge"
    New-Item -ItemType Directory -Path $extDst -Force | Out-Null
    Copy-Item -Path (Join-Path $extSrc "*") -Destination $extDst -Recurse -Force
}

Write-Host "Installed TMNFPlanet into: $GameDir" -ForegroundColor Green
Write-Host "Launch TMNF and press F3 to toggle the TMNFPlanet overlay." -ForegroundColor Cyan
