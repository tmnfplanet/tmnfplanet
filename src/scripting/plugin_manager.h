#pragma once

#include <angelscript.h>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace op {

struct PluginInfo {
    std::string id;
    std::string name;
    std::string author = "Unknown";
    std::string category = "General";
    std::string version = "0.1.0";
    std::string description;
    std::filesystem::path directory;
    bool enabled = true;
    bool loaded = false;
    std::string lastError;
};

struct PluginRuntime {
    PluginInfo info;
    asIScriptModule* module = nullptr;
    asIScriptFunction* fnMain = nullptr;
    asIScriptFunction* fnUpdate = nullptr;
    asIScriptFunction* fnRender = nullptr;
    asIScriptFunction* fnRenderInterface = nullptr;
    asIScriptFunction* fnRenderMenu = nullptr;
    asIScriptFunction* fnOnDisabled = nullptr;
    asIScriptFunction* fnOnDestroyed = nullptr;
    bool mainCalled = false;
    std::map<std::string, std::filesystem::file_time_type> fileTimestamps;
};

class PluginManager {
public:
    static PluginManager& Instance();

    void LoadAllFromDirectory(const std::filesystem::path& pluginsDir);
    void UnloadAll();
    void ReloadAll();

    bool LoadPlugin(const std::filesystem::path& pluginDir);
    bool ReloadPlugin(const std::string& pluginId);
    void UnloadPlugin(const std::string& pluginId);

    void SetPluginEnabled(const std::string& pluginId, bool enabled);
    bool IsHotReloadEnabled() const { return hotReloadEnabled_; }
    void SetHotReloadEnabled(bool enabled) { hotReloadEnabled_ = enabled; }

    void TickHotReload(float dt);
    void UpdateAll(float dt);
    void RenderAll();
    void RenderInterfaceAll();
    void RenderMenuAll();

    std::vector<std::string> GetPluginIds() const;
    const PluginInfo* GetPluginInfo(const std::string& pluginId) const;

private:
    PluginManager() = default;

    static void ParseInfoToml(const std::filesystem::path& tomlPath, PluginInfo& info);
    bool CompilePlugin(PluginRuntime& plugin);
    void CallVoid(PluginRuntime& plugin, asIScriptFunction* fn);
    void CallFloat(PluginRuntime& plugin, asIScriptFunction* fn, float arg);
    bool HasPluginFilesChanged(const PluginRuntime& plugin) const;
    void LoadEnabledStates();
    void SaveEnabledStates() const;

    std::filesystem::path pluginsDir_;
    std::map<std::string, PluginRuntime> plugins_;
    std::map<std::string, bool> savedEnabledStates_;
    bool statesLoaded_ = false;
    bool hotReloadEnabled_ = true;
    float hotReloadTimer_ = 0.0f;
};

} // namespace op
