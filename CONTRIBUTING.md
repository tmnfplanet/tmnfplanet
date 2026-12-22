# Contributing & Submitting Plugins to TMNFPlanet

Community plugins are welcome! Once a plugin is merged into `plugins/`, GitHub Actions automatically packages it and publishes it to the [TMNFPlanet Plugins Directory](https://tmnfplanet.github.io/tmnfplanet/plugins.html).

- **Full API Reference & Starter Recipes**: https://tmnfplanet.github.io/tmnfplanet/api.html
- **VS Code Autocomplete (`as.predefined`)**: https://tmnfplanet.github.io/tmnfplanet/downloads/as.predefined

## Two Ways to Submit a Plugin

1. **Pull Request (Fastest):** Fork this repository, add your plugin under `plugins/<YourPluginId>/`, and open a Pull Request. Automated checks will validate your `info.toml` and files.
2. **Issue Form (No Git required):** Open a [Plugin Submission Issue](https://github.com/tmnfplanet/tmnfplanet/issues/new?template=submit-plugin.yml) with a link to your plugin source or `.zip`.

Want a plugin built? Use the [Request a Plugin](https://github.com/tmnfplanet/tmnfplanet/issues/new?template=request-plugin.yml) form.

## Plugin Folder Structure

Create a folder under `plugins/<PluginId>/` (letters, numbers, `_`, or `-` only):

```text
plugins/
  MyPlugin/
    info.toml
    Main.as
```

### Required `info.toml`

```toml
[meta]
name = "My Plugin"
author = "YourUsername"
category = "HUD"
version = "0.1.0"
description = "Short one-sentence description shown on the Plugins page."
```

- Supported categories: `HUD`, `Maps`, `Records`, `Replays`, `Stats`, `Utilities`, `Fun`, `Developer`.
- Only text/script files (`.as`, `.toml`, `.txt`, `.md`, `.json`, `.ini`) are allowed in `plugins/`. Executables and binaries (`.exe`, `.dll`, etc.) are rejected.

### Lifecycle Callbacks in `.as`

```angelscript
void Main() {}               // Called once when loaded
void Update(float dt) {}     // Called every frame with delta seconds
void Render() {}             // Called every frame (draw HUDs here)
void RenderInterface() {}    // Called only while F3 overlay is open
void RenderMenu() {}         // Adds items under the F3 Plugins menu
void OnDisabled() {}         // Called when disabled in Plugin Manager
void OnDestroyed() {}        // Called on unload / reload
```

### Quick Guidelines

- **Vanilla physics integrity**: Public plugins must not alter vehicle physics, inputs, or game speed.
- **Race-only HUDs**: Default driving HUDs to hide when `!Game::IsInRace()`, while still rendering during `F4` HUD Edit Mode (`UI::IsHudEditMode()`).
- **Movable HUDs**: Register HUD widgets with `UI::HudWidget(id, defaultPos, size)` so players can reposition them with `F4`.
- **Persistence**: Save plugin settings/data under `TMNFPlanet\PluginData\` using `IO::ReadText` / `IO::WriteText` and sanitize map names with `IO::SanitizeFilename`.
- **Test locally**: Copy your folder into `<GameDir>\TMNFPlanet\Plugins\` and check `<GameDir>\TMNFPlanet\TMNFPlanet.log` for any compile errors.

### Local Validation

Before opening a Pull Request, you can validate all plugins with:

```powershell
python scripts/package_plugins.py --validate
```
