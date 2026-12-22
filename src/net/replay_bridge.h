#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace op {

struct FoundReplayInfo {
    bool found = false;
    std::filesystem::path fullPath;
    std::string filename;
    int32_t timeMs = 0;
    bool validable = false;
};

class ReplayBridge {
public:
    static constexpr uint16_t kDefaultPort = 27182;

    static ReplayBridge& Instance();

    bool Start();
    void Shutdown();

    bool IsRunning() const { return running_.load(); }
    uint16_t GetPort() const { return kDefaultPort; }
    bool IsExtensionConnected() const;
    std::string GetPairingToken() const;
    std::string GetTmxUser() const;

    // Scans Documents\TrackMania\Tracks\Replays\Autosaves (and My Replays) for the best matching .Replay.gbx
    FoundReplayInfo FindReplayForMapUid(const std::string& mapUid) const;

    // Queues a replay upload job for the paired browser extension. Returns jobId (>0) or 0 on error.
    int QueueUpload(int trackId, const std::string& mapUid, const std::string& mapName);

    bool HasActiveJob() const;
    int GetResultSeq() const;
    bool GetLastResultOk() const;
    bool GetLastResultNeedsLogin() const;
    int GetLastResultTrackId() const;
    std::string GetLastMessage() const;

private:
    ReplayBridge() = default;

    struct BridgeJob {
        int id = 0;
        int trackId = 0;
        std::string mapUid;
        std::string mapName;
        std::string filename;
        int32_t timeMs = 0;
        std::vector<uint8_t> bytes;
        bool dispatched = false;
        std::chrono::steady_clock::time_point createdAt{};
        std::chrono::steady_clock::time_point dispatchedAt{};
    };

    void LoadOrGenerateToken();
    static unsigned long __stdcall ServerThreadProc(void* param);
    void ServerLoop();
    void HandleClientSocket(uintptr_t clientSock);

    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
    void* serverThread_ = nullptr;
    uintptr_t listenSock_ = ~static_cast<uintptr_t>(0);

    mutable std::mutex mtx_;
    std::string token_;
    std::string tmxUser_;
    bool hasEverPinged_ = false;
    std::chrono::steady_clock::time_point lastPingTime_{};

    int nextJobId_ = 1;
    bool hasJob_ = false;
    BridgeJob activeJob_{};

    int resultSeq_ = 0;
    bool lastResultOk_ = false;
    bool lastResultNeedsLogin_ = false;
    int lastResultTrackId_ = 0;
    std::string lastMessage_;
};

} // namespace op
