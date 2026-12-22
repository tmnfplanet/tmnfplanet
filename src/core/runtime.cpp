#include "core/runtime.h"

#include "core/logger.h"
#include "core/paths.h"
#include "game/tmnf_state.h"
#include "hooks/d3d9_hook.h"
#include "net/replay_bridge.h"
#include "scripting/plugin_manager.h"
#include "scripting/script_engine.h"
#include "ui/overlay.h"

#include <Windows.h>

namespace op {

Runtime& Runtime::Instance() {
    static Runtime instance;
    return instance;
}

void Runtime::Start(void* moduleHandle) {
    if (running_.exchange(true)) {
        return;
    }
    moduleHandle_ = moduleHandle;
    initThread_ = CreateThread(nullptr, 0, &Runtime::InitThreadProc, this, 0, nullptr);
}

void Runtime::Shutdown() {
    if (!running_.exchange(false)) {
        return;
    }

    if (initThread_) {
        WaitForSingleObject(static_cast<HANDLE>(initThread_), 3000);
        CloseHandle(static_cast<HANDLE>(initThread_));
        initThread_ = nullptr;
    }

    if (initialized_.exchange(false)) {
        Logger::Instance().Info("Core", "Shutting down TMNFPlanet...");
        ReplayBridge::Instance().Shutdown();
        PluginManager::Instance().UnloadAll();
        ScriptEngine::Instance().Shutdown();
        TMNFState::Instance().Shutdown();
        D3D9Hook::Instance().Shutdown();
        Overlay::Instance().Shutdown();
        Logger::Instance().Shutdown();
    }
}

unsigned long __stdcall Runtime::InitThreadProc(void* param) {
    auto* self = static_cast<Runtime*>(param);
    self->InitInternal();
    return 0;
}

void Runtime::InitInternal() {
    Paths::Init(moduleHandle_);
    Logger::Instance().Init(Paths::LogFile().string());
    Logger::Instance().Info("Core", std::string("TMNFPlanet v") + TMNFPLANET_VERSION + " initializing...");
    Logger::Instance().Info("Core", "Game directory: " + Paths::GameDir().string());
    Logger::Instance().Info("Core", "Plugins directory: " + Paths::PluginsDir().string());

    TMNFState::Instance().Init();
    ReplayBridge::Instance().Start();

    if (!ScriptEngine::Instance().Init()) {
        Logger::Instance().Error("Core", "Failed to initialize AngelScript engine.");
    } else {
        PluginManager::Instance().LoadAllFromDirectory(Paths::PluginsDir());
    }

    if (!D3D9Hook::Instance().Init()) {
        Logger::Instance().Error("Core", "Failed to initialize Direct3D 9 hook.");
    } else {
        TMNFState::Instance().InstallSpectateHooks();
        Logger::Instance().Info("Core", "Direct3D 9 hook installed. Press F3 in-game to toggle overlay.");
    }

    initialized_.store(true);
}

void Runtime::OnFrame(void* d3dDevice, void* gameHwnd) {
    if (!running_.load()) {
        return;
    }

    LARGE_INTEGER freq{};
    LARGE_INTEGER now{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);

    if (lastFrameTicks_ != 0 && freq.QuadPart > 0) {
        double dt = static_cast<double>(now.QuadPart - lastFrameTicks_) / static_cast<double>(freq.QuadPart);
        if (dt > 0.0 && dt < 1.0) {
            deltaTime_ = static_cast<float>(dt);
            float instantFps = static_cast<float>(1.0 / dt);
            fps_ = fps_ * 0.9f + instantFps * 0.1f;
        }
    }
    lastFrameTicks_ = static_cast<uint64_t>(now.QuadPart);

    // Update live TMNF state & hot-reload watcher
    TMNFState::Instance().Update(gameHwnd, fps_, deltaTime_);
    PluginManager::Instance().TickHotReload(deltaTime_);
    PluginManager::Instance().UpdateAll(deltaTime_);

    // Render ImGui overlay & plugin UI
    Overlay::Instance().RenderFrame(d3dDevice, gameHwnd);
}

} // namespace op
