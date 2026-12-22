#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace op {

struct VehicleHistorySample {
    float timeSec = 0.0f;
    float rot[9] = {};
    float pos[3] = {};
    float vel[3] = {};
    float angVel[3] = {};
    float localVel[3] = {};
    float rpm = 0.0f;
    float targetRpm = 0.0f;
    float clutchSlip = 1.0f;
    float frontSpeedMs = 0.0f;
    float smoothedSteer = 0.0f;
    int32_t isReverse = 0;
    int32_t gear = 0;
    int32_t isFreeWheeling = 0;
    float inputGas = 0.0f;
    float inputBrake = 0.0f;
    float inputSteer = 0.0f;
};

struct VehicleStateSnapshot {
    bool valid = false;
    float rot[9] = {};
    float pos[3] = {};
    float vel[3] = {};
    float angVel[3] = {};
    float localVel[3] = {};
    float rpm = 0.0f;
    float targetRpm = 0.0f;
    float clutchSlip = 1.0f;
    float frontSpeedMs = 0.0f;
    float smoothedSteer = 0.0f;
    int32_t isReverse = 0;
    int32_t gear = 0;
    int32_t isFreeWheeling = 0;
    float speedKmh = 0.0f;
    std::vector<VehicleHistorySample> preroll;
};

struct RunRewindSample {
    VehicleHistorySample state;
    int32_t raceTimeMs = 0;
    int32_t curCheckpoint = 0;
    float speedKmh = 0.0f;
};

struct GhostInfo {
    uint32_t ptr = 0;
    std::string nickname;
    std::string login;
    int32_t raceTimeMs = 0;
    int32_t nbRespawns = 0;
    int32_t stuntsScore = 0;
    int32_t eventsDurationMs = 0;
    bool isBest = false;
    bool isCurrent = false;
};

struct TelemetrySnapshot {
    bool inRace = false;
    bool inDialogs = false;

    // Speed & engine
    float speedKmh = 0.0f;
    float frontSpeedKmh = 0.0f;
    float sideSpeedKmh = 0.0f;
    int32_t displaySpeedKmh = 0;
    float rpm = 0.0f;
    int32_t gear = 0;
    bool isReverse = false;
    float turboTime = 0.0f;
    bool isTurbo = false;
    float turboRatio = 0.0f;
    bool isSliding = false;
    int32_t slideState = 0;
    bool isFreeWheeling = false;

    // Local velocity (m/s: x = side, y = up, z = forward) & wheel contact
    float localVelX = 0.0f;
    float localVelY = 0.0f;
    float localVelZ = 0.0f;
    int32_t wheelsOnGroundCount = 0;
    uint32_t wheelsOnGroundMask = 0;
    uint32_t wheelsSlippingMask = 0;
    int32_t wheelSurfaceIds[4] = {0, 0, 0, 0};

    // Vehicle inputs (CSceneVehicle)
    float inputGas = 0.0f;
    float inputBrake = 0.0f;
    float inputSteer = 0.0f;

    // Physics vectors (SHmsDynaState)
    float posX = 0.0f;
    float posY = 0.0f;
    float posZ = 0.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float velZ = 0.0f;

    // Race & player progress (CTrackManiaPlayerInfo / CTrackManiaRace)
    int32_t raceState = 0;
    int32_t raceTimeMs = 0;
    int32_t bestTimeMs = 0;
    int32_t curCheckpoint = 0;
    int32_t checkpointCount = 0;
    int32_t curLap = 0;
    int32_t lapCount = 0;
    int32_t nbRespawns = 0;

    // Medal times (CGameCtnChallengeParameters)
    int32_t authorTimeMs = 0;
    int32_t goldTimeMs = 0;
    int32_t silverTimeMs = 0;
    int32_t bronzeTimeMs = 0;
    int32_t authorScore = 0;

    // Ghosts (CTrackManiaRace::RaceGhosts / BestRaceGhost / CurrentRaceGhost)
    bool isBestGhostVisible = true;
    std::vector<GhostInfo> ghosts;

    // Names
    std::string mapName;
    std::string mapAuthor;
    std::string mapUid;
    std::string playerName;
    int32_t playerCount = 0;

    // Live engine pointers (for Memory Inspector & plugin scripting)
    uint32_t appPtr = 0;
    uint32_t playgroundPtr = 0;
    uint32_t playerPtr = 0;
    uint32_t playerInfoPtr = 0;
    uint32_t vehiclePtr = 0;
    uint32_t hmsItemPtr = 0;
    uint32_t zoneElemPtr = 0;
    uint32_t dynaPtr = 0;
    uint32_t dynaStatePtr = 0;
    uint32_t challengePtr = 0;
};

class TMNFState {
public:
    static TMNFState& Instance();

    void Init();
    void InstallSpectateHooks();
    void Shutdown();
    void Update(void* gameHwnd, float fps, float dt);

    uint32_t GetModuleBase() const { return moduleBase_; }
    uint32_t GetModuleSize() const { return moduleSize_; }
    uint32_t GetAppStaticAddress() const { return appStaticAddr_; }
    void SetAppStaticAddress(uint32_t addr) { appStaticAddr_ = addr; }

