#include "core/paths.h"

#include <Windows.h>

namespace op {

std::filesystem::path Paths::gameDir_;
std::filesystem::path Paths::dataDir_;
std::filesystem::path Paths::pluginsDir_;
std::filesystem::path Paths::pluginDataDir_;
std::filesystem::path Paths::logFile_;
std::filesystem::path Paths::imguiIniFile_;
std::filesystem::path Paths::hudLayoutFile_;
std::filesystem::path Paths::pluginsStateFile_;

void Paths::Init(void* moduleHandle) {
    std::error_code ec;
    std::filesystem::path moduleDir;
    char buf[MAX_PATH] = {};
    if (GetModuleFileNameA(static_cast<HMODULE>(moduleHandle), buf, MAX_PATH) > 0) {
        moduleDir = std::filesystem::path(buf).parent_path();
    }
    std::filesystem::path cwdDir = std::filesystem::current_path(ec);

    // When launched via TMLoader (e.g. products/TmForever/2.12.0/TmForever.exe),
    // dinput8.dll lives next to the TMLoader EXE while CWD is the TMNF install folder
    // containing TMNFPlanet\Plugins. Reuse CWD so Steam and TMLoader share one config/plugins dir.
    if (!moduleDir.empty() && std::filesystem::is_directory(moduleDir / "TMNFPlanet" / "Plugins", ec)) {
        gameDir_ = moduleDir;
    } else if (!cwdDir.empty() && std::filesystem::is_directory(cwdDir / "TMNFPlanet" / "Plugins", ec)) {
        gameDir_ = cwdDir;
    } else if (!moduleDir.empty()) {
        gameDir_ = moduleDir;
    } else {
        gameDir_ = cwdDir;
    }

    dataDir_ = gameDir_ / "TMNFPlanet";
    pluginsDir_ = dataDir_ / "Plugins";
    pluginDataDir_ = dataDir_ / "PluginData";
    logFile_ = dataDir_ / "TMNFPlanet.log";
    imguiIniFile_ = dataDir_ / "imgui.ini";
    hudLayoutFile_ = dataDir_ / "hud_layout.ini";
    pluginsStateFile_ = dataDir_ / "plugins_state.ini";

    std::filesystem::create_directories(pluginsDir_, ec);
    std::filesystem::create_directories(pluginDataDir_, ec);
}

const std::filesystem::path& Paths::GameDir() { return gameDir_; }
const std::filesystem::path& Paths::DataDir() { return dataDir_; }
const std::filesystem::path& Paths::PluginsDir() { return pluginsDir_; }
const std::filesystem::path& Paths::PluginDataDir() { return pluginDataDir_; }
const std::filesystem::path& Paths::LogFile() { return logFile_; }
const std::filesystem::path& Paths::ImGuiIniFile() { return imguiIniFile_; }
const std::filesystem::path& Paths::HudLayoutFile() { return hudLayoutFile_; }
const std::filesystem::path& Paths::PluginsStateFile() { return pluginsStateFile_; }

} // namespace op
