# TMNFPlanet

An AngelScript modding, overlay, and plugin platform for **TrackMania Nations Forever** (TMNF 2.11.26 & TMLoader 2.12.0, 32-bit x86, Direct3D 9).

> [!IMPORTANT]
> **AI Disclaimer:** This entire project (including the C++ runtime, AngelScript engine bindings, all included plugins, the TMX Replay Bridge extension, and the website) was made with AI. Please review the source code and use it at your own discretion.

- **Website & Downloads**: https://tmnfplanet.github.io/tmnfplanet/
- **Plugins Directory**: https://tmnfplanet.github.io/tmnfplanet/plugins.html
- **Docs & API Reference**: https://tmnfplanet.github.io/tmnfplanet/api.html
- **VS Code Autocomplete (`as.predefined`)**: https://tmnfplanet.github.io/tmnfplanet/downloads/as.predefined
- **Community**: [Submit a Plugin](https://github.com/tmnfplanet/tmnfplanet/issues/new?template=submit-plugin.yml) | [Request a Plugin](https://github.com/tmnfplanet/tmnfplanet/issues/new?template=request-plugin.yml) | [Contributing Guide](CONTRIBUTING.md)

## Screenshots

![TMNFPlanet in-game driving HUDs](docs/screenshots/hud-driving.jpg)

| Ghosts++ Scrubber & Multi-Ghost Playback | F3 Overlay Menu Bar & HUD Overview |
| --- | --- |
| ![TMNFPlanet Ghosts++ scrubber](docs/screenshots/ghosts-scrubber.jpg) | ![TMNFPlanet F3 overlay](docs/screenshots/f3-overlay.jpg) |

## Features

- **`dinput8.dll` proxy loader**: Drop-in 32-bit proxy DLL that forwards all 6 exports (`DirectInput8Create`, `DllCanUnloadNow`, `DllGetClassObject`, `DllRegisterServer`, `DllUnregisterServer`, `GetdfDIJoystick`) to `SysWOW64\dinput8.dll`. Supports both Steam TMNF (`2.11.26`) and TMLoader (`2.12.0` / `2.12.0-compat`).
- **Direct3D 9 + Win32 hook**: Uses MinHook on `IDirect3DDevice9::Present` and `IDirect3DDevice9::Reset` (safe across Alt-Tab and resolution changes) plus `WndProc` input capture.
- **Dear ImGui overlay (`F3`) & HUD Locator (`F4`)**:
  - Top menu bar (`TMNFPlanet`, `Plugins`, `Developer`)
  - Plugin Manager (enable/disable, reload, automatic file-watching hot-reload)
  - Live Log Viewer (level filters, search, auto-scroll)
  - Game State & Safe Memory Inspector (SEH-protected hex reader + IDA byte pattern scanner)
  - Interactive AngelScript Console
  - Drag-and-drop HUD Layout Editor (`F4`) saved to `TMNFPlanet\hud_layout.ini`
- **AngelScript plugin runtime**:
  - Folder plugins (`info.toml` + `.as` scripts)
  - Automatic file-watching hot-reload
  - Lifecycle callbacks: `Main()`, `Update(float dt)`, `Render()`, `RenderInterface()`, `RenderMenu()`, `OnDisabled()`, `OnDestroyed()`
  - Built-in APIs: `print()`, `warn()`, `error()`, `vec2`/`vec3`/`vec4`, `Game::`, `UI::`, `IO::`, `Net::`, `Json::`, `Time::`, `Text::`, `Shared::`, `Input::`, `Memory::`

## Included Public Plugins

| Plugin | Category | Description |
| --- | --- | --- |
| **Dashboard** | HUD | Live input display (gas, brake, steering) and integrated speedometer (speed, gear, RPM, turbo). |
| **Ultimate Medals Extended** | HUD | Author, Gold, Silver, Bronze, PB, Session Best, Previous Run, and custom medals with deltas. |
| **Speed Splits** | HUD | Checkpoint speed differences (+/- km/h) compared against your PB or best checkpoint speeds. |
| **Checkpoint Counter** | HUD | Live checkpoint progress indicator during a race. |
| **No-Respawn Timer** | HUD | Hypothetical run time without checkpoint respawns, time lost, and hypothetical medal. |
| **Airtime & Wheel Contact** | HUD | Live airtime, last jump duration, total airtime, and 4-wheel contact/slip indicator. |
| **Speedslide & Slip Telemetry** | HUD | Real-time slip angle, lateral speed, sliding state, and Stadium speedslide overlap gauge. |
| **Map Info** | HUD | Map details, checkpoints, laps, PB vs Author gap, and live tmnf.exchange metadata. |
| **Grinding Stats** | HUD | Session and all-time per-map grinding stats (time played, resets, finishes, respawns). |
| **PB History & Session Tracker** | Stats | Logs every PB improvement across maps with timestamps, deltas, medals, and searchable history. |
| **Leaderboard** | Records | Shows the `tmnf.exchange` leaderboard for the current map, ghost loading, and replay upload bridge. |
| **Ghosts++** | Replays | Ghost scrubber with pause, slow-mo/fast-forward, timeline scrubbing, camera switching, and multi-ghost playback. |
| **ManiaExchange (TMX)** | Maps | Browse, search, and download TMNF tracks directly from `tmnf.exchange`. |
| **MX Random Map Picker** | Maps | Pick random TMX maps with Random Map Challenge (RMC) and Random Map Survival (RMS) modes. |

## Installing from Releases

1. Download `TMNFPlanet-Core.zip` (or the full bundle) from the website or GitHub Releases.
2. Extract `dinput8.dll` into your `TrackMania Nations Forever` install folder (next to `TmForever.exe`). If you use TMLoader / Competition Patch, also copy `dinput8.dll` into `%LOCALAPPDATA%\TMLoader\database\TmForever\products\TmForever\2.12.0*\`.
3. Download any plugins you want and extract each plugin folder into `<GameDir>\TMNFPlanet\Plugins\`.
4. Launch TMNF and press `F3` to toggle the TMNFPlanet overlay (or `F4` to reposition HUD widgets).

## Building from Source

Requires Visual Studio 2022 (or Build Tools) with C++ x86 tools and Git:

```powershell
.\build.ps1
```

Outputs `build\x86-Release\dinput8.dll`.

To install into your local TMNF directory:

```powershell
.\install.ps1
```

(Pass `-GameDir "D:\Path\To\TrackMania Nations Forever"` if TMNF is not in the default Steam directory.)

To uninstall:

```powershell
.\uninstall.ps1
```

## Writing & Submitting a Plugin

See the full [Docs & API Reference](https://tmnfplanet.github.io/tmnfplanet/api.html), download [`as.predefined`](https://tmnfplanet.github.io/tmnfplanet/downloads/as.predefined) for VS Code AngelScript autocomplete, and read [CONTRIBUTING.md](CONTRIBUTING.md) to submit your plugin via Pull Request or the [Submit a Plugin](https://github.com/tmnfplanet/tmnfplanet/issues/new?template=submit-plugin.yml) form.

Create a folder inside `<GameDir>\TMNFPlanet\Plugins\MyPlugin\`:

`info.toml`:
```toml
[meta]
name = "My Plugin"
author = "You"
category = "Utilities"
version = "0.1.0"
description = "Example plugin."
```

`Main.as`:
```angelscript
void Main() {
    print("My Plugin loaded!");
}

void Render() {
    UI::DrawText(vec2(20, 20), "FPS: " + int(Game::GetFPS()), vec4(1, 1, 1, 1));
}
```
