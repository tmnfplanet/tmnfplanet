#include "scripting/bindings.h"

#include "game/memory.h"
#include "game/tmnf_state.h"

#include <Windows.h>
#include <cstdint>
#include <string>

namespace {

using op::script::Vec2;
using op::script::Vec3;

float Game_GetFPS() { return op::TMNFState::Instance().GetFPS(); }
float Game_GetDeltaTime() { return op::TMNFState::Instance().GetDeltaTime(); }

Vec2 Game_GetWindowSize() {
    auto& st = op::TMNFState::Instance();
    return Vec2{static_cast<float>(st.GetWindowWidth()), static_cast<float>(st.GetWindowHeight())};
}

std::string Game_GetWindowTitle() {
    return op::TMNFState::Instance().GetWindowTitle();
}

bool Game_IsInRace() { return op::TMNFState::Instance().GetTelemetry().inRace; }
bool Game_IsInDialogs() { return op::TMNFState::Instance().GetTelemetry().inDialogs; }
float Game_GetSpeedKmh() { return op::TMNFState::Instance().GetTelemetry().speedKmh; }
float Game_GetFrontSpeedKmh() { return op::TMNFState::Instance().GetTelemetry().frontSpeedKmh; }
float Game_GetSideSpeedKmh() { return op::TMNFState::Instance().GetTelemetry().sideSpeedKmh; }
int32_t Game_GetDisplaySpeedKmh() { return op::TMNFState::Instance().GetTelemetry().displaySpeedKmh; }
float Game_GetRPM() { return op::TMNFState::Instance().GetTelemetry().rpm; }
int32_t Game_GetGear() { return op::TMNFState::Instance().GetTelemetry().gear; }
bool Game_IsReverse() { return op::TMNFState::Instance().GetTelemetry().isReverse; }
bool Game_IsTurbo() { return op::TMNFState::Instance().GetTelemetry().isTurbo; }
float Game_GetTurboRatio() { return op::TMNFState::Instance().GetTelemetry().turboRatio; }
bool Game_IsSliding() { return op::TMNFState::Instance().GetTelemetry().isSliding; }
int32_t Game_GetSlideState() { return op::TMNFState::Instance().GetTelemetry().slideState; }
bool Game_IsFreeWheeling() { return op::TMNFState::Instance().GetTelemetry().isFreeWheeling; }

Vec3 Game_GetLocalVelocity() {
    const auto& tel = op::TMNFState::Instance().GetTelemetry();
    return Vec3{tel.localVelX, tel.localVelY, tel.localVelZ};
}

int32_t Game_GetWheelsOnGroundCount() { return op::TMNFState::Instance().GetTelemetry().wheelsOnGroundCount; }
uint32_t Game_GetWheelsOnGroundMask() { return op::TMNFState::Instance().GetTelemetry().wheelsOnGroundMask; }
uint32_t Game_GetWheelsSlippingMask() { return op::TMNFState::Instance().GetTelemetry().wheelsSlippingMask; }

bool Game_IsWheelOnGround(int32_t idx) {
    if (idx < 0 || idx >= 4) return false;
    return (op::TMNFState::Instance().GetTelemetry().wheelsOnGroundMask & (1u << idx)) != 0;
}

bool Game_IsWheelSlipping(int32_t idx) {
    if (idx < 0 || idx >= 4) return false;
    return (op::TMNFState::Instance().GetTelemetry().wheelsSlippingMask & (1u << idx)) != 0;
}

int32_t Game_GetWheelSurfaceId(int32_t idx) {
    if (idx < 0 || idx >= 4) return 0;
    return op::TMNFState::Instance().GetTelemetry().wheelSurfaceIds[idx];
}

float Game_GetInputGas() { return op::TMNFState::Instance().GetTelemetry().inputGas; }
float Game_GetInputBrake() { return op::TMNFState::Instance().GetTelemetry().inputBrake; }
float Game_GetInputSteer() { return op::TMNFState::Instance().GetTelemetry().inputSteer; }

Vec3 Game_GetPosition() {
    const auto& tel = op::TMNFState::Instance().GetTelemetry();
    return Vec3{tel.posX, tel.posY, tel.posZ};
}

Vec3 Game_GetVelocity() {
    const auto& tel = op::TMNFState::Instance().GetTelemetry();
    return Vec3{tel.velX, tel.velY, tel.velZ};
}

int32_t Game_GetRaceState() { return op::TMNFState::Instance().GetTelemetry().raceState; }
int32_t Game_GetRaceTime() { return op::TMNFState::Instance().GetTelemetry().raceTimeMs; }
int32_t Game_GetBestTime() { return op::TMNFState::Instance().GetTelemetry().bestTimeMs; }
int32_t Game_GetCurrentCheckpoint() { return op::TMNFState::Instance().GetTelemetry().curCheckpoint; }
int32_t Game_GetCheckpointCount() { return op::TMNFState::Instance().GetTelemetry().checkpointCount; }
int32_t Game_GetCurrentLap() { return op::TMNFState::Instance().GetTelemetry().curLap; }
int32_t Game_GetLapCount() { return op::TMNFState::Instance().GetTelemetry().lapCount; }
int32_t Game_GetRespawnCount() { return op::TMNFState::Instance().GetTelemetry().nbRespawns; }

int32_t Game_GetAuthorTime() { return op::TMNFState::Instance().GetTelemetry().authorTimeMs; }
int32_t Game_GetGoldTime() { return op::TMNFState::Instance().GetTelemetry().goldTimeMs; }
int32_t Game_GetSilverTime() { return op::TMNFState::Instance().GetTelemetry().silverTimeMs; }
int32_t Game_GetBronzeTime() { return op::TMNFState::Instance().GetTelemetry().bronzeTimeMs; }
int32_t Game_GetAuthorScore() { return op::TMNFState::Instance().GetTelemetry().authorScore; }

int32_t Game_GetGhostCount() {
    return static_cast<int32_t>(op::TMNFState::Instance().GetTelemetry().ghosts.size());
}

std::string Game_GetGhostName(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return "";
    return g[static_cast<size_t>(idx)].nickname;
}

std::string Game_GetGhostLogin(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return "";
    return g[static_cast<size_t>(idx)].login;
}

int32_t Game_GetGhostTime(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return 0;
    return g[static_cast<size_t>(idx)].raceTimeMs;
}

int32_t Game_GetGhostRespawns(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return 0;
    return g[static_cast<size_t>(idx)].nbRespawns;
}

int32_t Game_GetGhostStunts(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return 0;
    return g[static_cast<size_t>(idx)].stuntsScore;
}

bool Game_GetGhostIsBest(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return false;
    return g[static_cast<size_t>(idx)].isBest;
}

bool Game_GetGhostIsCurrent(int32_t idx) {
    const auto& g = op::TMNFState::Instance().GetTelemetry().ghosts;
    if (idx < 0 || static_cast<size_t>(idx) >= g.size()) return false;
    return g[static_cast<size_t>(idx)].isCurrent;
}

bool Game_IsBestGhostVisible() { return op::TMNFState::Instance().GetTelemetry().isBestGhostVisible; }
bool Game_SetBestGhostVisible(bool visible) { return op::TMNFState::Instance().SetBestGhostVisible(visible); }
std::string Game_GetTracksDir() { return op::TMNFState::Instance().GetTracksDir().string(); }

std::string Game_GetMapName() { return op::TMNFState::Instance().GetTelemetry().mapName; }
std::string Game_GetMapAuthor() { return op::TMNFState::Instance().GetTelemetry().mapAuthor; }
std::string Game_GetMapUid() { return op::TMNFState::Instance().GetTelemetry().mapUid; }
std::string Game_GetPlayerName() { return op::TMNFState::Instance().GetTelemetry().playerName; }
int32_t Game_GetPlayerCount() { return op::TMNFState::Instance().GetTelemetry().playerCount; }

bool Game_CaptureVehicleState(int32_t slot) { return op::TMNFState::Instance().CaptureVehicleState(slot); }
bool Game_RestoreVehicleState(int32_t slot, bool restorePos, bool restoreVel, bool restoreEngine) {
    return op::TMNFState::Instance().RestoreVehicleState(slot, restorePos, restoreVel, restoreEngine);
}
bool Game_StartVehiclePreroll(int32_t slot, float durationSec, bool restorePos, bool restoreEngine) {
    return op::TMNFState::Instance().StartVehiclePreroll(slot, durationSec, restorePos, restoreEngine);
}
void Game_CancelVehiclePreroll() { op::TMNFState::Instance().CancelVehiclePreroll(); }
bool Game_IsVehiclePrerollActive() { return op::TMNFState::Instance().IsVehiclePrerollActive(); }
float Game_GetVehiclePrerollRemaining() { return op::TMNFState::Instance().GetVehiclePrerollRemaining(); }
float Game_GetVehiclePrerollDuration() { return op::TMNFState::Instance().GetVehiclePrerollDuration(); }
void Game_ClearVehicleStates() { op::TMNFState::Instance().ClearVehicleStates(); }
bool Game_HasVehicleState(int32_t slot) { return op::TMNFState::Instance().HasVehicleState(slot); }
float Game_GetVehicleStateSpeedKmh(int32_t slot) { return op::TMNFState::Instance().GetVehicleStateSpeedKmh(slot); }
void Game_MarkRunInvalidForFinish() { op::TMNFState::Instance().MarkRunInvalidForFinish(); }
bool Game_IsRunInvalidForFinish() { return op::TMNFState::Instance().IsRunInvalidForFinish(); }

int32_t Game_GetRewindSampleCount(int32_t tape) { return op::TMNFState::Instance().GetRewindSampleCount(tape); }
int32_t Game_GetRewindSampleRaceTimeMs(int32_t tape, int32_t idx) { return op::TMNFState::Instance().GetRewindSampleRaceTimeMs(tape, idx); }
float Game_GetRewindSampleSpeedKmh(int32_t tape, int32_t idx) { return op::TMNFState::Instance().GetRewindSampleSpeedKmh(tape, idx); }
int32_t Game_GetRewindSampleCheckpoint(int32_t tape, int32_t idx) { return op::TMNFState::Instance().GetRewindSampleCheckpoint(tape, idx); }
int32_t Game_FindRewindSampleByTimeMs(int32_t tape, int32_t targetTimeMs) { return op::TMNFState::Instance().FindRewindSampleByTimeMs(tape, targetTimeMs); }
bool Game_RewindPreview(int32_t tape, int32_t sampleIdx) { return op::TMNFState::Instance().RewindPreview(tape, sampleIdx); }
void Game_RewindCancelPreview() { op::TMNFState::Instance().RewindCancelPreview(); }
bool Game_IsRewindPreviewActive() { return op::TMNFState::Instance().IsRewindPreviewActive(); }
bool Game_RewindResume(int32_t tape, int32_t sampleIdx, float prerollSec) { return op::TMNFState::Instance().RewindResume(tape, sampleIdx, prerollSec); }
void Game_ClearRewindTapes() { op::TMNFState::Instance().ClearRewindTapes(); }

bool Game_LoadMapNow(const std::string& path) { return op::TMNFState::Instance().LoadMapNow(path); }
bool Game_WatchReplay(const std::string& path) { return op::TMNFState::Instance().WatchReplay(path); }
bool Game_AddReplayGhost(const std::string& path, bool spectate) { return op::TMNFState::Instance().AddReplayGhost(path, spectate); }
bool Game_RemoveReplayGhost(const std::string& path) { return op::TMNFState::Instance().RemoveReplayGhost(path); }
void Game_ClearAddedGhosts() { op::TMNFState::Instance().ClearAddedGhosts(); }
bool Game_HasAddedGhost(const std::string& path) { return op::TMNFState::Instance().HasAddedGhost(path); }
int32_t Game_GetAddedGhostCount() { return op::TMNFState::Instance().GetAddedGhostCount(); }
bool Game_IsSpectatingGhost() { return op::TMNFState::Instance().IsSpectatingGhost(); }
std::string Game_GetSpectatingGhostName() { return op::TMNFState::Instance().GetSpectatingGhostName(); }
void Game_StopSpectatingGhost(bool restartRun) { op::TMNFState::Instance().StopSpectatingGhost(restartRun); }
bool Game_SpectateGhost(int32_t idx) { return op::TMNFState::Instance().SpectateGhostByIndex(idx); }
int32_t Game_GetSpectatingGhostIndex() { return op::TMNFState::Instance().GetSpectatingGhostIndex(); }
int32_t Game_GetSpectatingGhostTimeMs() { return op::TMNFState::Instance().GetSpectatingGhostTimeMs(); }
int32_t Game_GetSpectatingGhostDurationMs() { return op::TMNFState::Instance().GetSpectatingGhostDurationMs(); }
bool Game_IsGhostScrubPaused() { return op::TMNFState::Instance().IsGhostScrubPaused(); }
void Game_SetGhostScrubPaused(bool paused) { op::TMNFState::Instance().SetGhostScrubPaused(paused); }
float Game_GetGhostScrubSpeed() { return op::TMNFState::Instance().GetGhostScrubSpeed(); }
void Game_SetGhostScrubSpeed(float speed) { op::TMNFState::Instance().SetGhostScrubSpeed(speed); }
void Game_SetGhostScrubTimeMs(int32_t timeMs) { op::TMNFState::Instance().SetGhostScrubTimeMs(timeMs); }
void Game_StepGhostScrubMs(int32_t deltaMs) { op::TMNFState::Instance().StepGhostScrubMs(deltaMs); }
bool Game_IsGhostScrubLoop() { return op::TMNFState::Instance().IsGhostScrubLoop(); }
void Game_SetGhostScrubLoop(bool loop) { op::TMNFState::Instance().SetGhostScrubLoop(loop); }
bool Game_IsGhostScrubSyncAll() { return op::TMNFState::Instance().IsGhostScrubSyncAll(); }
void Game_SetGhostScrubSyncAll(bool syncAll) { op::TMNFState::Instance().SetGhostScrubSyncAll(syncAll); }
int32_t Game_GetGhostCameraIndex() { return op::TMNFState::Instance().GetGhostCameraIndex(); }
int32_t Game_GetGhostCameraCount() { return op::TMNFState::Instance().GetGhostCameraCount(); }
bool Game_SetGhostCameraIndex(int32_t idx) { return op::TMNFState::Instance().SetGhostCameraIndex(idx); }
std::string Game_GetLastLoaderStatus() { return op::TMNFState::Instance().GetLastLoaderStatus(); }

bool Input_IsKeyDown(int32_t vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool Input_WasKeyPressed(int32_t vk) {
    return (GetAsyncKeyState(vk) & 0x0001) != 0;
}

uint32_t Game_GetAppPtr() { return op::TMNFState::Instance().GetTelemetry().appPtr; }
uint32_t Game_GetPlaygroundPtr() { return op::TMNFState::Instance().GetTelemetry().playgroundPtr; }
uint32_t Game_GetPlayerPtr() { return op::TMNFState::Instance().GetTelemetry().playerPtr; }
uint32_t Game_GetPlayerInfoPtr() { return op::TMNFState::Instance().GetTelemetry().playerInfoPtr; }
uint32_t Game_GetVehiclePtr() { return op::TMNFState::Instance().GetTelemetry().vehiclePtr; }

uint32_t Mem_GetModuleBase() { return op::mem::GetMainModuleBase(); }

uint32_t Mem_ReadUInt32(uint32_t addr) {
    uint32_t val = 0;
    op::mem::ReadUInt32(addr, val);
    return val;
}

int32_t Mem_ReadInt32(uint32_t addr) {
    int32_t val = 0;
    op::mem::ReadInt32(addr, val);
    return val;
}

float Mem_ReadFloat(uint32_t addr) {
    float val = 0.0f;
    op::mem::ReadFloat(addr, val);
    return val;
}

std::string Mem_ReadString(uint32_t addr) {
    return op::mem::ReadCString(addr, 256);
}

std::string Mem_ReadWideString(uint32_t addr) {
    return op::mem::ReadWStringAsUtf8(addr, 256);
}

uint32_t Mem_FindPattern(const std::string& pattern) {
    return op::mem::FindPattern(pattern);
}

} // namespace

namespace op::script {

void RegisterGameBindings(asIScriptEngine* engine) {
    engine->SetDefaultNamespace("Game");
    engine->RegisterGlobalFunction("float GetFPS()", asFUNCTION(Game_GetFPS), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetDeltaTime()", asFUNCTION(Game_GetDeltaTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec2 GetWindowSize()", asFUNCTION(Game_GetWindowSize), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetWindowTitle()", asFUNCTION(Game_GetWindowTitle), asCALL_CDECL);

    engine->RegisterGlobalFunction("bool IsInRace()", asFUNCTION(Game_IsInRace), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsInDialogs()", asFUNCTION(Game_IsInDialogs), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetSpeedKmh()", asFUNCTION(Game_GetSpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetFrontSpeedKmh()", asFUNCTION(Game_GetFrontSpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetSideSpeedKmh()", asFUNCTION(Game_GetSideSpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetDisplaySpeedKmh()", asFUNCTION(Game_GetDisplaySpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetRPM()", asFUNCTION(Game_GetRPM), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGear()", asFUNCTION(Game_GetGear), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsReverse()", asFUNCTION(Game_IsReverse), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsTurbo()", asFUNCTION(Game_IsTurbo), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetTurboRatio()", asFUNCTION(Game_GetTurboRatio), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsSliding()", asFUNCTION(Game_IsSliding), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetSlideState()", asFUNCTION(Game_GetSlideState), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsFreeWheeling()", asFUNCTION(Game_IsFreeWheeling), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec3 GetLocalVelocity()", asFUNCTION(Game_GetLocalVelocity), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetWheelsOnGroundCount()", asFUNCTION(Game_GetWheelsOnGroundCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetWheelsOnGroundMask()", asFUNCTION(Game_GetWheelsOnGroundMask), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetWheelsSlippingMask()", asFUNCTION(Game_GetWheelsSlippingMask), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsWheelOnGround(int)", asFUNCTION(Game_IsWheelOnGround), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsWheelSlipping(int)", asFUNCTION(Game_IsWheelSlipping), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetWheelSurfaceId(int)", asFUNCTION(Game_GetWheelSurfaceId), asCALL_CDECL);

    engine->RegisterGlobalFunction("float GetInputGas()", asFUNCTION(Game_GetInputGas), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetInputBrake()", asFUNCTION(Game_GetInputBrake), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetInputSteer()", asFUNCTION(Game_GetInputSteer), asCALL_CDECL);

    engine->RegisterGlobalFunction("vec3 GetPosition()", asFUNCTION(Game_GetPosition), asCALL_CDECL);
    engine->RegisterGlobalFunction("vec3 GetVelocity()", asFUNCTION(Game_GetVelocity), asCALL_CDECL);

    engine->RegisterGlobalFunction("int GetRaceState()", asFUNCTION(Game_GetRaceState), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetRaceTime()", asFUNCTION(Game_GetRaceTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetBestTime()", asFUNCTION(Game_GetBestTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetCurrentCheckpoint()", asFUNCTION(Game_GetCurrentCheckpoint), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetCheckpointCount()", asFUNCTION(Game_GetCheckpointCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetCurrentLap()", asFUNCTION(Game_GetCurrentLap), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetLapCount()", asFUNCTION(Game_GetLapCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetRespawnCount()", asFUNCTION(Game_GetRespawnCount), asCALL_CDECL);

    engine->RegisterGlobalFunction("int GetAuthorTime()", asFUNCTION(Game_GetAuthorTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGoldTime()", asFUNCTION(Game_GetGoldTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetSilverTime()", asFUNCTION(Game_GetSilverTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetBronzeTime()", asFUNCTION(Game_GetBronzeTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetAuthorScore()", asFUNCTION(Game_GetAuthorScore), asCALL_CDECL);

    engine->RegisterGlobalFunction("int GetGhostCount()", asFUNCTION(Game_GetGhostCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetGhostName(int)", asFUNCTION(Game_GetGhostName), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetGhostLogin(int)", asFUNCTION(Game_GetGhostLogin), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGhostTime(int)", asFUNCTION(Game_GetGhostTime), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGhostRespawns(int)", asFUNCTION(Game_GetGhostRespawns), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGhostStunts(int)", asFUNCTION(Game_GetGhostStunts), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool GetGhostIsBest(int)", asFUNCTION(Game_GetGhostIsBest), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool GetGhostIsCurrent(int)", asFUNCTION(Game_GetGhostIsCurrent), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsBestGhostVisible()", asFUNCTION(Game_IsBestGhostVisible), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool SetBestGhostVisible(bool)", asFUNCTION(Game_SetBestGhostVisible), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetTracksDir()", asFUNCTION(Game_GetTracksDir), asCALL_CDECL);

    engine->RegisterGlobalFunction("string GetMapName()", asFUNCTION(Game_GetMapName), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetMapAuthor()", asFUNCTION(Game_GetMapAuthor), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetMapUid()", asFUNCTION(Game_GetMapUid), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetPlayerName()", asFUNCTION(Game_GetPlayerName), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetPlayerCount()", asFUNCTION(Game_GetPlayerCount), asCALL_CDECL);

    engine->RegisterGlobalFunction("bool CaptureVehicleState(int)", asFUNCTION(Game_CaptureVehicleState), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool RestoreVehicleState(int, bool = true, bool = true, bool = true)", asFUNCTION(Game_RestoreVehicleState), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool StartVehiclePreroll(int, float = 1.0f, bool = true, bool = true)", asFUNCTION(Game_StartVehiclePreroll), asCALL_CDECL);
    engine->RegisterGlobalFunction("void CancelVehiclePreroll()", asFUNCTION(Game_CancelVehiclePreroll), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsVehiclePrerollActive()", asFUNCTION(Game_IsVehiclePrerollActive), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetVehiclePrerollRemaining()", asFUNCTION(Game_GetVehiclePrerollRemaining), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetVehiclePrerollDuration()", asFUNCTION(Game_GetVehiclePrerollDuration), asCALL_CDECL);
    engine->RegisterGlobalFunction("void ClearVehicleStates()", asFUNCTION(Game_ClearVehicleStates), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HasVehicleState(int)", asFUNCTION(Game_HasVehicleState), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetVehicleStateSpeedKmh(int)", asFUNCTION(Game_GetVehicleStateSpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("void MarkRunInvalidForFinish()", asFUNCTION(Game_MarkRunInvalidForFinish), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsRunInvalidForFinish()", asFUNCTION(Game_IsRunInvalidForFinish), asCALL_CDECL);

    engine->RegisterGlobalFunction("int GetRewindSampleCount(int)", asFUNCTION(Game_GetRewindSampleCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetRewindSampleRaceTimeMs(int, int)", asFUNCTION(Game_GetRewindSampleRaceTimeMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetRewindSampleSpeedKmh(int, int)", asFUNCTION(Game_GetRewindSampleSpeedKmh), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetRewindSampleCheckpoint(int, int)", asFUNCTION(Game_GetRewindSampleCheckpoint), asCALL_CDECL);
    engine->RegisterGlobalFunction("int FindRewindSampleByTimeMs(int, int)", asFUNCTION(Game_FindRewindSampleByTimeMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool RewindPreview(int, int)", asFUNCTION(Game_RewindPreview), asCALL_CDECL);
    engine->RegisterGlobalFunction("void RewindCancelPreview()", asFUNCTION(Game_RewindCancelPreview), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsRewindPreviewActive()", asFUNCTION(Game_IsRewindPreviewActive), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool RewindResume(int, int, float = 1.0f)", asFUNCTION(Game_RewindResume), asCALL_CDECL);
    engine->RegisterGlobalFunction("void ClearRewindTapes()", asFUNCTION(Game_ClearRewindTapes), asCALL_CDECL);

    engine->RegisterGlobalFunction("bool LoadMapNow(const string &in)", asFUNCTION(Game_LoadMapNow), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool WatchReplay(const string &in)", asFUNCTION(Game_WatchReplay), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool AddReplayGhost(const string &in, bool = false)", asFUNCTION(Game_AddReplayGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool RemoveReplayGhost(const string &in)", asFUNCTION(Game_RemoveReplayGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("void ClearAddedGhosts()", asFUNCTION(Game_ClearAddedGhosts), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool HasAddedGhost(const string &in)", asFUNCTION(Game_HasAddedGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetAddedGhostCount()", asFUNCTION(Game_GetAddedGhostCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsSpectatingGhost()", asFUNCTION(Game_IsSpectatingGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetSpectatingGhostName()", asFUNCTION(Game_GetSpectatingGhostName), asCALL_CDECL);
    engine->RegisterGlobalFunction("void StopSpectatingGhost(bool = true)", asFUNCTION(Game_StopSpectatingGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool SpectateGhost(int)", asFUNCTION(Game_SpectateGhost), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetSpectatingGhostIndex()", asFUNCTION(Game_GetSpectatingGhostIndex), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetSpectatingGhostTimeMs()", asFUNCTION(Game_GetSpectatingGhostTimeMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetSpectatingGhostDurationMs()", asFUNCTION(Game_GetSpectatingGhostDurationMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsGhostScrubPaused()", asFUNCTION(Game_IsGhostScrubPaused), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetGhostScrubPaused(bool)", asFUNCTION(Game_SetGhostScrubPaused), asCALL_CDECL);
    engine->RegisterGlobalFunction("float GetGhostScrubSpeed()", asFUNCTION(Game_GetGhostScrubSpeed), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetGhostScrubSpeed(float)", asFUNCTION(Game_SetGhostScrubSpeed), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetGhostScrubTimeMs(int)", asFUNCTION(Game_SetGhostScrubTimeMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("void StepGhostScrubMs(int)", asFUNCTION(Game_StepGhostScrubMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsGhostScrubLoop()", asFUNCTION(Game_IsGhostScrubLoop), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetGhostScrubLoop(bool)", asFUNCTION(Game_SetGhostScrubLoop), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsGhostScrubSyncAll()", asFUNCTION(Game_IsGhostScrubSyncAll), asCALL_CDECL);
    engine->RegisterGlobalFunction("void SetGhostScrubSyncAll(bool)", asFUNCTION(Game_SetGhostScrubSyncAll), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGhostCameraIndex()", asFUNCTION(Game_GetGhostCameraIndex), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetGhostCameraCount()", asFUNCTION(Game_GetGhostCameraCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool SetGhostCameraIndex(int)", asFUNCTION(Game_SetGhostCameraIndex), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetLastLoaderStatus()", asFUNCTION(Game_GetLastLoaderStatus), asCALL_CDECL);

    engine->RegisterGlobalFunction("uint GetAppPtr()", asFUNCTION(Game_GetAppPtr), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetPlaygroundPtr()", asFUNCTION(Game_GetPlaygroundPtr), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetPlayerPtr()", asFUNCTION(Game_GetPlayerPtr), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetPlayerInfoPtr()", asFUNCTION(Game_GetPlayerInfoPtr), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint GetVehiclePtr()", asFUNCTION(Game_GetVehiclePtr), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    engine->SetDefaultNamespace("Input");
    engine->RegisterGlobalFunction("bool IsKeyDown(int)", asFUNCTION(Input_IsKeyDown), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool WasKeyPressed(int)", asFUNCTION(Input_WasKeyPressed), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    engine->SetDefaultNamespace("Memory");
    engine->RegisterGlobalFunction("uint GetModuleBase()", asFUNCTION(Mem_GetModuleBase), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint ReadUInt32(uint)", asFUNCTION(Mem_ReadUInt32), asCALL_CDECL);
    engine->RegisterGlobalFunction("int ReadInt32(uint)", asFUNCTION(Mem_ReadInt32), asCALL_CDECL);
    engine->RegisterGlobalFunction("float ReadFloat(uint)", asFUNCTION(Mem_ReadFloat), asCALL_CDECL);
    engine->RegisterGlobalFunction("string ReadString(uint)", asFUNCTION(Mem_ReadString), asCALL_CDECL);
    engine->RegisterGlobalFunction("string ReadWideString(uint)", asFUNCTION(Mem_ReadWideString), asCALL_CDECL);
    engine->RegisterGlobalFunction("uint FindPattern(const string &in)", asFUNCTION(Mem_FindPattern), asCALL_CDECL);
    engine->SetDefaultNamespace("");
}

} // namespace op::script
