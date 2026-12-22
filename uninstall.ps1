param(
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\TrackMania Nations Forever",
    [switch]$RemoveData
)

$ErrorActionPreference = "Stop"

$dllPath = Join-Path $GameDir "dinput8.dll"
if (Test-Path $dllPath) {
    Remove-Item $dllPath -Force
    Write-Host "Removed $dllPath" -ForegroundColor Yellow
} else {
    Write-Host "dinput8.dll not found in $GameDir"
}

$tmLoaderProducts = Join-Path $env:LOCALAPPDATA "TMLoader\database\TmForever\products\TmForever"
if (Test-Path $tmLoaderProducts) {
    Get-ChildItem -Path $tmLoaderProducts -Directory | ForEach-Object {
        $tlDll = Join-Path $_.FullName "dinput8.dll"
        if (Test-Path $tlDll) {
            Remove-Item $tlDll -Force
            Write-Host "Removed $tlDll" -ForegroundColor Yellow
        }
    }
}

if ($RemoveData) {
    $dataDir = Join-Path $GameDir "TMNFPlanet"
    if (Test-Path $dataDir) {
        Remove-Item $dataDir -Recurse -Force
        Write-Host "Removed $dataDir" -ForegroundColor Yellow
    }
}
