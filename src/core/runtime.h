#pragma once

#include <atomic>
#include <cstdint>

namespace op {

class Runtime {
public:
    static Runtime& Instance();

    void Start(void* moduleHandle);
    void Shutdown();

    bool IsRunning() const { return running_.load(); }
    float GetDeltaTime() const { return deltaTime_; }
    float GetFPS() const { return fps_; }

    void OnFrame(void* d3dDevice, void* gameHwnd);

private:
    Runtime() = default;
    static unsigned long __stdcall InitThreadProc(void* param);
    void InitInternal();

    void* moduleHandle_ = nullptr;
    void* initThread_ = nullptr;
    std::atomic<bool> running_{false};
    std::atomic<bool> initialized_{false};

    uint64_t lastFrameTicks_ = 0;
    float deltaTime_ = 0.016f;
    float fps_ = 60.0f;
};

} // namespace op