    int GetWindowWidth() const { return windowWidth_; }
    int GetWindowHeight() const { return windowHeight_; }
    float GetFPS() const { return fps_; }
    float GetDeltaTime() const { return dt_; }
    const std::string& GetWindowTitle() const { return windowTitle_; }
    const TelemetrySnapshot& GetTelemetry() const { return telemetry_; }

    bool SetBestGhostVisible(bool visible);
    const std::filesystem::path& GetTracksDir() const { return tracksDir_; }

    // Flying Respawns / practice save-state snapshots & TM2020-style preroll
    bool CaptureVehicleState(int32_t slot);
    bool RestoreVehicleState(int32_t slot, bool restorePos = true, bool restoreVel = true, bool restoreEngine = true);
    bool StartVehiclePreroll(int32_t slot, float durationSec = 1.0f, bool restorePos = true, bool restoreEngine = true);
    void CancelVehiclePreroll();
    bool IsVehiclePrerollActive() const { return prerollActive_; }
    float GetVehiclePrerollRemaining() const;
    float GetVehiclePrerollDuration() const { return prerollActive_ ? prerollDuration_ : 0.0f; }
    void ClearVehicleStates();
    bool HasVehicleState(int32_t slot) const;
    float GetVehicleStateSpeedKmh(int32_t slot) const;

    // Practice-mode finish blocker (prevents driving/saving real times when practice plugins are enabled)
    void MarkRunInvalidForFinish();
    bool IsRunInvalidForFinish() const { return runInvalidated_; }

    // Run Rewind / Resume-from-any-point practice recorder (tape 0 = current run, tape 1 = previous run)
    int32_t GetRewindSampleCount(int32_t tape) const;
    int32_t GetRewindSampleRaceTimeMs(int32_t tape, int32_t idx) const;
    float GetRewindSampleSpeedKmh(int32_t tape, int32_t idx) const;
    int32_t GetRewindSampleCheckpoint(int32_t tape, int32_t idx) const;
    int32_t FindRewindSampleByTimeMs(int32_t tape, int32_t targetTimeMs) const;
    bool RewindPreview(int32_t tape, int32_t sampleIdx);
    void RewindCancelPreview();
    bool IsRewindPreviewActive() const { return rewindPreviewActive_; }
    bool RewindResume(int32_t tape, int32_t sampleIdx, float prerollSec = 1.0f);
    void ClearRewindTapes();

    // Direct native map & replay/ghost loading (queued onto TMNF's main thread)
    bool LoadMapNow(const std::string& fullGbxPath);
    bool WatchReplay(const std::string& fullReplayPath);
    bool AddReplayGhost(const std::string& fullReplayPath, bool spectate = false);
    bool RemoveReplayGhost(const std::string& fullReplayPath);
    void ClearAddedGhosts();
    bool HasAddedGhost(const std::string& fullReplayPath) const;
    int GetAddedGhostCount() const;
    bool IsSpectatingGhost() const;
    std::string GetSpectatingGhostName() const;
    void StopSpectatingGhost(bool restartRun = true);
    bool SpectateGhostByIndex(int32_t idx);
    int32_t GetSpectatingGhostIndex() const;
    int32_t GetSpectatingGhostTimeMs() const;
    int32_t GetSpectatingGhostDurationMs() const;
    bool IsGhostScrubPaused() const;
    void SetGhostScrubPaused(bool paused);
    float GetGhostScrubSpeed() const;
    void SetGhostScrubSpeed(float speed);
    void SetGhostScrubTimeMs(int32_t timeMs);
    void StepGhostScrubMs(int32_t deltaMs);
    bool IsGhostScrubLoop() const;
    void SetGhostScrubLoop(bool loop);
    bool IsGhostScrubSyncAll() const;
    void SetGhostScrubSyncAll(bool syncAll);
    int32_t GetGhostCameraIndex() const;
    int32_t GetGhostCameraCount() const;
    bool SetGhostCameraIndex(int32_t idx);
    std::string GetLastLoaderStatus() const;

private:
    TMNFState() = default;
    void ProcessPendingActions(void* gameHwnd, uint32_t appPtr, uint32_t playgroundPtr, uint32_t playerPtr, uint32_t playerInfoPtr);

    enum class PendingActionKind {
        LoadMap,
        WatchReplay,
        AddGhost,
        RemoveGhost,
        ClearGhosts,
        StopSpectate,
        SpectateGhostIdx,
        SetCameraIdx
    };
    struct PendingAction {
        PendingActionKind kind;
        std::string path;
        bool flag = false;
        int32_t intArg = -1;
    };

    uint32_t moduleBase_ = 0;
    uint32_t moduleSize_ = 0;
    // Verified TmForever.exe 2.11.26 CGameApp/CTrackMania global singleton pointer RVA
    // (0x0096A2A4 -> 0x00D6A2A4 at default image base 0x00400000)
    uint32_t appStaticAddr_ = 0x00D6A2A4;

