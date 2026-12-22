param(
    [ValidateSet("Release", "Debug")]
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$root = $PSScriptRoot
$pluginsRoot = Join-Path $root "plugins"
$docsDownloads = Join-Path $root "docs\downloads"
$docsPluginZips = Join-Path $docsDownloads "plugins"
$docsPluginRaw = Join-Path $docsDownloads "raw"
$distDir = Join-Path $root "dist"

# Plugins that must NEVER be included in public builds, releases, or the website
$privatePlugins = @("FlyingRespawns", "RunRewind")

function New-CleanDir([string]$path) {
    if (Test-Path $path) {
        Remove-Item -Path $path -Recurse -Force
    }
    New-Item -ItemType Directory -Path $path -Force | Out-Null
}

function Parse-InfoToml([string]$tomlPath, [string]$fallbackId) {
    $meta = @{
        id = $fallbackId
        name = $fallbackId
        author = "TMNFPlanet"
        category = "Utilities"
        version = "0.1.0"
        description = ""
    }
    if (-not (Test-Path $tomlPath)) { return $meta }
    foreach ($line in (Get-Content -Path $tomlPath -Encoding UTF8)) {
        if ($line -match '^\s*(name|author|category|version|description)\s*=\s*"(.*)"\s*$') {
            $meta[$Matches[1]] = $Matches[2]
        }
    }
    return $meta
}

function Add-FileToZip($zipArchive, [string]$sourceFile, [string]$entryName) {
    $normalizedEntry = $entryName.Replace('\', '/')
    [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
        $zipArchive,
        $sourceFile,
        $normalizedEntry,
        [System.IO.Compression.CompressionLevel]::Optimal
    ) | Out-Null
}

New-CleanDir $docsPluginZips
New-CleanDir $docsPluginRaw
New-CleanDir $distDir

$catalog = New-Object System.Collections.ArrayList

$allPluginsZipPath = Join-Path $docsDownloads "TMNFPlanet-AllPlugins.zip"
if (Test-Path $allPluginsZipPath) { Remove-Item $allPluginsZipPath -Force }
$allPluginsZip = [System.IO.Compression.ZipFile]::Open($allPluginsZipPath, [System.IO.Compression.ZipArchiveMode]::Create)

try {
    $pluginDirs = Get-ChildItem -Path $pluginsRoot -Directory | Sort-Object Name
    foreach ($dir in $pluginDirs) {
        if ($privatePlugins -contains $dir.Name) {
            Write-Host "Skipping private plugin: $($dir.Name)" -ForegroundColor DarkGray
            continue
        }

        $tomlPath = Join-Path $dir.FullName "info.toml"
        $meta = Parse-InfoToml $tomlPath $dir.Name

        $zipPath = Join-Path $docsPluginZips "$($dir.Name).zip"
        $pluginZip = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)

        $rawDestDir = Join-Path $docsPluginRaw $dir.Name
        New-Item -ItemType Directory -Path $rawDestDir -Force | Out-Null

        $fileList = New-Object System.Collections.ArrayList
        $totalBytes = 0

        try {
            $files = Get-ChildItem -Path $dir.FullName -Recurse -File | Sort-Object FullName
            foreach ($f in $files) {
                $rel = $f.FullName.Substring($dir.FullName.Length + 1).Replace('\', '/')
                Add-FileToZip $pluginZip $f.FullName "$($dir.Name)/$rel"
                Add-FileToZip $allPluginsZip $f.FullName "TMNFPlanet/Plugins/$($dir.Name)/$rel"

                $rawOut = Join-Path $rawDestDir ($rel.Replace('/', '\'))
                $rawParent = Split-Path -Parent $rawOut
                if (-not (Test-Path $rawParent)) {
                    New-Item -ItemType Directory -Path $rawParent -Force | Out-Null
                }
                Copy-Item -Path $f.FullName -Destination $rawOut -Force

                [void]$fileList.Add($rel)
                $totalBytes += $f.Length
            }
        } finally {
            $pluginZip.Dispose()
        }

        $zipSize = (Get-Item $zipPath).Length

        [void]$catalog.Add([ordered]@{
            id = $dir.Name
            name = $meta.name
            author = $meta.author
            category = $meta.category
            version = $meta.version
            description = $meta.description
            files = @($fileList)
            zipUrl = "downloads/plugins/$($dir.Name).zip"
            zipBytes = $zipSize
            sourceBytes = $totalBytes
        })
    }
} finally {
    $allPluginsZip.Dispose()
}

# Read version from CMakeLists.txt
$version = "0.1.0"
$cmakeText = Get-Content -Path (Join-Path $root "CMakeLists.txt") -Raw
if ($cmakeText -match 'project\(TMNFPlanet\s+VERSION\s+([0-9\.]+)') {
    $version = $Matches[1]
}

$manifest = [ordered]@{
    version = $version
    generatedAt = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
    allPluginsZip = "downloads/TMNFPlanet-AllPlugins.zip"
    allPluginsBytes = (Get-Item $allPluginsZipPath).Length
    plugins = @($catalog)
}

$manifestPath = Join-Path $docsDownloads "plugins.json"
$manifestJson = $manifest | ConvertTo-Json -Depth 6
[System.IO.File]::WriteAllText($manifestPath, $manifestJson, [System.Text.UTF8Encoding]::new($false))

Write-Host "Packaged $($catalog.Count) public plugins into docs\downloads\" -ForegroundColor Green

# Package release archives (dist\TMNFPlanet-Core.zip & dist\TMNFPlanet-Full.zip) if DLL is built
$dllSrc = Join-Path $root "build\x86-$Config\dinput8.dll"
if (Test-Path $dllSrc) {
    $coreZipPath = Join-Path $distDir "TMNFPlanet-Core-v$version.zip"
    $fullZipPath = Join-Path $distDir "TMNFPlanet-Full-v$version.zip"

    $installTxt = @"
TMNFPlanet v$version
====================

Quick Install (Steam / Standalone TMNF 2.11.26):
1. Copy dinput8.dll into your TrackMania Nations Forever folder (next to TmForever.exe).
   Default Steam path:
   C:\Program Files (x86)\Steam\steamapps\common\TrackMania Nations Forever
2. Copy the TMNFPlanet folder into that same game directory.
3. Launch TMNF and press F3 to toggle the overlay (F4 to drag HUD widgets).

TMLoader / Competition Patch (2.12.0):
- Also copy dinput8.dll into your TMLoader product folder:
  %LOCALAPPDATA%\TMLoader\database\TmForever\products\TmForever\2.12.0*\
- Keep the TMNFPlanet\Plugins folder in your main TrackMania Nations Forever directory;
  TMLoader automatically shares it via the working directory.
"@
    $tmpReadme = Join-Path $distDir "INSTALL.txt"
    [System.IO.File]::WriteAllText($tmpReadme, $installTxt, [System.Text.UTF8Encoding]::new($false))

    $extDir = Join-Path $root "browser-extension\tmx-replay-bridge"

    foreach ($bundle in @(
        @{ Path = $coreZipPath; IncludePlugins = $false },
        @{ Path = $fullZipPath; IncludePlugins = $true }
    )) {
        if (Test-Path $bundle.Path) { Remove-Item $bundle.Path -Force }
        $z = [System.IO.Compression.ZipFile]::Open($bundle.Path, [System.IO.Compression.ZipArchiveMode]::Create)
        try {
            Add-FileToZip $z $dllSrc "dinput8.dll"
            Add-FileToZip $z $tmpReadme "INSTALL.txt"
            if (Test-Path $extDir) {
                foreach ($ef in (Get-ChildItem -Path $extDir -Recurse -File)) {
                    $rel = $ef.FullName.Substring($extDir.Length + 1).Replace('\', '/')
                    Add-FileToZip $z $ef.FullName "TMNFPlanet/BrowserExtension/tmx-replay-bridge/$rel"
                }
            }
            if ($bundle.IncludePlugins) {
                foreach ($entry in $catalog) {
                    $pDir = Join-Path $pluginsRoot $entry.id
                    foreach ($pf in (Get-ChildItem -Path $pDir -Recurse -File)) {
                        $rel = $pf.FullName.Substring($pDir.Length + 1).Replace('\', '/')
                        Add-FileToZip $z $pf.FullName "TMNFPlanet/Plugins/$($entry.id)/$rel"
                    }
                }
            }
        } finally {
            $z.Dispose()
        }
        Write-Host "Created release archive: $($bundle.Path)" -ForegroundColor Cyan
    }
    Remove-Item $tmpReadme -Force
} else {
    Write-Host "Note: $dllSrc not found. Run .\build.ps1 first to generate dist\ release archives." -ForegroundColor Yellow
}
