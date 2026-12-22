#pragma once

#include <filesystem>
#include <string>

namespace op {

class Paths {
public:
    static void Init(void* moduleHandle);

    static const std::filesystem::path& GameDir();
    static const std::filesystem::path& DataDir();
    static const std::filesystem::path& PluginsDir();
    static const std::filesystem::path& PluginDataDir();
    static const std::filesystem::path& LogFile();
    static const std::filesystem::path& ImGuiIniFile();
    static const std::filesystem::path& HudLayoutFile();
    static const std::filesystem::path& PluginsStateFile();

private:
    static std::filesystem::path gameDir_;
    static std::filesystem::path dataDir_;
    static std::filesystem::path pluginsDir_;
    static std::filesystem::path pluginDataDir_;
    static std::filesystem::path logFile_;
    static std::filesystem::path imguiIniFile_;
    static std::filesystem::path hudLayoutFile_;
    static std::filesystem::path pluginsStateFile_;
};

} // namespace op