    int windowWidth_ = 1280;
    int windowHeight_ = 720;
    float fps_ = 60.0f;
    float dt_ = 0.016f;
    float smoothedRpm_ = 0.0f;
    std::string windowTitle_ = "TrackMania Nations Forever";
    std::filesystem::path tracksDir_;
    TelemetrySnapshot telemetry_{};
    bool ApplyVehicleSample(const VehicleHistorySample& sample, bool restorePos, bool restoreVel, bool restoreEngine, bool applyInputs, bool useNativeSetLocation = true);
    void RecordVehicleHistorySample();
    void RecordRewindTapeSample();
    void ArchiveCurrentRewindTape();
    const std::vector<RunRewindSample>* GetRewindTape(int32_t tape) const;
    void StepVehiclePreroll();
    void LogHandoverTraceSample(const char* tag, int32_t elapsedMs);
    void StepHandoverTrace();
    bool RefreshGhostInputEvents(uint32_t ghostPtr);
    void ClearGhostInputEventsCache();
    bool SampleSpectatedGhostTelemetry(uint32_t playgroundPtr, uint32_t ghostPtr, float dt);

    enum class GhostInputKind : uint8_t {
        Accelerate = 0,
        Brake = 1,
        SteerLeft = 2,
        SteerRight = 3,
        Steer = 4,
        Gas = 5,
        FinishLine = 6
    };
    struct GhostInputEvent {
        uint32_t timeMs = 0;
        GhostInputKind kind = GhostInputKind::Accelerate;
        uint32_t digitalVal = 0;
        float analogVal = 0.0f;
    };

    std::map<int32_t, VehicleStateSnapshot> savedStates_;
    std::deque<VehicleHistorySample> vehicleHistory_;
    double historyBaseQpcSec_ = 0.0;
    bool historyBaseInitialized_ = false;
    bool prerollActive_ = false;
    int32_t prerollSlot_ = -1;
    uint32_t prerollHmsItemPtr_ = 0;
    int32_t prerollCamResetFrames_ = 0;
    double prerollStartQpcSec_ = 0.0;
    float prerollStartOffsetSec_ = 0.0f;
    float prerollElapsedSec_ = 0.0f;
    float prerollDuration_ = 0.0f;
    bool prerollRestorePos_ = true;
    bool prerollRestoreEngine_ = true;
    bool handoverTraceActive_ = false;
    bool handoverSuppressWallHit_ = false;
    double handoverStartQpcSec_ = 0.0;
    size_t handoverNextMarkIdx_ = 0;
    bool runInvalidated_ = false;

    // Run Rewind tape recorder (current run + archived previous run on same map)
    std::vector<RunRewindSample> curRunTape_;
    std::vector<RunRewindSample> prevRunTape_;
    std::string rewindMapKey_;
    int32_t rewindLastRaceTimeMs_ = -1;
    double rewindLastRecordQpc_ = 0.0;
    bool rewindPreviewActive_ = false;
    uint32_t rewindPreviewHmsItemPtr_ = 0;

    mutable std::mutex actionMtx_;
    std::vector<PendingAction> pendingActions_;
    uint32_t lastGhostPlayground_ = 0;
    std::string lastGhostMapKey_;
    int32_t prevGhostRaceState_ = -1;
    uint32_t prevGhostGameTime_ = 0;
    bool forceGhostResync_ = false;
    bool abortPendingMapSwitch_ = false;
    std::vector<std::string> enabledGhostPaths_;
    std::map<std::string, std::vector<uint32_t>> addedGhosts_;

    // Live ghost spectating state
    bool isSpectatingGhost_ = false;
    std::string spectatingGhostPath_;
    std::string spectatingGhostName_;
    uint32_t spectatingGhostPtr_ = 0;
    uint32_t spectatingGhostMobilId_ = 0;
    uint32_t spectateGhostStartTime_ = 0;
    uint32_t spectateGhostDurationMs_ = 0;
    uint32_t spectateEnteredTick_ = 0;
    int32_t spectateStartRaceState_ = 0;
    int32_t spectateStartNbRespawns_ = 0;
    uint32_t spectateStartRaceTime_ = 0;
    uint32_t spectateLastGameTime_ = 0;
    bool spectatePrevDelDown_ = false;
    bool spectatePrevBackDown_ = false;
    bool spectatePrevRetDown_ = false;

    // Ghosts++ playback scrubber state
    bool ghostScrubPaused_ = false;
    float ghostScrubSpeed_ = 1.0f;
    double ghostScrubTimeMs_ = 0.0;
    bool ghostScrubLoop_ = true;
    bool ghostScrubSyncAll_ = true;
    bool ghostScrubNeedCamReset_ = false;

    // Cached CInputEventsStore events for the currently spectated ghost
    uint32_t cachedGhostEventsPtr_ = 0;
    uint32_t cachedGhostEventsDataPtr_ = 0;
    uint32_t cachedGhostEventsCount_ = 0;
    std::vector<GhostInputEvent> cachedGhostEvents_;

    std::string lastLoaderStatus_;
};

} // namespace op
