#include "scripting/plugin_manager.h"

#include "core/logger.h"
#include "core/paths.h"
#include "scripting/script_engine.h"

#include <scriptbuilder/scriptbuilder.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace {

std::string Trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string Unquote(const std::string& s) {
    std::string t = Trim(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

} // namespace

namespace op {

PluginManager& PluginManager::Instance() {
    static PluginManager instance;
    return instance;
}

void PluginManager::ParseInfoToml(const std::filesystem::path& tomlPath, PluginInfo& info) {
    std::ifstream ifs(tomlPath);
    if (!ifs.is_open()) {
        return;
    }

    std::string line;
    while (std::getline(ifs, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == '[') {
            continue;
        }
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = Trim(trimmed.substr(0, eq));
        std::string val = Unquote(trimmed.substr(eq + 1));

        if (key == "name") info.name = val;
        else if (key == "author") info.author = val;
        else if (key == "category") info.category = val;
        else if (key == "version") info.version = val;
        else if (key == "description") info.description = val;
    }
}

void PluginManager::LoadEnabledStates() {
    if (statesLoaded_) return;
    statesLoaded_ = true;
    savedEnabledStates_.clear();

    std::ifstream ifs(Paths::PluginsStateFile());
    if (!ifs.is_open()) return;

    std::string line;
    while (std::getline(ifs, line)) {
        std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Trim(t.substr(0, eq));
        std::string val = Trim(t.substr(eq + 1));
        if (!key.empty()) {
            savedEnabledStates_[key] = (val != "0" && val != "false");
        }
    }
}

void PluginManager::SaveEnabledStates() const {
    std::ofstream ofs(Paths::PluginsStateFile(), std::ios::trunc);
    if (!ofs.is_open()) return;
    ofs << "# TMNFPlanet plugin enabled states (id=1|0)\n";
    for (const auto& [id, enabled] : savedEnabledStates_) {
        ofs << id << "=" << (enabled ? 1 : 0) << "\n";
    }
}

void PluginManager::LoadAllFromDirectory(const std::filesystem::path& pluginsDir) {
    LoadEnabledStates();
    pluginsDir_ = pluginsDir;
    std::error_code ec;
    if (!std::filesystem::exists(pluginsDir_, ec)) {
        std::filesystem::create_directories(pluginsDir_, ec);
        return;
    }

    for (const auto& entry : std::filesystem::directory_iterator(pluginsDir_, ec)) {
        if (entry.is_directory()) {
            std::string id = entry.path().filename().string();
            if (plugins_.find(id) == plugins_.end()) {
                LoadPlugin(entry.path());
            }
        }
    }
}

bool PluginManager::LoadPlugin(const std::filesystem::path& pluginDir) {
    std::string id = pluginDir.filename().string();
    UnloadPlugin(id);

    PluginRuntime rt;
    rt.info.id = id;
    rt.info.name = id;
    rt.info.directory = pluginDir;
    LoadEnabledStates();
    auto stateIt = savedEnabledStates_.find(id);
    if (stateIt != savedEnabledStates_.end()) {
        rt.info.enabled = stateIt->second;
    }

    auto tomlPath = pluginDir / "info.toml";
    if (std::filesystem::exists(tomlPath)) {
        ParseInfoToml(tomlPath, rt.info);
    }

    auto [it, inserted] = plugins_.emplace(id, std::move(rt));
    if (!CompilePlugin(it->second)) {
        return false;
    }

    if (it->second.info.enabled && it->second.fnMain) {
        it->second.mainCalled = true;
        CallVoid(it->second, it->second.fnMain);
    }
    return true;
}

bool PluginManager::CompilePlugin(PluginRuntime& plugin) {
    asIScriptEngine* engine = ScriptEngine::Instance().GetEngine();
    if (!engine) {
        plugin.info.lastError = "ScriptEngine not initialized.";
        return false;
    }

    ScriptEngine::Instance().ClearLastBuildErrors();
    ScriptEngine::Instance().SetActiveLogSource(plugin.info.name);

    // Collect all .as files in the plugin directory (recursive)
    std::vector<std::filesystem::path> scriptFiles;
    plugin.fileTimestamps.clear();

    std::error_code ec;
    auto tomlPath = plugin.info.directory / "info.toml";
    if (std::filesystem::exists(tomlPath, ec)) {
        plugin.fileTimestamps[tomlPath.string()] = std::filesystem::last_write_time(tomlPath, ec);
    }

    for (const auto& entry : std::filesystem::recursive_directory_iterator(plugin.info.directory, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".as") {
            scriptFiles.push_back(entry.path());
            plugin.fileTimestamps[entry.path().string()] = std::filesystem::last_write_time(entry.path(), ec);
        }
    }

    if (scriptFiles.empty()) {
        plugin.info.lastError = "No .as files found in plugin directory.";
        Logger::Instance().Warn("PluginManager", plugin.info.id + ": " + plugin.info.lastError);
        return false;
    }

    std::sort(scriptFiles.begin(), scriptFiles.end());

    CScriptBuilder builder;
    int r = builder.StartNewModule(engine, plugin.info.id.c_str());
    if (r < 0) {
        plugin.info.lastError = "StartNewModule failed.";
        return false;
    }

    for (const auto& f : scriptFiles) {
        r = builder.AddSectionFromFile(f.string().c_str());
        if (r < 0) {
            plugin.info.lastError = "Failed to read script file: " + f.filename().string();
            engine->DiscardModule(plugin.info.id.c_str());
            return false;
        }
    }

    r = builder.BuildModule();
    if (r < 0) {
        plugin.info.lastError = ScriptEngine::Instance().GetLastBuildErrors();
        if (plugin.info.lastError.empty()) {
            plugin.info.lastError = "AngelScript compilation failed.";
        }
        engine->DiscardModule(plugin.info.id.c_str());
        Logger::Instance().Error("PluginManager", "Failed to build plugin '" + plugin.info.name + "'.");
        return false;
    }

    plugin.module = engine->GetModule(plugin.info.id.c_str());
    plugin.fnMain            = plugin.module->GetFunctionByDecl("void Main()");
    plugin.fnUpdate          = plugin.module->GetFunctionByDecl("void Update(float)");
    plugin.fnRender          = plugin.module->GetFunctionByDecl("void Render()");
    plugin.fnRenderInterface = plugin.module->GetFunctionByDecl("void RenderInterface()");
    plugin.fnRenderMenu      = plugin.module->GetFunctionByDecl("void RenderMenu()");
    plugin.fnOnDisabled      = plugin.module->GetFunctionByDecl("void OnDisabled()");
    plugin.fnOnDestroyed     = plugin.module->GetFunctionByDecl("void OnDestroyed()");
    plugin.info.loaded = true;
    plugin.info.lastError.clear();

    Logger::Instance().Info(
        "PluginManager",
        "Loaded plugin '" + plugin.info.name + "' v" + plugin.info.version + " by " + plugin.info.author
    );
    return true;
}

void PluginManager::UnloadPlugin(const std::string& pluginId) {
    auto it = plugins_.find(pluginId);
    if (it == plugins_.end()) {
        return;
    }

    if (it->second.info.loaded && it->second.fnOnDestroyed) {
        CallVoid(it->second, it->second.fnOnDestroyed);
    }

    asIScriptEngine* engine = ScriptEngine::Instance().GetEngine();
    if (engine && it->second.module) {
        engine->DiscardModule(pluginId.c_str());
    }
    plugins_.erase(it);
}

bool PluginManager::ReloadPlugin(const std::string& pluginId) {
    auto it = plugins_.find(pluginId);
    if (it == plugins_.end()) {
        return false;
    }
    std::filesystem::path dir = it->second.info.directory;
    bool wasEnabled = it->second.info.enabled;
    UnloadPlugin(pluginId);
    bool ok = LoadPlugin(dir);
    auto it2 = plugins_.find(pluginId);
    if (it2 != plugins_.end()) {
        it2->second.info.enabled = wasEnabled;
    }
    return ok;
}

void PluginManager::UnloadAll() {
    auto ids = GetPluginIds();
    for (const auto& id : ids) {
        UnloadPlugin(id);
    }
}

void PluginManager::ReloadAll() {
    Logger::Instance().Info("PluginManager", "Reloading all plugins...");
    auto ids = GetPluginIds();
    for (const auto& id : ids) {
        ReloadPlugin(id);
    }
    if (!pluginsDir_.empty()) {
        LoadAllFromDirectory(pluginsDir_);
    }
}

void PluginManager::SetPluginEnabled(const std::string& pluginId, bool enabled) {
    auto it = plugins_.find(pluginId);
    if (it == plugins_.end()) return;
    if (it->second.info.enabled == enabled) return;

    it->second.info.enabled = enabled;
    savedEnabledStates_[pluginId] = enabled;
    SaveEnabledStates();

    if (!enabled && it->second.fnOnDisabled) {
        CallVoid(it->second, it->second.fnOnDisabled);
    } else if (enabled && it->second.info.loaded && !it->second.mainCalled && it->second.fnMain) {
        it->second.mainCalled = true;
        CallVoid(it->second, it->second.fnMain);
    }
}

bool PluginManager::HasPluginFilesChanged(const PluginRuntime& plugin) const {
    std::error_code ec;
    for (const auto& [pathStr, prevTime] : plugin.fileTimestamps) {
        if (!std::filesystem::exists(pathStr, ec)) {
            return true;
        }
        auto curTime = std::filesystem::last_write_time(pathStr, ec);
        if (!ec && curTime != prevTime) {
            return true;
        }
    }
    return false;
}

void PluginManager::TickHotReload(float dt) {
    if (!hotReloadEnabled_) {
        return;
    }
    hotReloadTimer_ += dt;
    if (hotReloadTimer_ < 0.5f) {
        return;
    }
    hotReloadTimer_ = 0.0f;

    std::vector<std::string> toReload;
    for (const auto& [id, plugin] : plugins_) {
        if (HasPluginFilesChanged(plugin)) {
            toReload.push_back(id);
        }
    }
    for (const auto& id : toReload) {
        Logger::Instance().Info("PluginManager", "Detected change in plugin '" + id + "', hot-reloading...");
        ReloadPlugin(id);
    }
}

void PluginManager::CallVoid(PluginRuntime& plugin, asIScriptFunction* fn) {
    if (!fn) return;
    asIScriptContext* ctx = ScriptEngine::Instance().AcquireContext();
    if (!ctx) return;

    ScriptEngine::Instance().SetActiveLogSource(plugin.info.name);
    ctx->Prepare(fn);
    int r = ctx->Execute();
    if (r == asEXECUTION_EXCEPTION) {
        std::string err = std::string("Runtime exception in ") + fn->GetName() + ": " + ctx->GetExceptionString();
        Logger::Instance().Error(plugin.info.name, err);
        plugin.info.lastError = err;
        plugin.info.enabled = false;
    }
    ScriptEngine::Instance().ReleaseContext(ctx);
}

void PluginManager::CallFloat(PluginRuntime& plugin, asIScriptFunction* fn, float arg) {
    if (!fn) return;
    asIScriptContext* ctx = ScriptEngine::Instance().AcquireContext();
    if (!ctx) return;

    ScriptEngine::Instance().SetActiveLogSource(plugin.info.name);
    ctx->Prepare(fn);
    ctx->SetArgFloat(0, arg);
    int r = ctx->Execute();
    if (r == asEXECUTION_EXCEPTION) {
        std::string err = std::string("Runtime exception in ") + fn->GetName() + ": " + ctx->GetExceptionString();
        Logger::Instance().Error(plugin.info.name, err);
        plugin.info.lastError = err;
        plugin.info.enabled = false;
    }
    ScriptEngine::Instance().ReleaseContext(ctx);
}

void PluginManager::UpdateAll(float dt) {
    for (auto& [id, plugin] : plugins_) {
        if (plugin.info.loaded && plugin.info.enabled && plugin.fnUpdate) {
            CallFloat(plugin, plugin.fnUpdate, dt);
        }
    }
}

void PluginManager::RenderAll() {
    for (auto& [id, plugin] : plugins_) {
        if (plugin.info.loaded && plugin.info.enabled && plugin.fnRender) {
            CallVoid(plugin, plugin.fnRender);
        }
    }
}

void PluginManager::RenderInterfaceAll() {
    for (auto& [id, plugin] : plugins_) {
        if (plugin.info.loaded && plugin.info.enabled && plugin.fnRenderInterface) {
            CallVoid(plugin, plugin.fnRenderInterface);
        }
    }
}

void PluginManager::RenderMenuAll() {
    for (auto& [id, plugin] : plugins_) {
        if (plugin.info.loaded && plugin.info.enabled && plugin.fnRenderMenu) {
            CallVoid(plugin, plugin.fnRenderMenu);
        }
    }
}

std::vector<std::string> PluginManager::GetPluginIds() const {
    std::vector<std::string> ids;
    ids.reserve(plugins_.size());
    for (const auto& [id, _] : plugins_) {
        ids.push_back(id);
    }
    return ids;
}

const PluginInfo* PluginManager::GetPluginInfo(const std::string& pluginId) const {
    auto it = plugins_.find(pluginId);
    if (it == plugins_.end()) return nullptr;
    return &it->second.info;
}

} // namespace op
