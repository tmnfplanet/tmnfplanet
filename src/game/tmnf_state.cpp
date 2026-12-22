#include "game/tmnf_state.h"

#include "core/logger.h"
#include "game/memory.h"

#include <Windows.h>
#include <ShlObj.h>
#include <MinHook.h>
#include <imgui.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <unordered_set>

namespace {

// Executable RVA table supporting both vanilla TmForever.exe 2.11.26 (SizeOfImage 0x00A2B000)
// and TMLoader modded TmForever.exe 2.12.0 / 2.12.0-compat (SizeOfImage 0x00A62000, ASLR + 4GB LAA).
struct ExeRvas {
    const char* profileName;
    uint32_t appGlobal;
    uint32_t chronoGlobal;
    uint32_t systemEngineGlobal;
    uint32_t mwIdTableGlobal;
    uint32_t fastStrIntCtorW;
    uint32_t fastStrIntNormPath;
    uint32_t fastStrIntDtor;
    uint32_t driveGetRootFolder;
    uint32_t folderFindOrCreateFid;
    uint32_t appGetFidRelPath;
    uint32_t loadReplayRecord;
    uint32_t prepareGhost;
    uint32_t fastBufPushSlot;
    uint32_t raceAddGhostToRace;
    uint32_t ghostDespawn;
    uint32_t cameraSetReset;
    uint32_t cameraSetTargetMobil;
    uint32_t clearCmdQueue;
    uint32_t chronoGetGameTime;
    uint32_t sceneMobilSetLocation;
    uint32_t vehicleCarReset;
    uint32_t hmsItemSetKinematicOnly;
    uint32_t hmsItemReset;
    uint32_t zoneElemInterpLocation;
    uint32_t camMasterComputeParams;
    uint32_t mwNodAddRef;
    uint32_t mwNodRelease;
};

constexpr ExeRvas kRvas21126 = {
    "2.11.26",
    0x0096A2A4, // g_pGameApp (CTrackMania*)
    0x00974840, // g_pChrono
    0x00974960, // g_pSystemEngine
    0x00975040, // g_pMwIdStringTable
    0x00001750, // CFastStringInt::CFastStringInt(const wchar_t*)
    0x0001C320, // CFastStringInt::NormalizePath
    0x000F1030, // CFastStringInt::~CFastStringInt
    0x0001BEE0, // CSystemFidsDrive::GetRootFolder
    0x000308D0, // CSystemFidsFolder::FindOrCreateFid
    0x00043580, // CGameCtnApp::0x148 GetFid
    0x00084E90, // LoadReplayRecord
    0x0001B840, // PrepareGhost
    0x00066250, // CFastBuffer<void*>::PushBackSlot
    0x000FC160, // CTrackManiaRace::AddGhostToRace
    0x001E0030, // CGameCtnGhost::Despawn
    0x001E3480, // CGamePlayerCameraSet::Reset
    0x001E35D0, // CGamePlayerCameraSet::SetTargetMobilId
    0x00201CD0, // CTrackMania::0x3EC ClearPendingCommands
    0x0032AC40, // Chrono::GetGameTimePtr
    0x003B2A10, // CSceneMobil::SetLocation
    0x003BFE20, // CSceneVehicleCar::Reset
    0x0013B500, // CHmsItem::SetKinematicOnly
    0x0013D170, // CHmsItem::Reset
    0x00147610, // CHmsZoneElem::InterpolateLocation
    0x00293560, // CGameControlCameraMaster::ComputeCameraParams
    0x00523E70, // CMwNod::AddRef
    0x00524920, // CMwNod::Release
};

constexpr ExeRvas kRvas2120 = {
    "2.12.0 (TMLoader)",
    0x00968C44, // g_pGameApp (CTrackMania*)
    0x009731E0, // g_pChrono
    0x00973300, // g_pSystemEngine
    0x009739E0, // g_pMwIdStringTable
    0x00001740, // CFastStringInt::CFastStringInt(const wchar_t*)
    0x0001C300, // CFastStringInt::NormalizePath
    0x001F4320, // CFastStringInt::~CFastStringInt
    0x0001BEC0, // CSystemFidsDrive::GetRootFolder
    0x00030850, // CSystemFidsFolder::FindOrCreateFid
    0x00043500, // CGameCtnApp::0x148 GetFid
    0x00085080, // LoadReplayRecord
    0x0001B830, // PrepareGhost
    0x000664C0, // CFastBuffer<void*>::PushBackSlot
    0x000FC4E0, // CTrackManiaRace::AddGhostToRace
    0x001DFFB0, // CGameCtnGhost::Despawn
    0x001E3310, // CGamePlayerCameraSet::Reset
    0x001E3460, // CGamePlayerCameraSet::SetTargetMobilId
    0x00201B60, // CTrackMania::0x3EC ClearPendingCommands
    0x00408AA0, // Chrono::GetGameTimePtr
    0x003B2E00, // CSceneMobil::SetLocation
    0x003C0320, // CSceneVehicleCar::Reset
    0x0013B690, // CHmsItem::SetKinematicOnly
    0x0013D340, // CHmsItem::Reset
    0x00147760, // CHmsZoneElem::InterpolateLocation
    0x00293390, // CGameControlCameraMaster::ComputeCameraParams
    0x00523E60, // CMwNod::AddRef
    0x00524910, // CMwNod::Release
};

ExeRvas g_rvas = kRvas21126;

// CTrackMania / CTrackManiaMenus / CTrackManiaRace vtable offsets
constexpr uint32_t kAppVtablePlayChallengeOff = 0x01B0;     // 0x005FB120 PlayChallenge(fid, editMode, 0)
constexpr uint32_t kAppVtableOpenReplayOff    = 0x01B8;     // 0x005F1C50 OpenReplay(fid, 0)
constexpr uint32_t kMenuMgrVtableExitModeOff  = 0x00B0;     // 0x004FA480 ExitCurrentModeToMainMenu()
constexpr uint32_t kRaceVtableStartRunOff     = 0x0168;     // 0x00472040 (Race1P) / 0x0047BBD0 (Race) StartRun(-1, -1)

// CGameCtnApp / CTrackMania
constexpr uint32_t kAppFidMgrOff              = 0x0148;     // FID lookup helper (0x0049B5CD)
constexpr uint32_t kAppCurrentProfileOff      = 0x0168;     // CGamePlayerProfile* (verified at 0x005E8293)
constexpr uint32_t kAppCurrentScoresOff       = 0x016C;     // CGamePlayerScore* (SMwMemberInfo 0x030D3014)
constexpr uint32_t kAppMenuManagerOff         = 0x0194;     // CTrackManiaMenus*

// CGamePlayerProfile (0x0308C000) & CGamePlayerScore (0x0308D000)
constexpr uint32_t kProfileOnlineLoginOff     = 0x0034;     // CFastString (ASCII)
constexpr uint32_t kProfileNameOff            = 0x00F0;     // CFastString (ASCII)
constexpr uint32_t kProfileNickNameOff        = 0x00F8;     // CFastStringInt (UTF-16LE)
constexpr uint32_t kScorePlayerNameOff        = 0x0014;     // CFastString (ASCII)
constexpr uint32_t kScoreNickNameOff          = 0x001C;     // CFastStringInt (UTF-16LE)
constexpr uint32_t kAppChallengeOff           = 0x0198;     // CGameCtnChallenge*
constexpr uint32_t kAppDownloadedFolderOff    = 0x02AC;     // CSystemFidsFolder* (Downloaded)
constexpr uint32_t kAppCmdQueueOff            = 0x03EC;     // CFastBuffer<SAppCommand*>
constexpr uint32_t kAppCanProcessCmdOff       = 0x0404;     // int32 (1 = RunMainMenu processes 0x3EC)
constexpr uint32_t kAppAbortModeOff           = 0x0408;     // int32 (1 = exit active race/menu to MainMenu)
constexpr uint32_t kAppCurrentPlaygroundOff   = 0x0454;     // CTrackManiaRace*

// CTrackManiaMenus
constexpr uint32_t kMenuMgrActionCodeOff      = 0x0700;     // int32 (1 = quit pause menu / race)

// CGameCtnReplayRecord
constexpr uint32_t kReplayGhostsCountOff      = 0x0018;     // CFastBuffer<CGameCtnGhost*>::Length
constexpr uint32_t kReplayGhostsDataOff       = 0x001C;     // CFastBuffer<CGameCtnGhost*>::Data

// CGameCtnChallenge & CGameCtnChallengeParameters
constexpr uint32_t kChallengeParamsOff        = 0x00B4;     // CGameCtnChallengeParameters*
constexpr uint32_t kChallengeUidIdOff         = 0x00DC;     // CMwId (Name / EdChallengeId)
constexpr uint32_t kChallengeAuthorIdOff      = 0x00E4;     // CMwId (Author)
constexpr uint32_t kChallengeNbLapsOff        = 0x0100;     // uint32
constexpr uint32_t kChallengeNameOff          = 0x0108;     // CFastStringInt (UTF-16LE)
constexpr uint32_t kParamsBronzeTimeOff       = 0x0014;     // uint32 (ms)
constexpr uint32_t kParamsSilverTimeOff       = 0x0018;     // uint32 (ms)
constexpr uint32_t kParamsGoldTimeOff         = 0x001C;     // uint32 (ms)
constexpr uint32_t kParamsAuthorTimeOff       = 0x0020;     // uint32 (ms)
constexpr uint32_t kParamsAuthorScoreOff      = 0x0028;     // uint32

// CGamePlayground / CTrackManiaRace
constexpr uint32_t kPlaygroundPlayersCountOff = 0x0024;     // CFastBuffer<CGamePlayer*>::Length
constexpr uint32_t kPlaygroundPlayersDataOff  = 0x0028;     // CFastBuffer<CGamePlayer*>::Data
constexpr uint32_t kPlaygroundInDialogsOff    = 0x0048;     // int32 (bool)
constexpr uint32_t kRaceCheckpointsCountOff   = 0x00D4;     // CFastBuffer::Length (non-finish CPs per lap)
constexpr uint32_t kRaceLapCountOff           = 0x00EC;     // uint32
constexpr uint32_t kRaceCarSpeedDisplayOff    = 0x026C;     // uint32 (km/h)
constexpr uint32_t kRaceGameTimeOff           = 0x0274;     // uint32 (live race clock in ms, 0x0047B27B)
constexpr uint32_t kRaceGhostsCountOff        = 0x0520;     // CFastBuffer<CGameCtnGhost*>::Length
constexpr uint32_t kRaceGhostsDataOff         = 0x0524;     // CFastBuffer<CGameCtnGhost*>::Data
constexpr uint32_t kRaceBestGhostOff          = 0x0538;     // CGameCtnGhost*
constexpr uint32_t kRaceBestGhostVisibleOff   = 0x053C;     // int32 (bool)
constexpr uint32_t kRaceCurrentGhostOff       = 0x055C;     // CGameCtnGhost* (CTrackManiaRace1P)

// CGameCtnGhost
constexpr uint32_t kGhostOverrideTimeOff      = 0x0014;     // uint32 (0xFFFFFFFF = use live chrono clock, 0x006769A4)
constexpr uint32_t kGhostReplayMobilOff       = 0x0020;     // CSceneVehicleCar* (CGameGhost::ReplayMobil, 0x00676B79)
constexpr uint32_t kGhostTaskOff              = 0x006C;     // CMwTask* (playback task)
constexpr uint32_t kGhostStartTimeOff         = 0x0070;     // uint32 (playback start time ms)
constexpr uint32_t kGhostVisualMobilOff       = 0x0090;     // CGameMobil* (visual ghost car)
constexpr uint32_t kGhostNicknameOff          = 0x00D0;     // CFastStringInt (UTF-16LE)
constexpr uint32_t kGhostLoginOff             = 0x00D8;     // CFastString (ASCII)
constexpr uint32_t kGhostRaceTimeOff          = 0x00E8;     // uint32 (ms)
constexpr uint32_t kGhostNbRespawnsOff        = 0x00EC;     // uint32
constexpr uint32_t kGhostStuntsScoreOff       = 0x00F0;     // uint32
constexpr uint32_t kGhostEventsDurationOff    = 0x010C;     // uint32 (ms)
constexpr uint32_t kGhostInputStoreOff        = 0x0110;     // CInputEventsStore embedded struct (0x005E143D / 0x005E1638)
constexpr uint32_t kGhostIsPlayingOff         = 0x0190;     // uint32 (1 = playing, 0 = stopped)

// CInputEventsStore (embedded at CGameCtnGhost + 0x0110, verified at 0x008F6A10 / 0x008F73B0)
constexpr uint32_t kInputStoreCountOff        = 0x0000;     // uint32 (stored event count)
constexpr uint32_t kInputStoreDataOff         = 0x0004;     // SEventEntry* ({ uint32 timeMs; uint32 packed; })
constexpr uint32_t kInputStoreCapOff          = 0x0008;     // uint32 (ring buffer capacity)
constexpr uint32_t kInputStoreHeadOff         = 0x000C;     // uint32 (ring buffer head index; k=0 is newest, k=count-1 is oldest)
constexpr uint32_t kInputStoreNamesCountOff   = 0x002C;     // CFastBuffer<CMwId>::Length (ControlNames)
constexpr uint32_t kInputStoreNamesDataOff    = 0x0030;     // CFastBuffer<CMwId>::Data
constexpr uint32_t kInputEventTimeBaseMs      = 100000u;    // 0x186A0 = t=0 race start (verified at 0x004AE7B0)

// CGamePlayer & CGamePlayerCameraSet
constexpr uint32_t kPlayerInfoOff             = 0x001C;     // CTrackManiaPlayerInfo*
constexpr uint32_t kPlayerCameraSetOff        = 0x0020;     // CGamePlayerCameraSet*
constexpr uint32_t kPlayerMobilOff            = 0x0028;     // CGameMobil*
constexpr uint32_t kPlayerNameOff             = 0x0030;     // CFastStringInt (UTF-16LE)
constexpr uint32_t kCameraSetTargetMobilIdOff = 0x0014;     // uint32 (current followed GameMobilId)
constexpr uint32_t kCameraSetMasterOff        = 0x0018;     // CGameControlCameraMaster*
constexpr uint32_t kCameraMasterCamsCountOff  = 0x005C;     // CFastBuffer<CGameControlCamera*>::Length
constexpr uint32_t kCameraMasterCurCamIdxOff  = 0x006C;     // uint32 active camera index
constexpr uint32_t kCameraMasterTransitionOff = 0x0070;     // uint32 transition active flag

// CTrackManiaPlayerInfo (inherits CGamePlayerInfo -> CGameNetPlayerInfo 0x0300E000)
constexpr uint32_t kInfoNetNameOff            = 0x0014;     // CFastStringInt (UTF-16LE, CGameNetPlayerInfo::Name)
constexpr uint32_t kInfoNetLoginOff           = 0x0028;     // CFastString (ASCII, CGameNetPlayerInfo::Login)
constexpr uint32_t kInfoRaceStartTimeOff      = 0x02AC;     // uint32 (ms, 0x0047B271)
constexpr uint32_t kInfoRaceTimeOff           = 0x02B0;     // uint32 (ms, official finish time)
constexpr uint32_t kInfoRaceBestTimeOff       = 0x02B4;     // uint32 (ms)
constexpr uint32_t kInfoNbRespawnsOff         = 0x02C4;     // uint32
constexpr uint32_t kInfoCurCheckpointOff      = 0x02E4;     // uint32 (0-based index, also 0 before CP 1)
constexpr uint32_t kInfoCurrentTimeOff        = 0x0308;     // uint32 (ms)
constexpr uint32_t kInfoRaceStateOff          = 0x0314;     // int32
constexpr uint32_t kInfoCrossedFlagsCountOff  = 0x0324;     // CFastBuffer<uint32>::Length (nbCheckpoints + 1; last entry is Finish)
constexpr uint32_t kInfoCrossedFlagsDataOff   = 0x0328;     // CFastBuffer<uint32>::Data
constexpr uint32_t kInfoLapCheckpointsOff     = 0x0330;     // uint32 (non-finish CPs passed in current lap)
constexpr uint32_t kInfoCurCheckpointCountOff = 0x0334;     // uint32 (total CPs passed: 0 before CP 1, 1 after CP 1...)
constexpr uint32_t kInfoCurLapOff             = 0x0338;     // uint32
constexpr uint32_t kInfoHasFinishedOff        = 0x033C;     // int32 (bool, 0x0047B235)

// CGameMobil
constexpr uint32_t kMobilSceneMobilOff        = 0x0014;     // CSceneVehicleCar*
constexpr uint32_t kMobilGameMobilIdOff       = 0x0018;     // uint32 unique GameMobilId (assigned at 0x005DA73F, used at 0x005DE3C1)

// CSceneMobil / CSceneVehicle / CSceneVehicleCar
constexpr uint32_t kSceneMobilItemOff         = 0x0028;     // CHmsItem*
constexpr uint32_t kVehicleInputGasOff        = 0x0050;     // float
constexpr uint32_t kVehicleInputBrakeOff      = 0x0054;     // float
constexpr uint32_t kVehicleInputSteerOff      = 0x0058;     // float
constexpr uint32_t kVehicleTuningMgrOff       = 0x0064;     // car tuning container (0x007BD2C7)
constexpr uint32_t kTuningMgrBufCountOff      = 0x0014;     // CFastBuffer<CarTuning*>::Length
constexpr uint32_t kTuningMgrBufDataOff       = 0x0018;     // CFastBuffer<CarTuning*>::Data
constexpr uint32_t kTuningMgrCurIdxOff        = 0x0024;     // uint32 current tuning index
constexpr uint32_t kCarTuningGearRatiosCntOff = 0x02C4;     // CFastBuffer<float>::Length (0x007BD404)
constexpr uint32_t kCarTuningGearRatiosDatOff = 0x02C8;     // CFastBuffer<float>::Data
constexpr uint32_t kVehicleTimer1E8Off        = 0x01E8;     // float (>0 skips UpdateStep at 0x007C6549)
constexpr uint32_t kVehicleGearStateOff       = 0x02E4;     // int32 (0 = normal, 1 = shifting -> 0 accel force at 0x007C5B2D, 2/3 = F/R, 4 = freewheel)
constexpr uint32_t kVehicleWheelsCountOff     = 0x02E8;     // CFastBuffer<SWheel>::Length
constexpr uint32_t kVehicleWheelsDataOff      = 0x02EC;     // CFastBuffer<SWheel>::Data
constexpr uint32_t kVehicleWheelStride        = 0x02FC;     // sizeof(SWheel), verified at 0x004574D4
constexpr uint32_t kWheelOnGroundOff          = 0x0124;     // SWheel::OnGround (int32, 0x007BD26F / 0x007C3751)
constexpr uint32_t kWheelSurfaceIdOff         = 0x0128;     // SWheel::SurfaceMaterialId (uint16, 0x007C235F)
constexpr uint32_t kWheelIsSlippingOff        = 0x012C;     // SWheel::IsSlipping (int32, 0x007C5E5A / 0x007C5F51)
constexpr uint32_t kVehicleFlagsOff           = 0x02F4;     // uint32 (bit 0x02 drive enabled, 0x04 engine enabled, 0x10/0x20 freeze)
constexpr uint32_t kVehicleVisFrontSpeedMsOff = 0x03A0;     // float (m/s, post-step visual snapshot)
constexpr uint32_t kVehicleVisSideSpeedMsOff  = 0x03A4;     // float (m/s, post-step visual snapshot)
constexpr uint32_t kVehicleVisInputSteerOff   = 0x03A8;     // float (-1..+1, copied from +0x58 at 0x007C02D4, unpacked for ghosts at 0x007CE81B)
constexpr uint32_t kVehicleVisInputGasOff     = 0x03AC;     // float (0..1, copied from +0x50 at 0x007C02E6, unpacked for ghosts at 0x007CE830)
constexpr uint32_t kVehicleVisInputBrakeOff   = 0x03B0;     // float (0..1, copied from +0x54 at 0x007C02DD, unpacked for ghosts at 0x007CE849)
constexpr uint32_t kVehicleVisIsTurboOff      = 0x03B4;     // int32 (bool)
constexpr uint32_t kVehicleVisTurboRatioOff   = 0x03B8;     // float (0..1)
constexpr uint32_t kVehicleVisRpmOff          = 0x0420;     // float (post-step visual copy of EngineRpm)
constexpr uint32_t kVehicleVisGearStateOff    = 0x0428;     // int32 (visual copy of +0x2E4)
constexpr uint32_t kVehicleRpmOff             = 0x05B4;     // float (EngineRpm, unclamped bang-bang integrator)
constexpr uint32_t kVehicleTargetRpmOff       = 0x05B8;     // float (TargetRpm = |localVelZ * clutchSlip| * gearRatio)
constexpr uint32_t kVehicleClutchSlipOff      = 0x05BC;     // float (clutch/slip factor, normally 1.0f)
constexpr uint32_t kVehicleGearChangeTimerOff = 0x05C0;     // float (shift cooldown seconds; >0 cuts engine torque at 0x007BDB66)
constexpr uint32_t kVehicleIsReverseOff       = 0x05C4;     // int32 (bool)
constexpr uint32_t kVehicleCurGearOff         = 0x05C8;     // int32
constexpr uint32_t kVehicleFrontSpeedMsOff    = 0x05CC;     // float (m/s)
constexpr uint32_t kVehicleWallHitFlagOff     = 0x05DC;     // int32 (set to 1 at 0x007C0D2E on steep wheel contact; triggers 500ms slowdown at 0x007BEA87)
constexpr uint32_t kVehicleWallHitTimeOff     = 0x05E0;     // uint32 (chrono ms of last wall/curb hit; 0xFFFFFFFF = none; 500ms drag at 0x007BEAB3..0x007BEB85)
constexpr uint32_t kVehicleSmoothedSteerOff   = 0x05E8;     // float (smoothed steer updated at 0x007C365D..0x007C36D8)
constexpr uint32_t kVehicleIsFreeWheelOff     = 0x060C;     // int32 (EngineOff/FreeWheeling flag; cuts engine at 0x007C35FC & 0x007C5DEC)
constexpr uint32_t kVehicleLastSlideOff       = 0x062C;     // int32 (last slide timestamp ms, reset to -1 at 0x007BFF07)
constexpr uint32_t kVehicleSlideStartOff      = 0x0630;     // int32 (slide start timestamp ms, reset to -1 at 0x007BFF0D)
constexpr uint32_t kVehicleSlideDurOff        = 0x0634;     // int32 (slide duration ms, 0x007C5A30)
constexpr uint32_t kVehicleSlideStateOff      = 0x069C;     // int32 (0 = normal grip; 1/2 forces +0x2E4 = 4 freewheel at 0x007BD350)
constexpr uint32_t kVehicleIsSlidingOff       = 0x06A0;     // int32 (bool, reset to 0 at 0x007BFF19)
constexpr uint32_t kVehicleLocalVelOff        = 0x070C;     // float[3] (side, up, forward; +0x714 is local forward speed read by UpdateEngine)
constexpr uint32_t kVehicleGearShiftFlag1Off  = 0x0744;     // int32 (shift state flag)
constexpr uint32_t kVehicleGearShiftFlag2Off  = 0x0748;     // int32 (shift direction flag)

// CHmsItem -> CHmsZoneElem -> CHmsDyna -> SHmsDynaState
constexpr uint32_t kHmsItemFlagsOff           = 0x0018;     // uint32 (bit 0x100000 = KinematicOnly, 0x005480A1)
constexpr uint32_t kHmsItemElemsCountOff      = 0x0034;     // CFastBuffer::Length
constexpr uint32_t kHmsItemElemsDataOff       = 0x0038;     // CFastBuffer::Data
constexpr uint32_t kHmsItemPrevTimeOff        = 0x0048;     // uint32 (ghost PrevSample time ms, 0x0053BCDD)
constexpr uint32_t kHmsItemCurTimeOff         = 0x004C;     // uint32 (ghost CurSample time ms, 0x0053BCE6)
constexpr uint32_t kZoneElemLocationOff       = 0x0018;     // GmIso4 (9 floats rot + 3 floats pos = 48 bytes)
constexpr uint32_t kZoneElemDynaOff           = 0x0058;     // CHmsDyna*
constexpr uint32_t kDynaPrevStateOff          = 0x0328;     // SHmsDynaState*
constexpr uint32_t kDynaCurStateOff           = 0x032C;     // SHmsDynaState*
constexpr uint32_t kDynaModeOff               = 0x0340;     // int32 (2 = static/skip step at 0x005333EC)
constexpr uint32_t kDynaStateRotOff           = 0x0010;     // float[9] (3x3 rotation matrix)
constexpr uint32_t kDynaStatePosOff           = 0x0034;     // Vec3 (x, y, z)
constexpr uint32_t kDynaStateVelOff           = 0x0040;     // Vec3 (vx, vy, vz) in m/s
constexpr uint32_t kDynaStateExtraVelOff      = 0x004C;     // Vec3 (one-tick position push velocity, zeroed at 0x005334B8)
constexpr uint32_t kDynaStateAngVelOff        = 0x0058;     // Vec3 (wx, wy, wz)
constexpr uint32_t kDynaStateForceOff         = 0x0064;     // Vec3 (accumulated world force, 0x0053390C / 0x0053341B)
constexpr uint32_t kDynaStateTorqueOff        = 0x0070;     // Vec3 (accumulated world torque, 0x0053392C / 0x0053351E)

bool IsValidPtr(uint32_t ptr) {
    return ptr >= 0x00010000 && ptr < 0xFFF00000;
}

struct GameFastStringInt {
    uint32_t length;
    wchar_t* data;
};

using FnFastStrCtorW        = void(__thiscall*)(GameFastStringInt*, const wchar_t*);
using FnFastStrNormPath     = void(__thiscall*)(GameFastStringInt*, const GameFastStringInt*);
using FnFastStrDtor         = void(__thiscall*)(GameFastStringInt*);
using FnDriveGetRootFolder  = uint32_t(__thiscall*)(uint32_t);
using FnFolderFindCreateFid = uint32_t(__thiscall*)(uint32_t, const GameFastStringInt*, uint32_t, uint32_t);
using FnAppGetFidRelPath    = uint32_t(__thiscall*)(uint32_t, uint32_t, const GameFastStringInt*, uint32_t, uint32_t, uint32_t);
using FnLoadReplayRecord    = uint32_t(__cdecl*)(uint32_t*, uint32_t, uint32_t);
using FnPrepareGhost        = uint32_t(__cdecl*)(uint32_t*, uint32_t);
using FnFastBufPushSlot     = uint32_t*(__thiscall*)(uint32_t);
using FnRaceAddGhostToRace  = void(__thiscall*)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
using FnGhostDespawn        = void(__thiscall*)(uint32_t);
using FnMwNodRef            = void(__thiscall*)(uint32_t);
using FnAppPlayChallenge    = void(__thiscall*)(uint32_t, uint32_t, uint32_t, uint32_t);
using FnAppOpenReplay       = void(__thiscall*)(uint32_t, uint32_t, uint32_t);
using FnMenuExitMode        = uint32_t(__thiscall*)(uint32_t);
using FnClearCmdQueue       = void(__thiscall*)(uint32_t);
using FnCameraSetTargetId   = void(__thiscall*)(uint32_t, uint32_t);
using FnCameraSetReset      = void(__thiscall*)(uint32_t);
using FnSceneMobilSetLoc    = void(__thiscall*)(uint32_t, const float*, void*);
using FnHmsItemSetKinematic = void(__thiscall*)(uint32_t, uint32_t);
using FnVoidThiscall        = void(__thiscall*)(uint32_t);
using FnRaceStartRun        = void(__thiscall*)(uint32_t, uint32_t, uint32_t);
using FnChronoGetTimePtr    = uint32_t*(__thiscall*)(uint32_t);

double GetMonotonicSec() {
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return (freq.QuadPart > 0) ? (static_cast<double>(now.QuadPart) / static_cast<double>(freq.QuadPart)) : 0.0;
}

// ============================================================================
// Spectate Camera & Ghost Motion Smoothing (Cubic Hermite + Quaternion Filter)
// Eliminates 10Hz ghost sample corners and 8-bit quantized rotation stutter
// when spectating a ghost while the car turns. Zero effect on normal racing.
// ============================================================================

struct SmoothQuat {
    float w, x, y, z;
};

float Mat3Det(const float m[9]) {
    return m[0] * (m[4] * m[8] - m[5] * m[7])
         - m[1] * (m[3] * m[8] - m[5] * m[6])
         + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

SmoothQuat NormalizeQuat(SmoothQuat q) {
    float len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (len > 1e-6f) {
        float inv = 1.0f / len;
        q.w *= inv; q.x *= inv; q.y *= inv; q.z *= inv;
    } else {
        q = {1.0f, 0.0f, 0.0f, 0.0f};
    }
    return q;
}

SmoothQuat Mat3ToQuat(const float m[9]) {
    SmoothQuat q{};
    float trace = m[0] + m[4] + m[8];
    if (trace > 0.0f) {
        float s = 2.0f * std::sqrt(trace + 1.0f);
        q.w = 0.25f * s;
        q.x = (m[7] - m[5]) / s;
        q.y = (m[2] - m[6]) / s;
        q.z = (m[3] - m[1]) / s;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m[0] - m[4] - m[8]));
        q.w = (m[7] - m[5]) / s;
        q.x = 0.25f * s;
        q.y = (m[1] + m[3]) / s;
        q.z = (m[2] + m[6]) / s;
    } else if (m[4] > m[8]) {
        float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m[4] - m[0] - m[8]));
        q.w = (m[2] - m[6]) / s;
        q.x = (m[1] + m[3]) / s;
        q.y = 0.25f * s;
        q.z = (m[5] + m[7]) / s;
    } else {
        float s = 2.0f * std::sqrt(std::max(1e-6f, 1.0f + m[8] - m[0] - m[4]));
        q.w = (m[3] - m[1]) / s;
        q.x = (m[2] + m[6]) / s;
        q.y = (m[5] + m[7]) / s;
        q.z = 0.25f * s;
    }
    return NormalizeQuat(q);
}

void QuatToMat3(const SmoothQuat& q, float m[9]) {
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    m[0] = 1.0f - 2.0f * (yy + zz);
    m[1] = 2.0f * (xy - wz);
    m[2] = 2.0f * (xz + wy);
    m[3] = 2.0f * (xy + wz);
    m[4] = 1.0f - 2.0f * (xx + zz);
    m[5] = 2.0f * (yz - wx);
    m[6] = 2.0f * (xz - wy);
    m[7] = 2.0f * (yz + wx);
    m[8] = 1.0f - 2.0f * (xx + yy);
}

SmoothQuat QuatSlerp(const SmoothQuat& a, SmoothQuat b, float t) {
    float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (dot < 0.0f) {
        dot = -dot;
        b.w = -b.w; b.x = -b.x; b.y = -b.y; b.z = -b.z;
    }
    if (dot > 0.9995f) {
        SmoothQuat r{
            a.w + (b.w - a.w) * t,
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t
        };
        return NormalizeQuat(r);
    }
    float clampedDot = (dot > 1.0f) ? 1.0f : dot;
    float theta = std::acos(clampedDot);
    float sinTheta = std::sin(theta);
    if (sinTheta < 1e-6f) return a;
    float w0 = std::sin((1.0f - t) * theta) / sinTheta;
    float w1 = std::sin(t * theta) / sinTheta;
    SmoothQuat r{
        w0 * a.w + w1 * b.w,
        w0 * a.x + w1 * b.x,
        w0 * a.y + w1 * b.y,
        w0 * a.z + w1 * b.z
    };
    return NormalizeQuat(r);
}

using FnZoneElemInterp   = void(__thiscall*)(void* thisPtr, float alpha);
using FnCamMasterCompute = int(__thiscall*)(void* thisPtr, void* outParams);

FnZoneElemInterp   g_origZoneElemInterp   = nullptr;
FnCamMasterCompute g_origCamMasterCompute = nullptr;
void*              g_targetZoneElemInterp   = nullptr;
void*              g_targetCamMasterCompute = nullptr;
bool               g_spectateHooksInstalled = false;

std::atomic<bool>     g_specSmoothActive{false};
std::atomic<uint32_t> g_specZoneElemPtr{0};
std::atomic<uint32_t> g_specHmsItemPtr{0};
std::atomic<uint32_t> g_specCamMasterPtr{0};
std::atomic<bool>     g_specCarReset{true};
std::atomic<bool>     g_specCamReset{true};

struct CarSmoothState {
    bool initialized = false;
    double lastQpc = 0.0;
    SmoothQuat rot{1.0f, 0.0f, 0.0f, 0.0f};
    float lastPos[3] = {};
};

struct CamSmoothState {
    bool initialized = false;
    double lastQpc = 0.0;
    uint32_t lastCamIdx = 0xFFFFFFFFu;
    SmoothQuat rot{1.0f, 0.0f, 0.0f, 0.0f};
    float pos[3] = {};
    float lastRawPos[3] = {};
};

CarSmoothState g_carSmooth{};
CamSmoothState g_camSmooth{};

void RequestSpectateSmoothReset() {
    g_specCarReset.store(true, std::memory_order_release);
    g_specCamReset.store(true, std::memory_order_release);
}

void ClearSpectateSmoothTargets() {
    g_specSmoothActive.store(false, std::memory_order_release);
    g_specZoneElemPtr.store(0, std::memory_order_relaxed);
    g_specHmsItemPtr.store(0, std::memory_order_relaxed);
    g_specCamMasterPtr.store(0, std::memory_order_relaxed);
    RequestSpectateSmoothReset();
}

void SehSmoothSpectatedZoneElem(uint32_t zoneElemAddr, uint32_t hmsItemAddr, float alpha) {
    __try {
        float* loc = reinterpret_cast<float*>(zoneElemAddr + kZoneElemLocationOff);

        // 1. Replace linear 10Hz polyline position with C1-continuous Cubic Hermite spline
        // using PrevState/CurState positions and velocities.
        uint32_t dynaPtr = *reinterpret_cast<uint32_t*>(zoneElemAddr + kZoneElemDynaOff);
        if (IsValidPtr(dynaPtr) && IsValidPtr(hmsItemAddr) && alpha >= 0.0f && alpha <= 1.0f) {
            uint32_t prevState = *reinterpret_cast<uint32_t*>(dynaPtr + kDynaPrevStateOff);
            uint32_t curState = *reinterpret_cast<uint32_t*>(dynaPtr + kDynaCurStateOff);
            uint32_t t0 = *reinterpret_cast<uint32_t*>(hmsItemAddr + kHmsItemPrevTimeOff);
            uint32_t t1 = *reinterpret_cast<uint32_t*>(hmsItemAddr + kHmsItemCurTimeOff);
            if (IsValidPtr(prevState) && IsValidPtr(curState) && t1 > t0) {
                float spanSec = static_cast<float>(t1 - t0) * 0.001f;
                if (spanSec >= 0.015f && spanSec <= 0.30f) {
                    const float* p0 = reinterpret_cast<const float*>(prevState + kDynaStatePosOff);
                    const float* v0 = reinterpret_cast<const float*>(prevState + kDynaStateVelOff);
                    const float* p1 = reinterpret_cast<const float*>(curState + kDynaStatePosOff);
                    const float* v1 = reinterpret_cast<const float*>(curState + kDynaStateVelOff);
                    bool finiteOk = std::isfinite(p0[0]) && std::isfinite(p0[1]) && std::isfinite(p0[2]) &&
                                    std::isfinite(p1[0]) && std::isfinite(p1[1]) && std::isfinite(p1[2]) &&
                                    std::isfinite(v0[0]) && std::isfinite(v0[1]) && std::isfinite(v0[2]) &&
                                    std::isfinite(v1[0]) && std::isfinite(v1[1]) && std::isfinite(v1[2]);
                    if (finiteOk) {
                        float dx = p1[0] - p0[0], dy = p1[1] - p0[1], dz = p1[2] - p0[2];
                        float distSq = dx * dx + dy * dy + dz * dz;
                        if (distSq < 625.0f) { // < 25m (not a respawn teleport)
                            float m0[3] = { v0[0] * spanSec, v0[1] * spanSec, v0[2] * spanSec };
                            float m1[3] = { v1[0] * spanSec, v1[1] * spanSec, v1[2] * spanSec };
                            float dist = std::sqrt(distSq);
                            float maxTan = dist * 2.5f + 2.0f;
                            float m0Len = std::sqrt(m0[0] * m0[0] + m0[1] * m0[1] + m0[2] * m0[2]);
                            float m1Len = std::sqrt(m1[0] * m1[0] + m1[1] * m1[1] + m1[2] * m1[2]);
                            if (m0Len <= maxTan && m1Len <= maxTan) {
                                float u = alpha;
                                float u2 = u * u;
                                float u3 = u2 * u;
                                float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
                                float h10 = u3 - 2.0f * u2 + u;
                                float h01 = -2.0f * u3 + 3.0f * u2;
                                float h11 = u3 - u2;
                                loc[9]  = h00 * p0[0] + h10 * m0[0] + h01 * p1[0] + h11 * m1[0];
                                loc[10] = h00 * p0[1] + h10 * m0[1] + h01 * p1[1] + h11 * m1[1];
                                loc[11] = h00 * p0[2] + h10 * m0[2] + h01 * p1[2] + h11 * m1[2];
                            }
                        }
                    }
                }
            }
        }

        // 2. Smooth 3x3 orientation to remove 8-bit quantized angle stepping on turns
        if (Mat3Det(loc) > 0.5f) {
            SmoothQuat qTarget = Mat3ToQuat(loc);
            double now = GetMonotonicSec();
            bool needSnap = g_specCarReset.exchange(false, std::memory_order_acq_rel) || !g_carSmooth.initialized;
            if (!needSnap) {
                float dpx = loc[9] - g_carSmooth.lastPos[0];
                float dpy = loc[10] - g_carSmooth.lastPos[1];
                float dpz = loc[11] - g_carSmooth.lastPos[2];
                if (dpx * dpx + dpy * dpy + dpz * dpz > 16.0f) {
                    needSnap = true;
                } else {
                    float dot = std::fabs(g_carSmooth.rot.w * qTarget.w + g_carSmooth.rot.x * qTarget.x +
                                          g_carSmooth.rot.y * qTarget.y + g_carSmooth.rot.z * qTarget.z);
                    if (dot < 0.866f) { // > 60 deg jump
                        needSnap = true;
                    }
                }
            }

            if (needSnap) {
                g_carSmooth.rot = qTarget;
                g_carSmooth.initialized = true;
                g_carSmooth.lastQpc = now;
            } else {
                double dt = now - g_carSmooth.lastQpc;
                if (dt > 0.0002) {
                    float fdt = (dt > 0.1) ? 0.1f : static_cast<float>(dt);
                    float blend = 1.0f - std::exp(-fdt / 0.040f);
                    g_carSmooth.rot = QuatSlerp(g_carSmooth.rot, qTarget, blend);
                    g_carSmooth.lastQpc = now;
                }
            }
            g_carSmooth.lastPos[0] = loc[9];
            g_carSmooth.lastPos[1] = loc[10];
            g_carSmooth.lastPos[2] = loc[11];
            QuatToMat3(g_carSmooth.rot, loc);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehSmoothSpectatedCamera(uint32_t camMasterAddr, float* outParams) {
    __try {
        if (Mat3Det(outParams) <= 0.5f) return;
        if (!std::isfinite(outParams[9]) || !std::isfinite(outParams[10]) || !std::isfinite(outParams[11])) return;

        uint32_t camIdx = *reinterpret_cast<uint32_t*>(camMasterAddr + kCameraMasterCurCamIdxOff);
        SmoothQuat qTarget = Mat3ToQuat(outParams);
        float rawPos[3] = { outParams[9], outParams[10], outParams[11] };

        double now = GetMonotonicSec();
        bool needSnap = g_specCamReset.exchange(false, std::memory_order_acq_rel) ||
                        !g_camSmooth.initialized ||
                        camIdx != g_camSmooth.lastCamIdx;
        if (!needSnap) {
            float dpx = rawPos[0] - g_camSmooth.lastRawPos[0];
            float dpy = rawPos[1] - g_camSmooth.lastRawPos[1];
            float dpz = rawPos[2] - g_camSmooth.lastRawPos[2];
            if (dpx * dpx + dpy * dpy + dpz * dpz > 36.0f) { // > 6m jump (scrub/loop/cam cut)
                needSnap = true;
            } else {
                float dot = std::fabs(g_camSmooth.rot.w * qTarget.w + g_camSmooth.rot.x * qTarget.x +
                                      g_camSmooth.rot.y * qTarget.y + g_camSmooth.rot.z * qTarget.z);
                if (dot < 0.866f) { // > 60 deg jump
                    needSnap = true;
                }
            }
        }

        if (needSnap) {
            g_camSmooth.rot = qTarget;
            g_camSmooth.pos[0] = rawPos[0];
            g_camSmooth.pos[1] = rawPos[1];
            g_camSmooth.pos[2] = rawPos[2];
            g_camSmooth.lastCamIdx = camIdx;
            g_camSmooth.initialized = true;
            g_camSmooth.lastQpc = now;
        } else {
            double dt = now - g_camSmooth.lastQpc;
            if (dt > 0.0002) {
                float fdt = (dt > 0.1) ? 0.1f : static_cast<float>(dt);
                float rotBlend = 1.0f - std::exp(-fdt / 0.045f);
                float posBlend = 1.0f - std::exp(-fdt / 0.015f);
                g_camSmooth.rot = QuatSlerp(g_camSmooth.rot, qTarget, rotBlend);
                g_camSmooth.pos[0] += (rawPos[0] - g_camSmooth.pos[0]) * posBlend;
                g_camSmooth.pos[1] += (rawPos[1] - g_camSmooth.pos[1]) * posBlend;
                g_camSmooth.pos[2] += (rawPos[2] - g_camSmooth.pos[2]) * posBlend;
                g_camSmooth.lastQpc = now;
            }
        }

        g_camSmooth.lastRawPos[0] = rawPos[0];
        g_camSmooth.lastRawPos[1] = rawPos[1];
        g_camSmooth.lastRawPos[2] = rawPos[2];

        QuatToMat3(g_camSmooth.rot, outParams);
        outParams[9]  = g_camSmooth.pos[0];
        outParams[10] = g_camSmooth.pos[1];
        outParams[11] = g_camSmooth.pos[2];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void __fastcall HookedZoneElemInterp(void* thisPtr, void* /*edx*/, float alpha) {
    if (g_origZoneElemInterp) {
        g_origZoneElemInterp(thisPtr, alpha);
    }
    if (!g_specSmoothActive.load(std::memory_order_acquire)) return;
    uint32_t targetElem = g_specZoneElemPtr.load(std::memory_order_relaxed);
    if (targetElem != 0 && reinterpret_cast<uint32_t>(thisPtr) == targetElem) {
        SehSmoothSpectatedZoneElem(targetElem, g_specHmsItemPtr.load(std::memory_order_relaxed), alpha);
    }
}

int __fastcall HookedCamMasterCompute(void* thisPtr, void* /*edx*/, void* outParams) {
    int res = g_origCamMasterCompute ? g_origCamMasterCompute(thisPtr, outParams) : 0;
    if (!res || !outParams) return res;
    if (!g_specSmoothActive.load(std::memory_order_acquire)) {
        g_camSmooth.initialized = false;
        return res;
    }
    uint32_t targetMaster = g_specCamMasterPtr.load(std::memory_order_relaxed);
    if (targetMaster != 0 && reinterpret_cast<uint32_t>(thisPtr) == targetMaster) {
        SehSmoothSpectatedCamera(targetMaster, reinterpret_cast<float*>(outParams));
    }
    return res;
}

std::string NormalizeGhostKey(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    for (unsigned char c : path) {
        if (c == '/') {
            out.push_back('\\');
        } else {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return out;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring out(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), needed);
    return out;
}

// Pure-POD SEH-guarded FID lookup matching TmForever.exe 0x005F1FE4..0x005F20E0 and 0x0049B5C4..0x0049B5D8.
uint32_t SehResolveFid(
    uint32_t moduleBase,
    uint32_t appPtr,
    const wchar_t* fullPathW,
    const wchar_t* relFromUserDataW,
    const wchar_t* relFromSubfolderW,
    const wchar_t* relFromDownloadedW,
    bool isReplay
) {
    if (!moduleBase || !IsValidPtr(appPtr) || !fullPathW || !fullPathW[0]) return 0;

    __try {
        auto ctorW = reinterpret_cast<FnFastStrCtorW>(moduleBase + g_rvas.fastStrIntCtorW);
        auto normFn = reinterpret_cast<FnFastStrNormPath>(moduleBase + g_rvas.fastStrIntNormPath);
        auto dtor = reinterpret_cast<FnFastStrDtor>(moduleBase + g_rvas.fastStrIntDtor);
        auto getRoot = reinterpret_cast<FnDriveGetRootFolder>(moduleBase + g_rvas.driveGetRootFolder);
        auto findFid = reinterpret_cast<FnFolderFindCreateFid>(moduleBase + g_rvas.folderFindOrCreateFid);
        auto getFidRel = reinterpret_cast<FnAppGetFidRelPath>(moduleBase + g_rvas.appGetFidRelPath);

        uint32_t fid = 0;

        // 1. Resolve via SystemEngine UserData drive (drive index 0x0B)
        uint32_t sysEngine = *reinterpret_cast<uint32_t*>(moduleBase + g_rvas.systemEngineGlobal);
        uint32_t rootFolder = 0;
        if (IsValidPtr(sysEngine)) {
            uint32_t driveCount = *reinterpret_cast<uint32_t*>(sysEngine + 0x20);
            uint32_t driveData = *reinterpret_cast<uint32_t*>(sysEngine + 0x24);
            if (driveCount > 0x0B && IsValidPtr(driveData)) {
                uint32_t drive = *reinterpret_cast<uint32_t*>(driveData + 0x0B * 4);
                if (IsValidPtr(drive)) {
                    rootFolder = getRoot(drive);
                }
            }
        }

        if (IsValidPtr(rootFolder)) {
            GameFastStringInt raw{};
            GameFastStringInt norm{};
            ctorW(&raw, fullPathW);
            normFn(&norm, &raw);

            // Try with create/scan=1 first so freshly downloaded files are indexed immediately
            fid = findFid(rootFolder, &norm, 1, 0);
            if (!IsValidPtr(fid)) {
                fid = findFid(rootFolder, &norm, 0, 0);
            }
            dtor(&norm);
            dtor(&raw);

            if (!IsValidPtr(fid) && relFromUserDataW && relFromUserDataW[0]) {
                GameFastStringInt rel{};
                ctorW(&rel, relFromUserDataW);
                fid = findFid(rootFolder, &rel, 1, 0);
                if (!IsValidPtr(fid)) {
                    fid = findFid(rootFolder, &rel, 0, 0);
                }
                dtor(&rel);
            }
        }

        // 2. Fallback via CGameCtnApp::0x148 relative FID lookup (rootEnum 5 = Replays)
        if (!IsValidPtr(fid) && isReplay && relFromSubfolderW && relFromSubfolderW[0]) {
            GameFastStringInt rel{};
            ctorW(&rel, relFromSubfolderW);
            fid = getFidRel(appPtr + kAppFidMgrOff, 5, &rel, 0, 1, 0);
            dtor(&rel);
        }

        // 3. Fallback via CTrackMania::0x2AC Downloaded folder
        if (!IsValidPtr(fid) && relFromDownloadedW && relFromDownloadedW[0]) {
            uint32_t dlFolder = *reinterpret_cast<uint32_t*>(appPtr + kAppDownloadedFolderOff);
            if (IsValidPtr(dlFolder)) {
                GameFastStringInt rel{};
                ctorW(&rel, relFromDownloadedW);
                fid = findFid(dlFolder, &rel, 1, 0);
                dtor(&rel);
            }
        }

        return IsValidPtr(fid) ? fid : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Exits the current race/submenu back to RunMainMenu (matching CTrackMania::OpenCmdLineFile 0x005E7643)
// and clears stale queued commands in app+0x3EC before enqueuing the new map/replay.
bool SehPrepareAppTransition(uint32_t moduleBase, uint32_t appPtr, uint32_t playgroundPtr, uint32_t* outExitRes) {
    if (!moduleBase || !IsValidPtr(appPtr)) return false;
    __try {
        auto clearQ = reinterpret_cast<FnClearCmdQueue>(moduleBase + g_rvas.clearCmdQueue);
        clearQ(appPtr + kAppCmdQueueOff);

        uint32_t exitRes = 0;
        uint32_t menuMgr = *reinterpret_cast<uint32_t*>(appPtr + kAppMenuManagerOff);
        if (IsValidPtr(menuMgr)) {
            uint32_t menuVt = *reinterpret_cast<uint32_t*>(menuMgr);
            if (IsValidPtr(menuVt)) {
                uint32_t exitFnAddr = *reinterpret_cast<uint32_t*>(menuVt + kMenuMgrVtableExitModeOff);
                if (IsValidPtr(exitFnAddr)) {
                    auto exitFn = reinterpret_cast<FnMenuExitMode>(exitFnAddr);
                    exitRes = exitFn(menuMgr);
                }
            }
            // If we are in a race with pause/dialog open where ExitMode returned 0,
            // signal the pause menu & race loop to exit back to RunMainMenu.
            if (exitRes == 0 && IsValidPtr(playgroundPtr)) {
                *reinterpret_cast<uint32_t*>(appPtr + kAppCanProcessCmdOff) = 1;
                *reinterpret_cast<uint32_t*>(appPtr + kAppAbortModeOff) = 1;
                *reinterpret_cast<uint32_t*>(menuMgr + kMenuMgrActionCodeOff) = 1;
            }
        }
        if (outExitRes) *outExitRes = exitRes;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehPlayChallenge(uint32_t moduleBase, uint32_t appPtr, uint32_t playgroundPtr, uint32_t fidPtr, uint32_t* outExitRes) {
    if (!IsValidPtr(appPtr) || !IsValidPtr(fidPtr)) return false;
    __try {
        SehPrepareAppTransition(moduleBase, appPtr, playgroundPtr, outExitRes);
        uint32_t vtable = *reinterpret_cast<uint32_t*>(appPtr);
        if (!IsValidPtr(vtable)) return false;
        uint32_t fnAddr = *reinterpret_cast<uint32_t*>(vtable + kAppVtablePlayChallengeOff);
        if (!IsValidPtr(fnAddr)) return false;
        auto fn = reinterpret_cast<FnAppPlayChallenge>(fnAddr);
        fn(appPtr, fidPtr, 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehOpenReplay(uint32_t moduleBase, uint32_t appPtr, uint32_t playgroundPtr, uint32_t fidPtr, uint32_t* outExitRes) {
    if (!IsValidPtr(appPtr) || !IsValidPtr(fidPtr)) return false;
    __try {
        SehPrepareAppTransition(moduleBase, appPtr, playgroundPtr, outExitRes);
        uint32_t vtable = *reinterpret_cast<uint32_t*>(appPtr);
        if (!IsValidPtr(vtable)) return false;
        uint32_t fnAddr = *reinterpret_cast<uint32_t*>(vtable + kAppVtableOpenReplayOff);
        if (!IsValidPtr(fnAddr)) return false;
        auto fn = reinterpret_cast<FnAppOpenReplay>(fnAddr);
        fn(appPtr, fidPtr, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Loads a .Replay.Gbx via 0x00484E90, appends its CGameCtnGhost* entries to RaceGhosts (+0x520),
// and spawns them immediately if a run is active. Returns number of ghosts added.
int SehLoadAndAddReplayGhosts(
    uint32_t moduleBase,
    uint32_t playgroundPtr,
    uint32_t raceStartTime,
    bool spawnImmediately,
    uint32_t fidPtr,
    uint32_t* outGhostPtrs,
    int maxOutGhosts
) {
    if (!moduleBase || !IsValidPtr(playgroundPtr) || !IsValidPtr(fidPtr) || !outGhostPtrs || maxOutGhosts <= 0) {
        return 0;
    }
    __try {
        auto loadReplay = reinterpret_cast<FnLoadReplayRecord>(moduleBase + g_rvas.loadReplayRecord);
        auto prepGhost = reinterpret_cast<FnPrepareGhost>(moduleBase + g_rvas.prepareGhost);
        auto pushSlot = reinterpret_cast<FnFastBufPushSlot>(moduleBase + g_rvas.fastBufPushSlot);
        auto addGhostToRace = reinterpret_cast<FnRaceAddGhostToRace>(moduleBase + g_rvas.raceAddGhostToRace);
        auto addRef = reinterpret_cast<FnMwNodRef>(moduleBase + g_rvas.mwNodAddRef);
        auto release = reinterpret_cast<FnMwNodRef>(moduleBase + g_rvas.mwNodRelease);

        uint32_t replayPtr = 0;
        uint32_t ok = loadReplay(&replayPtr, fidPtr, 7);
        if (!ok || !IsValidPtr(replayPtr)) {
            if (IsValidPtr(replayPtr)) release(replayPtr);
            return 0;
        }

        uint32_t gCount = *reinterpret_cast<uint32_t*>(replayPtr + kReplayGhostsCountOff);
        uint32_t gData = *reinterpret_cast<uint32_t*>(replayPtr + kReplayGhostsDataOff);
        int added = 0;

        if (gCount > 0 && gCount <= 32 && IsValidPtr(gData)) {
            for (uint32_t i = 0; i < gCount && added < maxOutGhosts; ++i) {
                uint32_t gPtr = *reinterpret_cast<uint32_t*>(gData + i * 4);
                if (!IsValidPtr(gPtr)) continue;

                prepGhost(&gPtr, 0);
                if (!IsValidPtr(gPtr)) continue;

                // Append into playground->RaceGhosts (+0x520)
                uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
                uint32_t* slot = pushSlot(playgroundPtr + kRaceGhostsCountOff);
                if (!slot) continue;
                *slot = 0;
                addRef(gPtr);
                *slot = gPtr;
                outGhostPtrs[added++] = gPtr;

                if (spawnImmediately && raceStartTime != 0 && raceStartTime != 0xFFFFFFFFu) {
                    addGhostToRace(playgroundPtr, gPtr, raceStartTime, 0, curLen);
                }
            }
        }

        release(replayPtr);
        return added;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Reads the live engine race clock matching Ghost::Tick2 (0x006769AC..0x006769C7) & StartRun (0x0047BBDC).
uint32_t SehGetChronoGameTime(uint32_t moduleBase, uint32_t playgroundPtr) {
    __try {
        if (moduleBase) {
            uint32_t chrono = *reinterpret_cast<uint32_t*>(moduleBase + g_rvas.chronoGlobal);
            if (IsValidPtr(chrono)) {
                uint32_t sub = *reinterpret_cast<uint32_t*>(chrono + 0x14);
                if (!IsValidPtr(sub)) {
                    sub = chrono + 0xA0;
                }
                auto getTimePtr = reinterpret_cast<FnChronoGetTimePtr>(moduleBase + g_rvas.chronoGetGameTime);
                uint32_t* tPtr = getTimePtr(sub);
                if (tPtr) {
                    return *tPtr;
                }
            }
        }
        if (IsValidPtr(playgroundPtr)) {
            return *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGameTimeOff);
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool SehSetCameraTargetMobilId(uint32_t moduleBase, uint32_t playerPtr, uint32_t targetMobilId) {
    if (!moduleBase || !IsValidPtr(playerPtr)) return false;
    __try {
        uint32_t camSet = *reinterpret_cast<uint32_t*>(playerPtr + kPlayerCameraSetOff);
        if (!IsValidPtr(camSet)) return false;
        auto setTarget = reinterpret_cast<FnCameraSetTargetId>(moduleBase + g_rvas.cameraSetTargetMobil);
        setTarget(camSet, targetMobilId);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehRestorePlayerCamera(uint32_t moduleBase, uint32_t playerPtr) {
    if (!moduleBase || !IsValidPtr(playerPtr)) return false;
    __try {
        uint32_t mobil = *reinterpret_cast<uint32_t*>(playerPtr + kPlayerMobilOff);
        if (!IsValidPtr(mobil)) return false;
        uint32_t mobilId = *reinterpret_cast<uint32_t*>(mobil + kMobilGameMobilIdOff);
        return SehSetCameraTargetMobilId(moduleBase, playerPtr, mobilId);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehResetPlayerCamera(uint32_t moduleBase, uint32_t playerPtr) {
    if (!moduleBase || !IsValidPtr(playerPtr)) return false;
    RequestSpectateSmoothReset();
    __try {
        uint32_t camSet = *reinterpret_cast<uint32_t*>(playerPtr + kPlayerCameraSetOff);
        if (!IsValidPtr(camSet)) return false;
        auto camReset = reinterpret_cast<FnCameraSetReset>(moduleBase + g_rvas.cameraSetReset);
        camReset(camSet);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSetPlayerCameraIndex(uint32_t moduleBase, uint32_t playerPtr, int32_t idx) {
    if (!moduleBase || !IsValidPtr(playerPtr) || idx < 0) return false;
    __try {
        uint32_t camSet = *reinterpret_cast<uint32_t*>(playerPtr + kPlayerCameraSetOff);
        if (!IsValidPtr(camSet)) return false;
        uint32_t camMaster = *reinterpret_cast<uint32_t*>(camSet + kCameraSetMasterOff);
        if (!IsValidPtr(camMaster)) return false;
        uint32_t count = *reinterpret_cast<uint32_t*>(camMaster + kCameraMasterCamsCountOff);
        if (count == 0 || count > 64 || static_cast<uint32_t>(idx) >= count) return false;
        *reinterpret_cast<uint32_t*>(camMaster + kCameraMasterTransitionOff) = 0;
        *reinterpret_cast<uint32_t*>(camMaster + kCameraMasterCurCamIdxOff) = static_cast<uint32_t>(idx);
        auto camReset = reinterpret_cast<FnCameraSetReset>(moduleBase + g_rvas.cameraSetReset);
        camReset(camSet);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void SehClearGhostOverrideTimes(uint32_t playgroundPtr, uint32_t extraGhostPtr) {
    __try {
        if (IsValidPtr(extraGhostPtr)) {
            *reinterpret_cast<uint32_t*>(extraGhostPtr + kGhostOverrideTimeOff) = 0xFFFFFFFFu;
        }
        if (!IsValidPtr(playgroundPtr)) return;
        uint32_t bestGhost = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceBestGhostOff);
        if (IsValidPtr(bestGhost)) {
            *reinterpret_cast<uint32_t*>(bestGhost + kGhostOverrideTimeOff) = 0xFFFFFFFFu;
        }
        uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
        uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
        if (curLen > 0 && curLen <= 128 && IsValidPtr(curData)) {
            uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
            for (uint32_t i = 0; i < curLen; ++i) {
                if (IsValidPtr(arr[i])) {
                    *reinterpret_cast<uint32_t*>(arr[i] + kGhostOverrideTimeOff) = 0xFFFFFFFFu;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SehApplyGhostScrubTime(uint32_t playgroundPtr, uint32_t specGhostPtr, uint32_t elapsedMs, bool syncAll) {
    __try {
        if (IsValidPtr(specGhostPtr)) {
            uint32_t st = *reinterpret_cast<uint32_t*>(specGhostPtr + kGhostStartTimeOff);
            if (st != 0xFFFFFFFFu) {
                *reinterpret_cast<uint32_t*>(specGhostPtr + kGhostOverrideTimeOff) = st + elapsedMs;
            }
        }
        if (!IsValidPtr(playgroundPtr)) return;

        uint32_t curGhost = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceCurrentGhostOff);
        uint32_t bestGhost = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceBestGhostOff);

        auto applyOne = [&](uint32_t gPtr) {
            if (!IsValidPtr(gPtr) || gPtr == specGhostPtr || gPtr == curGhost) return;
            if (!syncAll) {
                *reinterpret_cast<uint32_t*>(gPtr + kGhostOverrideTimeOff) = 0xFFFFFFFFu;
                return;
            }
            uint32_t st = *reinterpret_cast<uint32_t*>(gPtr + kGhostStartTimeOff);
            if (st != 0xFFFFFFFFu) {
                *reinterpret_cast<uint32_t*>(gPtr + kGhostOverrideTimeOff) = st + elapsedMs;
            }
        };

        if (IsValidPtr(bestGhost)) {
            applyOne(bestGhost);
        }
        uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
        uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
        if (curLen > 0 && curLen <= 128 && IsValidPtr(curData)) {
            uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
            for (uint32_t i = 0; i < curLen; ++i) {
                applyOne(arr[i]);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool SehRestartRace(uint32_t moduleBase, uint32_t playgroundPtr, uint32_t playerPtr) {
    if (!moduleBase || !IsValidPtr(playgroundPtr)) return false;
    __try {
        uint32_t vtable = *reinterpret_cast<uint32_t*>(playgroundPtr);
        if (!IsValidPtr(vtable)) return false;
        uint32_t fnAddr = *reinterpret_cast<uint32_t*>(vtable + kRaceVtableStartRunOff);
        if (!IsValidPtr(fnAddr)) return false;
        auto startRun = reinterpret_cast<FnRaceStartRun>(fnAddr);
        startRun(playgroundPtr, 0xFFFFFFFFu, 0xFFFFFFFFu);
        if (IsValidPtr(playerPtr)) {
            SehRestorePlayerCamera(moduleBase, playerPtr);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSpawnAndSpectateGhost(
    uint32_t moduleBase,
    uint32_t playgroundPtr,
    uint32_t playerPtr,
    uint32_t ghostPtr,
    uint32_t startTime,
    uint32_t* outMobilId,
    uint32_t* outDurationMs
) {
    if (!moduleBase || !IsValidPtr(playgroundPtr) || !IsValidPtr(playerPtr) || !IsValidPtr(ghostPtr)) {
        return false;
    }
    __try {
        int foundIdx = -1;
        uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
        uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
        if (curLen > 0 && curLen <= 128 && IsValidPtr(curData)) {
            uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
            for (uint32_t i = 0; i < curLen; ++i) {
                if (arr[i] == ghostPtr) {
                    foundIdx = static_cast<int>(i);
                    break;
                }
            }
        }

        uint32_t bestGhostPtr = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceBestGhostOff);
        bool isBestGhost = (IsValidPtr(bestGhostPtr) && ghostPtr == bestGhostPtr);
        if (foundIdx < 0 && !isBestGhost) return false;

        *reinterpret_cast<uint32_t*>(ghostPtr + kGhostOverrideTimeOff) = 0xFFFFFFFFu;
        auto addGhostToRace = reinterpret_cast<FnRaceAddGhostToRace>(moduleBase + g_rvas.raceAddGhostToRace);
        if (foundIdx >= 0) {
            addGhostToRace(playgroundPtr, ghostPtr, startTime, 0, static_cast<uint32_t>(foundIdx));
        } else {
            *reinterpret_cast<int32_t*>(playgroundPtr + kRaceBestGhostVisibleOff) = 1;
            addGhostToRace(playgroundPtr, ghostPtr, startTime, 1, 0);
        }

        uint32_t visMobil = *reinterpret_cast<uint32_t*>(ghostPtr + kGhostVisualMobilOff);
        if (!IsValidPtr(visMobil)) return false;
        uint32_t mobilId = *reinterpret_cast<uint32_t*>(visMobil + kMobilGameMobilIdOff);

        if (!SehSetCameraTargetMobilId(moduleBase, playerPtr, mobilId)) {
            return false;
        }

        uint32_t dur = *reinterpret_cast<uint32_t*>(ghostPtr + kGhostEventsDurationOff);
        if (dur == 0 || dur == 0xFFFFFFFFu) {
            dur = *reinterpret_cast<uint32_t*>(ghostPtr + kGhostRaceTimeOff);
            if (dur == 0xFFFFFFFFu) dur = 0;
        }
        if (outMobilId) *outMobilId = mobilId;
        if (outDurationMs) *outDurationMs = dur;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Checks whether all ghostPtrs are still present in RaceGhosts (+0x520) and properly spawned/synced.
// Returns:
//   0 = at least one ghost was wiped from RaceGhosts (caller should reload from disk)
//   1 = all ghosts present, alive, and synced to raceStartTime
//   2 = all ghosts present, and at least one was respawned/resynced cleanly
int SehVerifyAndRespawnGhosts(
    uint32_t moduleBase,
    uint32_t playgroundPtr,
    uint32_t raceStartTime,
    const uint32_t* ghostPtrs,
    int count,
    bool forceRespawn,
    uint32_t skipStartTimeGhostPtr
) {
    if (!moduleBase || !IsValidPtr(playgroundPtr) || !ghostPtrs || count <= 0) return 0;
    if (raceStartTime == 0 || raceStartTime == 0xFFFFFFFFu) return 1;
    __try {
        auto addGhostToRace = reinterpret_cast<FnRaceAddGhostToRace>(moduleBase + g_rvas.raceAddGhostToRace);
        uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
        uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
        if (curLen == 0 || curLen > 128 || !IsValidPtr(curData)) return 0;

        uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
        bool respawnedAny = false;
        for (int k = 0; k < count; ++k) {
            uint32_t gPtr = ghostPtrs[k];
            if (!IsValidPtr(gPtr)) return 0;

            int foundIdx = -1;
            for (uint32_t i = 0; i < curLen; ++i) {
                if (arr[i] == gPtr) {
                    foundIdx = static_cast<int>(i);
                    break;
                }
            }
            if (foundIdx < 0) return 0;

            uint32_t visCar = *reinterpret_cast<uint32_t*>(gPtr + kGhostVisualMobilOff);
            uint32_t taskPtr = *reinterpret_cast<uint32_t*>(gPtr + kGhostTaskOff);
            uint32_t gStartTime = *reinterpret_cast<uint32_t*>(gPtr + kGhostStartTimeOff);
            uint32_t isPlaying = *reinterpret_cast<uint32_t*>(gPtr + kGhostIsPlayingOff);

            if (gPtr == skipStartTimeGhostPtr) {
                continue;
            }
            if (forceRespawn || !IsValidPtr(visCar) || !IsValidPtr(taskPtr) || isPlaying == 0 || gStartTime != raceStartTime) {
                addGhostToRace(playgroundPtr, gPtr, raceStartTime, 0, static_cast<uint32_t>(foundIdx));
                respawnedAny = true;
            }
        }
        return respawnedAny ? 2 : 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void SehDespawnAndRemoveGhosts(
    uint32_t moduleBase,
    uint32_t playgroundPtr,
    const uint32_t* ghostPtrs,
    int count
) {
    if (!moduleBase || !IsValidPtr(playgroundPtr) || !ghostPtrs || count <= 0) return;
    __try {
        auto despawn = reinterpret_cast<FnGhostDespawn>(moduleBase + g_rvas.ghostDespawn);
        auto release = reinterpret_cast<FnMwNodRef>(moduleBase + g_rvas.mwNodRelease);

        for (int k = 0; k < count; ++k) {
            uint32_t target = ghostPtrs[k];
            if (!IsValidPtr(target)) continue;

            uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
            uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
            if (curLen == 0 || curLen > 128 || !IsValidPtr(curData)) continue;

            uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
            for (uint32_t i = 0; i < curLen; ++i) {
                if (arr[i] == target) {
                    despawn(target);
                    for (uint32_t j = i; j + 1 < curLen; ++j) {
                        arr[j] = arr[j + 1];
                    }
                    arr[curLen - 1] = 0;
                    *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff) = curLen - 1;
                    release(target);
                    break;
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int SehReadRaceGhostPtrs(uint32_t playgroundPtr, uint32_t* outPtrs, int maxOut) {
    if (!IsValidPtr(playgroundPtr) || !outPtrs || maxOut <= 0) return 0;
    int copied = 0;
    __try {
        uint32_t curLen = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsCountOff);
        uint32_t curData = *reinterpret_cast<uint32_t*>(playgroundPtr + kRaceGhostsDataOff);
        if (curLen == 0 || curLen > 128 || !IsValidPtr(curData)) return 0;
        uint32_t* arr = reinterpret_cast<uint32_t*>(curData);
        for (uint32_t i = 0; i < curLen && copied < maxOut; ++i) {
            if (IsValidPtr(arr[i])) {
                outPtrs[copied++] = arr[i];
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return copied;
}

bool SehSetVehicleLocation(uint32_t moduleBase, uint32_t vehiclePtr, const float rot[9], const float pos[3]) {
    if (!moduleBase || !IsValidPtr(vehiclePtr) || !rot || !pos) return false;
    __try {
        float iso4[12];
        for (int i = 0; i < 9; ++i) iso4[i] = rot[i];
        iso4[9] = pos[0];
        iso4[10] = pos[1];
        iso4[11] = pos[2];
        auto setLoc = reinterpret_cast<FnSceneMobilSetLoc>(moduleBase + g_rvas.sceneMobilSetLocation);
        setLoc(vehiclePtr, iso4, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehSetHmsItemKinematicOnly(uint32_t moduleBase, uint32_t hmsItemPtr, bool kinematic) {
    if (!moduleBase || !IsValidPtr(hmsItemPtr)) return false;
    __try {
        auto setKin = reinterpret_cast<FnHmsItemSetKinematic>(moduleBase + g_rvas.hmsItemSetKinematicOnly);
        setKin(hmsItemPtr, kinematic ? 1u : 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SehResetVehicleAndPhysics(uint32_t moduleBase, uint32_t vehiclePtr, uint32_t hmsItemPtr) {
    if (!moduleBase || !IsValidPtr(vehiclePtr)) return false;
    __try {
        // Preserve player's live held inputs across CSceneVehicle::Reset (0x007CB178 zeroes +0x50/+0x54/+0x58)
        float savedGas = *reinterpret_cast<const float*>(vehiclePtr + kVehicleInputGasOff);
        float savedBrake = *reinterpret_cast<const float*>(vehiclePtr + kVehicleInputBrakeOff);
        float savedSteer = *reinterpret_cast<const float*>(vehiclePtr + kVehicleInputSteerOff);

        // Call CSceneVehicleCar::Reset() + CHmsItem::Reset(), matching CTrackManiaRace::RespawnCar (0x0047BD14..0x0047BD29)
        auto carReset = reinterpret_cast<FnVoidThiscall>(moduleBase + g_rvas.vehicleCarReset);
        carReset(vehiclePtr);

        if (IsValidPtr(hmsItemPtr)) {
            auto itemReset = reinterpret_cast<FnVoidThiscall>(moduleBase + g_rvas.hmsItemReset);
            itemReset(hmsItemPtr);
            auto setKin = reinterpret_cast<FnHmsItemSetKinematic>(moduleBase + g_rvas.hmsItemSetKinematicOnly);
            setKin(hmsItemPtr, 0u);
        }

        *reinterpret_cast<float*>(vehiclePtr + kVehicleInputGasOff) = savedGas;
        *reinterpret_cast<float*>(vehiclePtr + kVehicleInputBrakeOff) = savedBrake;
        *reinterpret_cast<float*>(vehiclePtr + kVehicleInputSteerOff) = savedSteer;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// SEH-safe CMwId string lookup matching 0x00935290 / 0x00469700
std::string ReadMwIdString(uint32_t moduleBase, uint32_t mwId) {
    uint32_t tag = mwId & 0xC0000000u;
    if (tag != 0x40000000u && tag != 0x80000000u) {
        return {};
    }
    uint32_t masked = mwId & 0x3FFFFFFFu;
    uint32_t bucket = masked >> 16;
    uint32_t index = masked & 0xFFFFu;
    if (bucket >= 1024u) {
        return {};
    }

    uint32_t tablePtr = 0;
    if (!op::mem::ReadUInt32(moduleBase + g_rvas.mwIdTableGlobal, tablePtr) || !IsValidPtr(tablePtr)) {
        return {};
    }

    uint32_t bucketAddr = tablePtr + bucket * 8u + 0x0Cu;
    uint32_t count = 0;
    uint32_t offsetsPtr = 0;
    if (!op::mem::ReadUInt32(bucketAddr, count) || index >= count ||
        !op::mem::ReadUInt32(bucketAddr + 4u, offsetsPtr) || !IsValidPtr(offsetsPtr)) {
        return {};
    }

    uint32_t charOffset = 0;
    uint32_t charBufBase = 0;
    if (!op::mem::ReadUInt32(offsetsPtr + index * 4u, charOffset) ||
        !op::mem::ReadUInt32(tablePtr + 4u, charBufBase) || !IsValidPtr(charBufBase)) {
        return {};
    }

    return op::mem::ReadCString(charBufBase + charOffset, 128);
}

} // namespace

namespace op {

TMNFState& TMNFState::Instance() {
    static TMNFState instance;
    return instance;
}

void TMNFState::Init() {
    moduleBase_ = mem::GetMainModuleBase();
    moduleSize_ = mem::GetMainModuleSize();
    if (moduleSize_ == 0x00A62000u) {
        g_rvas = kRvas2120;
    } else {
        g_rvas = kRvas21126;
    }
    appStaticAddr_ = moduleBase_ + g_rvas.appGlobal;

    PWSTR docsPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docsPath)) && docsPath) {
        tracksDir_ = std::filesystem::path(docsPath) / L"TrackMania" / L"Tracks";
        CoTaskMemFree(docsPath);
    }

    std::ostringstream oss;
    oss << "TmForever.exe profile=" << g_rvas.profileName
        << " base=0x" << std::hex << moduleBase_
        << " size=0x" << moduleSize_
        << " g_pAppAddr=0x" << appStaticAddr_;
    Logger::Instance().Info("TMNFState", oss.str());
}

void TMNFState::InstallSpectateHooks() {
    if (g_spectateHooksInstalled || !moduleBase_) return;

    g_targetZoneElemInterp = reinterpret_cast<void*>(moduleBase_ + g_rvas.zoneElemInterpLocation);
    g_targetCamMasterCompute = reinterpret_cast<void*>(moduleBase_ + g_rvas.camMasterComputeParams);

    bool ok1 = (MH_CreateHook(
                    g_targetZoneElemInterp,
                    reinterpret_cast<void*>(&HookedZoneElemInterp),
                    reinterpret_cast<void**>(&g_origZoneElemInterp)) == MH_OK) &&
               (MH_EnableHook(g_targetZoneElemInterp) == MH_OK);

    bool ok2 = (MH_CreateHook(
                    g_targetCamMasterCompute,
                    reinterpret_cast<void*>(&HookedCamMasterCompute),
                    reinterpret_cast<void**>(&g_origCamMasterCompute)) == MH_OK) &&
               (MH_EnableHook(g_targetCamMasterCompute) == MH_OK);

    g_spectateHooksInstalled = ok1 || ok2;
    if (ok1 && ok2) {
        Logger::Instance().Info("TMNFState", "Spectate camera smoothing hooks installed.");
    } else {
        Logger::Instance().Warn(
            "TMNFState",
            "Spectate smoothing hooks partial/failed (zoneElem=" + std::to_string(ok1 ? 1 : 0) +
            " camMaster=" + std::to_string(ok2 ? 1 : 0) + ")"
        );
    }
}

void TMNFState::Shutdown() {
    ClearSpectateSmoothTargets();
    if (g_spectateHooksInstalled) {
        if (g_targetZoneElemInterp) {
            MH_DisableHook(g_targetZoneElemInterp);
            MH_RemoveHook(g_targetZoneElemInterp);
        }
        if (g_targetCamMasterCompute) {
            MH_DisableHook(g_targetCamMasterCompute);
            MH_RemoveHook(g_targetCamMasterCompute);
        }
        g_origZoneElemInterp = nullptr;
        g_origCamMasterCompute = nullptr;
        g_targetZoneElemInterp = nullptr;
        g_targetCamMasterCompute = nullptr;
        g_spectateHooksInstalled = false;
    }
}

bool TMNFState::SetBestGhostVisible(bool visible) {
    if (!IsValidPtr(telemetry_.playgroundPtr)) {
        return false;
    }
    if (mem::WriteInt32(telemetry_.playgroundPtr + kRaceBestGhostVisibleOff, visible ? 1 : 0)) {
        telemetry_.isBestGhostVisible = visible;
        return true;
    }
    return false;
}

namespace {

VehicleHistorySample InterpolateVehicleSamples(const VehicleHistorySample& a, const VehicleHistorySample& b, float alpha) {
    if (alpha <= 0.0f) return a;
    if (alpha >= 1.0f) return b;
    VehicleHistorySample out = (alpha < 0.5f) ? a : b;
    out.timeSec = a.timeSec + (b.timeSec - a.timeSec) * alpha;
    for (int i = 0; i < 3; ++i) {
        out.pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * alpha;
        out.vel[i] = a.vel[i] + (b.vel[i] - a.vel[i]) * alpha;
        out.angVel[i] = a.angVel[i] + (b.angVel[i] - a.angVel[i]) * alpha;
        out.localVel[i] = a.localVel[i] + (b.localVel[i] - a.localVel[i]) * alpha;
    }
    // Linearly blend 3x3 rotation basis and Gram-Schmidt orthonormalize preserving handedness
    float r[9];
    for (int i = 0; i < 9; ++i) {
        r[i] = a.rot[i] + (b.rot[i] - a.rot[i]) * alpha;
    }
    auto norm3 = [](float* v) {
        float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (len > 1e-6f) {
            v[0] /= len; v[1] /= len; v[2] /= len;
        }
    };
    auto dot3 = [](const float* u, const float* v) {
        return u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    };
    norm3(&r[0]);
    float d01 = dot3(&r[3], &r[0]);
    r[3] -= d01 * r[0]; r[4] -= d01 * r[1]; r[5] -= d01 * r[2];
    norm3(&r[3]);
    float c[3] = {
        r[1] * r[5] - r[2] * r[4],
        r[2] * r[3] - r[0] * r[5],
        r[0] * r[4] - r[1] * r[3]
    };
    if (dot3(c, &r[6]) < 0.0f) {
        c[0] = -c[0]; c[1] = -c[1]; c[2] = -c[2];
    }
    r[6] = c[0]; r[7] = c[1]; r[8] = c[2];
    for (int i = 0; i < 9; ++i) out.rot[i] = r[i];

    out.rpm = a.rpm + (b.rpm - a.rpm) * alpha;
    out.targetRpm = a.targetRpm + (b.targetRpm - a.targetRpm) * alpha;
    out.clutchSlip = a.clutchSlip + (b.clutchSlip - a.clutchSlip) * alpha;
    out.frontSpeedMs = a.frontSpeedMs + (b.frontSpeedMs - a.frontSpeedMs) * alpha;
    out.smoothedSteer = a.smoothedSteer + (b.smoothedSteer - a.smoothedSteer) * alpha;
    out.inputGas = a.inputGas + (b.inputGas - a.inputGas) * alpha;
    out.inputBrake = a.inputBrake + (b.inputBrake - a.inputBrake) * alpha;
    out.inputSteer = a.inputSteer + (b.inputSteer - a.inputSteer) * alpha;
    return out;
}

} // namespace

bool TMNFState::ApplyVehicleSample(
    const VehicleHistorySample& sample,
    bool restorePos,
    bool restoreVel,
    bool restoreEngine,
    bool applyInputs,
    bool useNativeSetLocation
) {
    if (!telemetry_.inRace || !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaPtr)) {
        return false;
    }

    bool okPos = true;
    if (restorePos) {
        if (useNativeSetLocation) {
            okPos = SehSetVehicleLocation(moduleBase_, telemetry_.vehiclePtr, sample.rot, sample.pos);
        } else {
            uint32_t prevStatePtr = 0;
            uint32_t curStatePtr = 0;
            mem::ReadUInt32(telemetry_.dynaPtr + kDynaPrevStateOff, prevStatePtr);
            mem::ReadUInt32(telemetry_.dynaPtr + kDynaCurStateOff, curStatePtr);
            if (IsValidPtr(curStatePtr)) {
                okPos = mem::WriteBytes(curStatePtr + kDynaStateRotOff, sample.rot, sizeof(sample.rot)) &&
                        mem::WriteBytes(curStatePtr + kDynaStatePosOff, sample.pos, sizeof(sample.pos));
            }
            if (IsValidPtr(prevStatePtr) && prevStatePtr != curStatePtr) {
                mem::WriteBytes(prevStatePtr + kDynaStateRotOff, sample.rot, sizeof(sample.rot));
                mem::WriteBytes(prevStatePtr + kDynaStatePosOff, sample.pos, sizeof(sample.pos));
            }
        }
    }

    bool okVel = true;
    if (restoreVel) {
        const float zero3[3] = {0.0f, 0.0f, 0.0f};
        uint32_t prevStatePtr = 0;
        uint32_t curStatePtr = 0;
        mem::ReadUInt32(telemetry_.dynaPtr + kDynaPrevStateOff, prevStatePtr);
        mem::ReadUInt32(telemetry_.dynaPtr + kDynaCurStateOff, curStatePtr);
        if (IsValidPtr(curStatePtr)) {
            okVel = mem::WriteBytes(curStatePtr + kDynaStateVelOff, sample.vel, sizeof(sample.vel)) &&
                    mem::WriteBytes(curStatePtr + kDynaStateAngVelOff, sample.angVel, sizeof(sample.angVel));
            mem::WriteBytes(curStatePtr + kDynaStateExtraVelOff, zero3, sizeof(zero3));
            mem::WriteBytes(curStatePtr + kDynaStateForceOff, zero3, sizeof(zero3));
            mem::WriteBytes(curStatePtr + kDynaStateTorqueOff, zero3, sizeof(zero3));
        }
        if (IsValidPtr(prevStatePtr) && prevStatePtr != curStatePtr) {
            mem::WriteBytes(prevStatePtr + kDynaStateVelOff, sample.vel, sizeof(sample.vel));
            mem::WriteBytes(prevStatePtr + kDynaStateAngVelOff, sample.angVel, sizeof(sample.angVel));
            mem::WriteBytes(prevStatePtr + kDynaStateExtraVelOff, zero3, sizeof(zero3));
            mem::WriteBytes(prevStatePtr + kDynaStateForceOff, zero3, sizeof(zero3));
            mem::WriteBytes(prevStatePtr + kDynaStateTorqueOff, zero3, sizeof(zero3));
        }
    }

    if (restoreEngine) {
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleGearStateOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleVisGearStateOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleSlideStateOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleIsSlidingOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleLastSlideOff, -1);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleSlideStartOff, -1);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleSlideDurOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleWallHitFlagOff, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleWallHitTimeOff, -1);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleIsFreeWheelOff, sample.isFreeWheeling);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleGearShiftFlag1Off, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleGearShiftFlag2Off, 0);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleIsReverseOff, sample.isReverse);
        mem::WriteInt32(telemetry_.vehiclePtr + kVehicleCurGearOff, sample.gear);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleRpmOff, sample.rpm);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleTargetRpmOff, sample.targetRpm);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleVisRpmOff, sample.rpm);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleClutchSlipOff, sample.clutchSlip > 0.1f ? sample.clutchSlip : 1.0f);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleGearChangeTimerOff, 0.0f);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleFrontSpeedMsOff, sample.frontSpeedMs);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleVisFrontSpeedMsOff, sample.localVel[2]);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleSmoothedSteerOff, sample.smoothedSteer);
        mem::WriteBytes(telemetry_.vehiclePtr + kVehicleLocalVelOff, sample.localVel, sizeof(sample.localVel));

        // Clear any stale wheel-slip flags accumulated during kinematic preroll
        uint32_t wheelCount = 0;
        uint32_t wheelData = 0;
        if (mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWheelsCountOff, wheelCount) &&
            wheelCount > 0 && wheelCount <= 8u &&
            mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWheelsDataOff, wheelData) &&
            IsValidPtr(wheelData)) {
            for (uint32_t wi = 0; wi < wheelCount; ++wi) {
                mem::WriteInt32(wheelData + wi * kVehicleWheelStride + kWheelIsSlippingOff, 0);
            }
        }
    }

    if (applyInputs) {
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleInputGasOff, sample.inputGas);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleInputBrakeOff, sample.inputBrake);
        mem::WriteFloat(telemetry_.vehiclePtr + kVehicleInputSteerOff, sample.inputSteer);
    }
    return okPos && okVel;
}

void TMNFState::RecordVehicleHistorySample() {
    if (!telemetry_.inRace || telemetry_.raceState != 1 || !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaStatePtr)) {
        return;
    }

    double nowQpc = GetMonotonicSec();
    if (!historyBaseInitialized_) {
        historyBaseQpcSec_ = nowQpc;
        historyBaseInitialized_ = true;
    }
    float relSec = static_cast<float>(nowQpc - historyBaseQpcSec_);
    if (!vehicleHistory_.empty() && (relSec - vehicleHistory_.back().timeSec) < 0.002f) {
        return;
    }

    VehicleHistorySample s{};
    s.timeSec = relSec;

    // Prefer CHmsZoneElem::Location (+0x18), which is TMNF's smooth frame-interpolated GmIso4
    // (avoids recording 100Hz physics staircase duplicates at high framerates).
    bool gotLoc = false;
    if (IsValidPtr(telemetry_.zoneElemPtr)) {
        float iso4[12] = {};
        if (mem::ReadBytes(telemetry_.zoneElemPtr + kZoneElemLocationOff, iso4, sizeof(iso4))) {
            for (int i = 0; i < 9; ++i) s.rot[i] = iso4[i];
            s.pos[0] = iso4[9];
            s.pos[1] = iso4[10];
            s.pos[2] = iso4[11];
            gotLoc = true;
        }
    }
    if (!gotLoc) {
        if (!mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateRotOff, s.rot, sizeof(s.rot)) ||
            !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStatePosOff, s.pos, sizeof(s.pos))) {
            return;
        }
    }
    if (!mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateVelOff, s.vel, sizeof(s.vel)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateAngVelOff, s.angVel, sizeof(s.angVel))) {
        return;
    }
    mem::ReadBytes(telemetry_.vehiclePtr + kVehicleLocalVelOff, s.localVel, sizeof(s.localVel));
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleRpmOff, s.rpm);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleTargetRpmOff, s.targetRpm);
    if (!mem::ReadFloat(telemetry_.vehiclePtr + kVehicleClutchSlipOff, s.clutchSlip) || !std::isfinite(s.clutchSlip) || s.clutchSlip <= 0.1f) {
        s.clutchSlip = 1.0f;
    }
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleFrontSpeedMsOff, s.frontSpeedMs);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleSmoothedSteerOff, s.smoothedSteer);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsReverseOff, s.isReverse);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleCurGearOff, s.gear);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsFreeWheelOff, s.isFreeWheeling);
    s.inputGas = telemetry_.inputGas;
    s.inputBrake = telemetry_.inputBrake;
    s.inputSteer = telemetry_.inputSteer;

    vehicleHistory_.push_back(s);
    const float maxKeepSec = 2.5f;
    while (vehicleHistory_.size() > 2 && (relSec - vehicleHistory_.front().timeSec) > maxKeepSec) {
        vehicleHistory_.pop_front();
    }
    if (vehicleHistory_.size() > 900) {
        vehicleHistory_.pop_front();
    }
}

void TMNFState::StepVehiclePreroll() {
    if (!prerollActive_) return;
    if (!telemetry_.inRace || telemetry_.raceState != 1 || telemetry_.inDialogs || IsSpectatingGhost()) {
        CancelVehiclePreroll();
        return;
    }
    auto it = savedStates_.find(prerollSlot_);
    if (it == savedStates_.end() || !it->second.valid || it->second.preroll.size() < 2) {
        CancelVehiclePreroll();
        return;
    }

    const auto& seq = it->second.preroll;
    prerollElapsedSec_ = static_cast<float>(GetMonotonicSec() - prerollStartQpcSec_);
    if (prerollElapsedSec_ < 0.0f) prerollElapsedSec_ = 0.0f;

    if (prerollElapsedSec_ >= prerollDuration_) {
        // Final handover frame: cleanly reset CSceneVehicleCar (wheels, suspension, drivetrain)
        // and CHmsItem/CHmsDyna (clearing any stale contacts/state accumulated during the 1s
        // kinematic preroll), re-enable physics, and apply the exact saved CP crossing state.
        uint32_t hmsItem = IsValidPtr(prerollHmsItemPtr_) ? prerollHmsItemPtr_ : telemetry_.hmsItemPtr;
        prerollHmsItemPtr_ = 0;
        float curIso4[12] = {};
        bool haveCurLoc = (!prerollRestorePos_ && IsValidPtr(telemetry_.zoneElemPtr) &&
                           mem::ReadBytes(telemetry_.zoneElemPtr + kZoneElemLocationOff, curIso4, sizeof(curIso4)));
        SehResetVehicleAndPhysics(moduleBase_, telemetry_.vehiclePtr, hmsItem);
        if (IsValidPtr(telemetry_.dynaPtr)) {
            uint32_t newCurState = 0;
            if (mem::ReadUInt32(telemetry_.dynaPtr + kDynaCurStateOff, newCurState) && IsValidPtr(newCurState)) {
                telemetry_.dynaStatePtr = newCurState;
            }
        }
        if (haveCurLoc) {
            SehSetVehicleLocation(moduleBase_, telemetry_.vehiclePtr, curIso4, curIso4 + 9);
        }
        ApplyVehicleSample(seq.back(), prerollRestorePos_, true, prerollRestoreEngine_, false, true);
        prerollActive_ = false;
        prerollSlot_ = -1;
        prerollCamResetFrames_ = 0;
        prerollElapsedSec_ = 0.0f;
        prerollDuration_ = 0.0f;
        handoverTraceActive_ = true;
        handoverSuppressWallHit_ = true;
        handoverStartQpcSec_ = GetMonotonicSec();
        handoverNextMarkIdx_ = 0;
        LogHandoverTraceSample("Handover", 0);
        return;
    }

    // Keep CHmsItem KinematicOnly active during preroll so 100Hz physics/gravity never fights
    // our smooth render-rate motion (eliminates all car & camera stuttering).
    if (IsValidPtr(telemetry_.hmsItemPtr)) {
        prerollHmsItemPtr_ = telemetry_.hmsItemPtr;
        SehSetHmsItemKinematicOnly(moduleBase_, prerollHmsItemPtr_, true);
    }

    float queryTime = prerollStartOffsetSec_ + prerollElapsedSec_;
    size_t idx = 0;
    while (idx + 1 < seq.size() && seq[idx + 1].timeSec < queryTime) {
        ++idx;
    }
    VehicleHistorySample interp = seq.back();
    if (idx + 1 < seq.size()) {
        float span = seq[idx + 1].timeSec - seq[idx].timeSec;
        float alpha = (span > 1e-5f) ? ((queryTime - seq[idx].timeSec) / span) : 0.0f;
        if (alpha < 0.0f) alpha = 0.0f;
        if (alpha > 1.0f) alpha = 1.0f;
        interp = InterpolateVehicleSamples(seq[idx], seq[idx + 1], alpha);
    }
    ApplyVehicleSample(interp, prerollRestorePos_, false, prerollRestoreEngine_, false, true);

    if (prerollCamResetFrames_ > 0 && IsValidPtr(telemetry_.playerPtr)) {
        SehResetPlayerCamera(moduleBase_, telemetry_.playerPtr);
        --prerollCamResetFrames_;
    }
}

bool TMNFState::CaptureVehicleState(int32_t slot) {
    if (!telemetry_.inRace || !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaStatePtr)) {
        return false;
    }
    VehicleStateSnapshot snap{};
    // Capture exact physics state from SHmsDynaState so pos, rot, vel, and angVel are
    // 100% consistent with the same physics tick (matching the immediate-control version).
    if (!mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateRotOff, snap.rot, sizeof(snap.rot)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStatePosOff, snap.pos, sizeof(snap.pos)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateVelOff, snap.vel, sizeof(snap.vel)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateAngVelOff, snap.angVel, sizeof(snap.angVel))) {
        return false;
    }
    mem::ReadBytes(telemetry_.vehiclePtr + kVehicleLocalVelOff, snap.localVel, sizeof(snap.localVel));
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleRpmOff, snap.rpm);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleTargetRpmOff, snap.targetRpm);
    if (!mem::ReadFloat(telemetry_.vehiclePtr + kVehicleClutchSlipOff, snap.clutchSlip) || !std::isfinite(snap.clutchSlip) || snap.clutchSlip <= 0.1f) {
        snap.clutchSlip = 1.0f;
    }
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleFrontSpeedMsOff, snap.frontSpeedMs);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleSmoothedSteerOff, snap.smoothedSteer);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsReverseOff, snap.isReverse);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleCurGearOff, snap.gear);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsFreeWheelOff, snap.isFreeWheeling);
    snap.speedKmh = std::sqrt(snap.vel[0] * snap.vel[0] + snap.vel[1] * snap.vel[1] + snap.vel[2] * snap.vel[2]) * 3.6f;

    // Copy up to 2.5s of smooth rolling history leading right up to this checkpoint crossing
    double nowQpc = GetMonotonicSec();
    float curRelSec = historyBaseInitialized_ ? static_cast<float>(nowQpc - historyBaseQpcSec_) : 0.0f;

    VehicleHistorySample curSample{};
    curSample.timeSec = curRelSec;
    for (int i = 0; i < 9; ++i) curSample.rot[i] = snap.rot[i];
    for (int i = 0; i < 3; ++i) {
        curSample.pos[i] = snap.pos[i];
        curSample.vel[i] = snap.vel[i];
        curSample.angVel[i] = snap.angVel[i];
        curSample.localVel[i] = snap.localVel[i];
    }
    curSample.rpm = snap.rpm;
    curSample.targetRpm = snap.targetRpm;
    curSample.clutchSlip = snap.clutchSlip;
    curSample.frontSpeedMs = snap.frontSpeedMs;
    curSample.smoothedSteer = snap.smoothedSteer;
    curSample.isReverse = snap.isReverse;
    curSample.gear = snap.gear;
    curSample.isFreeWheeling = snap.isFreeWheeling;
    curSample.inputGas = telemetry_.inputGas;
    curSample.inputBrake = telemetry_.inputBrake;
    curSample.inputSteer = telemetry_.inputSteer;

    if (!vehicleHistory_.empty()) {
        float baseTime = vehicleHistory_.front().timeSec;
        snap.preroll.reserve(vehicleHistory_.size() + 1);
        for (const auto& h : vehicleHistory_) {
            VehicleHistorySample rel = h;
            rel.timeSec -= baseTime;
            snap.preroll.push_back(rel);
        }
        curSample.timeSec -= baseTime;
        if (snap.preroll.empty() || curSample.timeSec > snap.preroll.back().timeSec + 0.001f) {
            snap.preroll.push_back(curSample);
        } else {
            snap.preroll.back() = curSample;
        }
    } else {
        curSample.timeSec = 0.0f;
        snap.preroll.push_back(curSample);
    }

    snap.valid = true;
    savedStates_[slot] = std::move(snap);
    LogHandoverTraceSample("Capture", slot);
    return true;
}

void TMNFState::LogHandoverTraceSample(const char* tag, int32_t elapsedMs) {
    if (!IsValidPtr(telemetry_.vehiclePtr)) return;

    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    if (IsValidPtr(telemetry_.dynaStatePtr)) {
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStatePosOff + 0, px);
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStatePosOff + 4, py);
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStatePosOff + 8, pz);
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStateVelOff + 0, vx);
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStateVelOff + 4, vy);
        mem::ReadFloat(telemetry_.dynaStatePtr + kDynaStateVelOff + 8, vz);
    }
    float spdKmh = std::sqrt(vx * vx + vy * vy + vz * vz) * 3.6f;

    float fspdMs = 0.0f, localVelZ = 0.0f, gas = 0.0f, brk = 0.0f;
    float rpm = 0.0f, trpm = 0.0f, cs = 0.0f, gt = 0.0f, t1e8 = 0.0f, steer = 0.0f;
    int32_t gear = 0, gs = 0, sl = 0, fw = 0, rev = 0, dmode = -1, wh = 0;
    uint32_t flags = 0, hmsFlags = 0, wht = 0xFFFFFFFFu;

    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleFrontSpeedMsOff, fspdMs);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleLocalVelOff + 8, localVelZ);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleInputGasOff, gas);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleInputBrakeOff, brk);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleInputSteerOff, steer);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleCurGearOff, gear);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleGearStateOff, gs);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleGearChangeTimerOff, gt);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleRpmOff, rpm);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleTargetRpmOff, trpm);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleClutchSlipOff, cs);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleSlideStateOff, sl);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsFreeWheelOff, fw);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsReverseOff, rev);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleWallHitFlagOff, wh);
    mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWallHitTimeOff, wht);
    mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleFlagsOff, flags);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleTimer1E8Off, t1e8);
    if (IsValidPtr(telemetry_.hmsItemPtr)) {
        mem::ReadUInt32(telemetry_.hmsItemPtr + kHmsItemFlagsOff, hmsFlags);
    }
    if (IsValidPtr(telemetry_.dynaPtr)) {
        mem::ReadInt32(telemetry_.dynaPtr + kDynaModeOff, dmode);
    }

    uint32_t wgMask = 0, wsMask = 0, wCount = 0, wData = 0;
    uint16_t mats[4] = {0, 0, 0, 0};
    if (mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWheelsCountOff, wCount) &&
        wCount > 0 && wCount <= 8u &&
        mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWheelsDataOff, wData) &&
        IsValidPtr(wData)) {
        for (uint32_t i = 0; i < wCount; ++i) {
            int32_t og = 0, sp = 0;
            mem::ReadInt32(wData + i * kVehicleWheelStride + kWheelOnGroundOff, og);
            mem::ReadInt32(wData + i * kVehicleWheelStride + kWheelIsSlippingOff, sp);
            if (og != 0) wgMask |= (1u << i);
            if (sp != 0) wsMask |= (1u << i);
            if (i < 4) {
                uint16_t m = 0;
                mem::ReadBytes(wData + i * kVehicleWheelStride + kWheelSurfaceIdOff, &m, sizeof(m));
                mats[i] = m;
            }
        }
    }

    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "%s(%d) spd=%.1f lz=%.1f py=%.2f vy=%.2f gas=%.2f brk=%.2f st=%.2f g=%d gs=%d rpm=%.0f trpm=%.0f wh=%d wht=0x%X wg=0x%X ws=0x%X mat=%u/%u/%u/%u",
        tag, elapsedMs, spdKmh, localVelZ * 3.6f, py, vy,
        gas, brk, steer, gear, gs, rpm, trpm, wh, wht,
        wgMask, wsMask,
        static_cast<unsigned>(mats[0]), static_cast<unsigned>(mats[1]),
        static_cast<unsigned>(mats[2]), static_cast<unsigned>(mats[3])
    );
    Logger::Instance().Info("FlyingRespawn", buf);
}

void TMNFState::StepHandoverTrace() {
    if (!handoverTraceActive_) return;
    if (!telemetry_.inRace || telemetry_.raceState != 1 || prerollActive_) {
        handoverTraceActive_ = false;
        handoverSuppressWallHit_ = false;
        return;
    }
    int32_t elapsedMs = static_cast<int32_t>((GetMonotonicSec() - handoverStartQpcSec_) * 1000.0);

    // Suppress spurious wall/curb-hit 500ms slowdown penalty (0x007C0D2E -> 0x007BEA87..0x007BEB85)
    // triggered during the brief suspension-settling window right after handover.
    if (handoverSuppressWallHit_ && elapsedMs <= 120 && IsValidPtr(telemetry_.vehiclePtr)) {
        uint32_t wht = 0xFFFFFFFFu;
        int32_t wh = 0;
        mem::ReadUInt32(telemetry_.vehiclePtr + kVehicleWallHitTimeOff, wht);
        mem::ReadInt32(telemetry_.vehiclePtr + kVehicleWallHitFlagOff, wh);
        if (wht != 0xFFFFFFFFu || wh != 0) {
            mem::WriteInt32(telemetry_.vehiclePtr + kVehicleWallHitFlagOff, 0);
            mem::WriteInt32(telemetry_.vehiclePtr + kVehicleWallHitTimeOff, -1);
            char sbuf[128];
            std::snprintf(sbuf, sizeof(sbuf), "Suppressed spurious wall-hit slowdown at +%dms (wh=%d wht=0x%X)", elapsedMs, wh, wht);
            Logger::Instance().Info("FlyingRespawn", sbuf);
        }
    } else if (elapsedMs > 120) {
        handoverSuppressWallHit_ = false;
    }

    static constexpr int32_t kMarksMs[] = {25, 60, 100, 150, 220, 320, 450, 650, 900, 1200};
    constexpr size_t kNumMarks = sizeof(kMarksMs) / sizeof(kMarksMs[0]);
    if (handoverNextMarkIdx_ < kNumMarks && elapsedMs >= kMarksMs[handoverNextMarkIdx_]) {
        LogHandoverTraceSample("Post", elapsedMs);
        while (handoverNextMarkIdx_ < kNumMarks && elapsedMs >= kMarksMs[handoverNextMarkIdx_]) {
            ++handoverNextMarkIdx_;
        }
    }
    if (handoverNextMarkIdx_ >= kNumMarks) {
        handoverTraceActive_ = false;
        handoverSuppressWallHit_ = false;
    }
}

bool TMNFState::RestoreVehicleState(int32_t slot, bool restorePos, bool restoreVel, bool restoreEngine) {
    auto it = savedStates_.find(slot);
    if (it == savedStates_.end() || !it->second.valid) {
        return false;
    }
    CancelVehiclePreroll();
    const VehicleStateSnapshot& snap = it->second;
    VehicleHistorySample s{};
    for (int i = 0; i < 9; ++i) s.rot[i] = snap.rot[i];
    for (int i = 0; i < 3; ++i) {
        s.pos[i] = snap.pos[i];
        s.vel[i] = snap.vel[i];
        s.angVel[i] = snap.angVel[i];
        s.localVel[i] = snap.localVel[i];
    }
    s.rpm = snap.rpm;
    s.targetRpm = snap.targetRpm;
    s.clutchSlip = snap.clutchSlip;
    s.frontSpeedMs = snap.frontSpeedMs;
    s.smoothedSteer = snap.smoothedSteer;
    s.isReverse = snap.isReverse;
    s.gear = snap.gear;
    s.isFreeWheeling = snap.isFreeWheeling;
    bool ok = ApplyVehicleSample(s, restorePos, restoreVel, restoreEngine, false, true);
    if (ok && restorePos && IsValidPtr(telemetry_.playerPtr)) {
        SehResetPlayerCamera(moduleBase_, telemetry_.playerPtr);
    }
    if (ok) {
        handoverTraceActive_ = true;
        handoverSuppressWallHit_ = true;
        handoverStartQpcSec_ = GetMonotonicSec();
        handoverNextMarkIdx_ = 0;
        LogHandoverTraceSample("Restore", 0);
    }
    return ok;
}

bool TMNFState::StartVehiclePreroll(int32_t slot, float durationSec, bool restorePos, bool restoreEngine) {
    auto it = savedStates_.find(slot);
    if (it == savedStates_.end() || !it->second.valid) {
        return false;
    }
    if (!telemetry_.inRace || !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaPtr)) {
        return false;
    }
    const auto& seq = it->second.preroll;
    float totalSpan = (!seq.empty()) ? seq.back().timeSec : 0.0f;
    if (durationSec <= 0.02f || seq.size() < 2 || totalSpan < 0.06f) {
        return RestoreVehicleState(slot, restorePos, true, restoreEngine);
    }

    float actualDur = (durationSec < totalSpan) ? durationSec : totalSpan;
    prerollActive_ = true;
    prerollSlot_ = slot;
    prerollStartOffsetSec_ = totalSpan - actualDur;
    prerollStartQpcSec_ = GetMonotonicSec();
    prerollElapsedSec_ = 0.0f;
    prerollDuration_ = actualDur;
    prerollRestorePos_ = restorePos;
    prerollRestoreEngine_ = restoreEngine;
    prerollCamResetFrames_ = 1;

    if (IsValidPtr(telemetry_.hmsItemPtr)) {
        prerollHmsItemPtr_ = telemetry_.hmsItemPtr;
        SehSetHmsItemKinematicOnly(moduleBase_, prerollHmsItemPtr_, true);
    }

    // Immediately place car at start of preroll and snap camera directly behind it
    size_t idx = 0;
    while (idx + 1 < seq.size() && seq[idx + 1].timeSec < prerollStartOffsetSec_) {
        ++idx;
    }
    VehicleHistorySample startSample = seq[idx];
    if (idx + 1 < seq.size()) {
        float span = seq[idx + 1].timeSec - seq[idx].timeSec;
        float alpha = (span > 1e-5f) ? ((prerollStartOffsetSec_ - seq[idx].timeSec) / span) : 0.0f;
        if (alpha < 0.0f) alpha = 0.0f;
        if (alpha > 1.0f) alpha = 1.0f;
        startSample = InterpolateVehicleSamples(seq[idx], seq[idx + 1], alpha);
    }
    ApplyVehicleSample(startSample, restorePos, false, restoreEngine, false, true);
    if (IsValidPtr(telemetry_.playerPtr)) {
        SehResetPlayerCamera(moduleBase_, telemetry_.playerPtr);
    }
    return true;
}

void TMNFState::CancelVehiclePreroll() {
    if (IsValidPtr(prerollHmsItemPtr_)) {
        SehSetHmsItemKinematicOnly(moduleBase_, prerollHmsItemPtr_, false);
        prerollHmsItemPtr_ = 0;
    } else if (prerollActive_ && IsValidPtr(telemetry_.hmsItemPtr)) {
        SehSetHmsItemKinematicOnly(moduleBase_, telemetry_.hmsItemPtr, false);
    }
    prerollActive_ = false;
    prerollSlot_ = -1;
    prerollCamResetFrames_ = 0;
    prerollElapsedSec_ = 0.0f;
    prerollDuration_ = 0.0f;
}

float TMNFState::GetVehiclePrerollRemaining() const {
    if (!prerollActive_) return 0.0f;
    float rem = prerollDuration_ - prerollElapsedSec_;
    return (rem > 0.0f) ? rem : 0.0f;
}

void TMNFState::ClearVehicleStates() {
    CancelVehiclePreroll();
    savedStates_.clear();
    vehicleHistory_.clear();
    historyBaseInitialized_ = false;
    historyBaseQpcSec_ = 0.0;
}

bool TMNFState::HasVehicleState(int32_t slot) const {
    auto it = savedStates_.find(slot);
    return it != savedStates_.end() && it->second.valid;
}

float TMNFState::GetVehicleStateSpeedKmh(int32_t slot) const {
    auto it = savedStates_.find(slot);
    return (it != savedStates_.end() && it->second.valid) ? it->second.speedKmh : 0.0f;
}

void TMNFState::MarkRunInvalidForFinish() {
    if (!telemetry_.inRace || !IsValidPtr(telemetry_.playerInfoPtr)) {
        return;
    }
    runInvalidated_ = true;

    // On the final lap while Running, mark the Finish slot (last entry of CrossedFlags at +0x324)
    // as already crossed so 0x0047E22C rejects Finish and TMNF cannot record a real time, PB, or medal.
    if (telemetry_.raceState == 1) {
        int32_t laps = telemetry_.lapCount > 0 ? telemetry_.lapCount : 1;
        if (telemetry_.curLap + 1 >= laps) {
            uint32_t flagsLen = 0;
            uint32_t flagsData = 0;
            if (mem::ReadUInt32(telemetry_.playerInfoPtr + kInfoCrossedFlagsCountOff, flagsLen) &&
                flagsLen > 0 && flagsLen <= 1024u &&
                mem::ReadUInt32(telemetry_.playerInfoPtr + kInfoCrossedFlagsDataOff, flagsData) &&
                IsValidPtr(flagsData)) {
                mem::WriteInt32(flagsData + (flagsLen - 1u) * 4u, 1);
            }
        }
    }
}

const std::vector<RunRewindSample>* TMNFState::GetRewindTape(int32_t tape) const {
    if (tape == 0) return &curRunTape_;
    if (tape == 1) return &prevRunTape_;
    return nullptr;
}

void TMNFState::ArchiveCurrentRewindTape() {
    if (curRunTape_.size() >= 15) {
        prevRunTape_ = std::move(curRunTape_);
    }
    curRunTape_.clear();
    rewindLastRaceTimeMs_ = -1;
    rewindLastRecordQpc_ = 0.0;
}

void TMNFState::ClearRewindTapes() {
    RewindCancelPreview();
    curRunTape_.clear();
    prevRunTape_.clear();
    rewindLastRaceTimeMs_ = -1;
    rewindLastRecordQpc_ = 0.0;
}

void TMNFState::RecordRewindTapeSample() {
    if (!telemetry_.inRace || telemetry_.raceState != 1 || telemetry_.inDialogs ||
        prerollActive_ || rewindPreviewActive_ || IsSpectatingGhost()) {
        return;
    }
    if (!IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaStatePtr)) {
        return;
    }

    double nowQpc = GetMonotonicSec();
    if (rewindLastRecordQpc_ > 0.0 && (nowQpc - rewindLastRecordQpc_) < 0.020) {
        return; // 50 Hz recording
    }
    rewindLastRecordQpc_ = nowQpc;

    RunRewindSample rs{};
    VehicleHistorySample& s = rs.state;
    s.timeSec = static_cast<float>(telemetry_.raceTimeMs) * 0.001f;

    if (!mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateRotOff, s.rot, sizeof(s.rot)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStatePosOff, s.pos, sizeof(s.pos)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateVelOff, s.vel, sizeof(s.vel)) ||
        !mem::ReadBytes(telemetry_.dynaStatePtr + kDynaStateAngVelOff, s.angVel, sizeof(s.angVel))) {
        return;
    }
    mem::ReadBytes(telemetry_.vehiclePtr + kVehicleLocalVelOff, s.localVel, sizeof(s.localVel));
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleRpmOff, s.rpm);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleTargetRpmOff, s.targetRpm);
    if (!mem::ReadFloat(telemetry_.vehiclePtr + kVehicleClutchSlipOff, s.clutchSlip) ||
        !std::isfinite(s.clutchSlip) || s.clutchSlip <= 0.1f) {
        s.clutchSlip = 1.0f;
    }
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleFrontSpeedMsOff, s.frontSpeedMs);
    mem::ReadFloat(telemetry_.vehiclePtr + kVehicleSmoothedSteerOff, s.smoothedSteer);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsReverseOff, s.isReverse);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleCurGearOff, s.gear);
    mem::ReadInt32(telemetry_.vehiclePtr + kVehicleIsFreeWheelOff, s.isFreeWheeling);
    s.inputGas = telemetry_.inputGas;
    s.inputBrake = telemetry_.inputBrake;
    s.inputSteer = telemetry_.inputSteer;

    rs.raceTimeMs = telemetry_.raceTimeMs;
    rs.curCheckpoint = telemetry_.curCheckpoint;
    rs.speedKmh = std::sqrt(s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]) * 3.6f;

    constexpr size_t kMaxTapeSamples = 15000; // 5 minutes at 50 Hz
    if (curRunTape_.size() >= kMaxTapeSamples) {
        curRunTape_.erase(curRunTape_.begin(), curRunTape_.begin() + 1000);
    }
    curRunTape_.push_back(rs);
    rewindLastRaceTimeMs_ = telemetry_.raceTimeMs;
}

int32_t TMNFState::GetRewindSampleCount(int32_t tape) const {
    const auto* vec = GetRewindTape(tape);
    return vec ? static_cast<int32_t>(vec->size()) : 0;
}

int32_t TMNFState::GetRewindSampleRaceTimeMs(int32_t tape, int32_t idx) const {
    const auto* vec = GetRewindTape(tape);
    if (!vec || idx < 0 || static_cast<size_t>(idx) >= vec->size()) return 0;
    return (*vec)[static_cast<size_t>(idx)].raceTimeMs;
}

float TMNFState::GetRewindSampleSpeedKmh(int32_t tape, int32_t idx) const {
    const auto* vec = GetRewindTape(tape);
    if (!vec || idx < 0 || static_cast<size_t>(idx) >= vec->size()) return 0.0f;
    return (*vec)[static_cast<size_t>(idx)].speedKmh;
}

int32_t TMNFState::GetRewindSampleCheckpoint(int32_t tape, int32_t idx) const {
    const auto* vec = GetRewindTape(tape);
    if (!vec || idx < 0 || static_cast<size_t>(idx) >= vec->size()) return 0;
    return (*vec)[static_cast<size_t>(idx)].curCheckpoint;
}

int32_t TMNFState::FindRewindSampleByTimeMs(int32_t tape, int32_t targetTimeMs) const {
    const auto* vec = GetRewindTape(tape);
    if (!vec || vec->empty()) return -1;
    if (targetTimeMs <= vec->front().raceTimeMs) return 0;
    if (targetTimeMs >= vec->back().raceTimeMs) return static_cast<int32_t>(vec->size() - 1);
    size_t lo = 0;
    size_t hi = vec->size() - 1;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if ((*vec)[mid].raceTimeMs < targetTimeMs) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return static_cast<int32_t>(lo);
}

bool TMNFState::RewindPreview(int32_t tape, int32_t sampleIdx) {
    const auto* vec = GetRewindTape(tape);
    if (!vec || sampleIdx < 0 || static_cast<size_t>(sampleIdx) >= vec->size()) {
        return false;
    }
    if (!telemetry_.inRace || telemetry_.raceState != 1 ||
        !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaPtr)) {
        return false;
    }

    MarkRunInvalidForFinish();
    CancelVehiclePreroll();

    if (IsValidPtr(telemetry_.hmsItemPtr)) {
        rewindPreviewHmsItemPtr_ = telemetry_.hmsItemPtr;
        SehSetHmsItemKinematicOnly(moduleBase_, rewindPreviewHmsItemPtr_, true);
    }
    rewindPreviewActive_ = true;

    const auto& s = (*vec)[static_cast<size_t>(sampleIdx)].state;
    ApplyVehicleSample(s, true, false, true, false, true);
    if (IsValidPtr(telemetry_.playerPtr)) {
        SehResetPlayerCamera(moduleBase_, telemetry_.playerPtr);
    }
    return true;
}

void TMNFState::RewindCancelPreview() {
    if (IsValidPtr(rewindPreviewHmsItemPtr_)) {
        SehSetHmsItemKinematicOnly(moduleBase_, rewindPreviewHmsItemPtr_, false);
        rewindPreviewHmsItemPtr_ = 0;
    } else if (rewindPreviewActive_ && IsValidPtr(telemetry_.hmsItemPtr)) {
        SehSetHmsItemKinematicOnly(moduleBase_, telemetry_.hmsItemPtr, false);
    }
    rewindPreviewActive_ = false;
}

bool TMNFState::RewindResume(int32_t tape, int32_t sampleIdx, float prerollSec) {
    const auto* vec = GetRewindTape(tape);
    if (!vec || sampleIdx < 0 || static_cast<size_t>(sampleIdx) >= vec->size()) {
        return false;
    }
    if (!telemetry_.inRace || telemetry_.raceState != 1 ||
        !IsValidPtr(telemetry_.vehiclePtr) || !IsValidPtr(telemetry_.dynaPtr)) {
        return false;
    }

    MarkRunInvalidForFinish();
    RewindCancelPreview();
    CancelVehiclePreroll();

    const size_t targetIdx = static_cast<size_t>(sampleIdx);
    const RunRewindSample& target = (*vec)[targetIdx];

    VehicleStateSnapshot snap{};
    for (int i = 0; i < 9; ++i) snap.rot[i] = target.state.rot[i];
    for (int i = 0; i < 3; ++i) {
        snap.pos[i] = target.state.pos[i];
        snap.vel[i] = target.state.vel[i];
        snap.angVel[i] = target.state.angVel[i];
        snap.localVel[i] = target.state.localVel[i];
    }
    snap.rpm = target.state.rpm;
    snap.targetRpm = target.state.targetRpm;
    snap.clutchSlip = target.state.clutchSlip;
    snap.frontSpeedMs = target.state.frontSpeedMs;
    snap.smoothedSteer = target.state.smoothedSteer;
    snap.isReverse = target.state.isReverse;
    snap.gear = target.state.gear;
    snap.isFreeWheeling = target.state.isFreeWheeling;
    snap.speedKmh = target.speedKmh;

    float wantedSpan = (prerollSec > 0.02f) ? (prerollSec + 0.15f) : 0.0f;
    size_t startIdx = targetIdx;
    if (wantedSpan > 0.0f) {
        float minTime = target.state.timeSec - wantedSpan;
        while (startIdx > 0 && (*vec)[startIdx - 1].state.timeSec >= minTime) {
            --startIdx;
        }
    }

    float baseTime = (*vec)[startIdx].state.timeSec;
    snap.preroll.reserve(targetIdx - startIdx + 1);
    for (size_t i = startIdx; i <= targetIdx; ++i) {
        VehicleHistorySample h = (*vec)[i].state;
        h.timeSec = std::max(0.0f, h.timeSec - baseTime);
        if (!snap.preroll.empty() && h.timeSec <= snap.preroll.back().timeSec) {
            h.timeSec = snap.preroll.back().timeSec + 0.020f;
        }
        snap.preroll.push_back(h);
    }
    snap.valid = true;

    constexpr int32_t kRewindSlot = -7777;
    savedStates_[kRewindSlot] = std::move(snap);

    // Sync current run tape to the resumed point so further rewinds continue seamlessly
    if (tape == 0) {
        if (targetIdx + 1 < curRunTape_.size()) {
            curRunTape_.resize(targetIdx + 1);
        }
    } else if (tape == 1) {
        curRunTape_.assign(prevRunTape_.begin(), prevRunTape_.begin() + static_cast<ptrdiff_t>(targetIdx + 1));
    }

    return StartVehiclePreroll(kRewindSlot, prerollSec, true, true);
}

bool TMNFState::LoadMapNow(const std::string& fullGbxPath) {
    if (fullGbxPath.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(fullGbxPath, ec)) {
        std::lock_guard<std::mutex> lock(actionMtx_);
        lastLoaderStatus_ = "Map file not found on disk";
        return false;
    }
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::LoadMap, fullGbxPath});
    lastLoaderStatus_ = "Loading map...";
    return true;
}

bool TMNFState::WatchReplay(const std::string& fullReplayPath) {
    if (fullReplayPath.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(fullReplayPath, ec)) {
        std::lock_guard<std::mutex> lock(actionMtx_);
        lastLoaderStatus_ = "Replay file not found on disk";
        return false;
    }
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::WatchReplay, fullReplayPath});
    lastLoaderStatus_ = "Opening replay...";
    return true;
}

bool TMNFState::AddReplayGhost(const std::string& fullReplayPath, bool spectate) {
    if (fullReplayPath.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(fullReplayPath, ec)) {
        std::lock_guard<std::mutex> lock(actionMtx_);
        lastLoaderStatus_ = "Replay file not found on disk";
        return false;
    }
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::AddGhost, fullReplayPath, spectate});
    lastLoaderStatus_ = spectate ? "Loading & spectating ghost..." : "Adding ghost...";
    return true;
}

bool TMNFState::RemoveReplayGhost(const std::string& fullReplayPath) {
    if (fullReplayPath.empty()) return false;
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::RemoveGhost, fullReplayPath, false});
    return true;
}

void TMNFState::ClearAddedGhosts() {
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::ClearGhosts, "", false});
}

bool TMNFState::HasAddedGhost(const std::string& fullReplayPath) const {
    std::string key = NormalizeGhostKey(fullReplayPath);
    std::lock_guard<std::mutex> lock(actionMtx_);
    for (const auto& p : enabledGhostPaths_) {
        if (NormalizeGhostKey(p) == key) return true;
    }
    return false;
}

int TMNFState::GetAddedGhostCount() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return static_cast<int>(enabledGhostPaths_.size());
}

bool TMNFState::IsSpectatingGhost() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return isSpectatingGhost_;
}

std::string TMNFState::GetSpectatingGhostName() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return spectatingGhostName_;
}

void TMNFState::StopSpectatingGhost(bool restartRun) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    pendingActions_.push_back({PendingActionKind::StopSpectate, "", restartRun});
}

bool TMNFState::SpectateGhostByIndex(int32_t idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= telemetry_.ghosts.size()) return false;
    if (telemetry_.ghosts[static_cast<size_t>(idx)].isCurrent) return false;
    std::lock_guard<std::mutex> lock(actionMtx_);
    PendingAction act;
    act.kind = PendingActionKind::SpectateGhostIdx;
    act.intArg = idx;
    pendingActions_.push_back(std::move(act));
    return true;
}

int32_t TMNFState::GetSpectatingGhostIndex() const {
    uint32_t ptr = 0;
    {
        std::lock_guard<std::mutex> lock(actionMtx_);
        if (!isSpectatingGhost_ || !IsValidPtr(spectatingGhostPtr_)) return -1;
        ptr = spectatingGhostPtr_;
    }
    for (size_t i = 0; i < telemetry_.ghosts.size(); ++i) {
        if (telemetry_.ghosts[i].ptr == ptr) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

int32_t TMNFState::GetSpectatingGhostTimeMs() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    if (!isSpectatingGhost_) return 0;
    return static_cast<int32_t>(ghostScrubTimeMs_ + 0.5);
}

int32_t TMNFState::GetSpectatingGhostDurationMs() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    if (!isSpectatingGhost_) return 0;
    return static_cast<int32_t>(spectateGhostDurationMs_);
}

bool TMNFState::IsGhostScrubPaused() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return ghostScrubPaused_;
}

void TMNFState::SetGhostScrubPaused(bool paused) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    ghostScrubPaused_ = paused;
}

float TMNFState::GetGhostScrubSpeed() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return ghostScrubSpeed_;
}

void TMNFState::SetGhostScrubSpeed(float speed) {
    if (!std::isfinite(speed)) return;
    if (speed < 0.05f) speed = 0.05f;
    if (speed > 4.0f) speed = 4.0f;
    std::lock_guard<std::mutex> lock(actionMtx_);
    ghostScrubSpeed_ = speed;
}

void TMNFState::SetGhostScrubTimeMs(int32_t timeMs) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    if (!isSpectatingGhost_) return;
    double target = static_cast<double>(timeMs < 0 ? 0 : timeMs);
    if (spectateGhostDurationMs_ > 0 && target > static_cast<double>(spectateGhostDurationMs_)) {
        target = static_cast<double>(spectateGhostDurationMs_);
    }
    if (std::fabs(target - ghostScrubTimeMs_) > 1500.0) {
        ghostScrubNeedCamReset_ = true;
    }
    ghostScrubTimeMs_ = target;
}

void TMNFState::StepGhostScrubMs(int32_t deltaMs) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    if (!isSpectatingGhost_) return;
    double target = ghostScrubTimeMs_ + static_cast<double>(deltaMs);
    if (target < 0.0) target = 0.0;
    if (spectateGhostDurationMs_ > 0 && target > static_cast<double>(spectateGhostDurationMs_)) {
        target = static_cast<double>(spectateGhostDurationMs_);
    }
    if (std::fabs(target - ghostScrubTimeMs_) > 1500.0) {
        ghostScrubNeedCamReset_ = true;
    }
    ghostScrubTimeMs_ = target;
}

bool TMNFState::IsGhostScrubLoop() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return ghostScrubLoop_;
}

void TMNFState::SetGhostScrubLoop(bool loop) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    ghostScrubLoop_ = loop;
}

bool TMNFState::IsGhostScrubSyncAll() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return ghostScrubSyncAll_;
}

void TMNFState::SetGhostScrubSyncAll(bool syncAll) {
    std::lock_guard<std::mutex> lock(actionMtx_);
    ghostScrubSyncAll_ = syncAll;
}

int32_t TMNFState::GetGhostCameraIndex() const {
    uint32_t playerPtr = telemetry_.playerPtr;
    if (!IsValidPtr(playerPtr)) return -1;
    uint32_t camSet = 0;
    uint32_t camMaster = 0;
    uint32_t curIdx = 0;
    if (mem::ReadUInt32(playerPtr + kPlayerCameraSetOff, camSet) && IsValidPtr(camSet) &&
        mem::ReadUInt32(camSet + kCameraSetMasterOff, camMaster) && IsValidPtr(camMaster) &&
        mem::ReadUInt32(camMaster + kCameraMasterCurCamIdxOff, curIdx) && curIdx < 64u) {
        return static_cast<int32_t>(curIdx);
    }
    return -1;
}

int32_t TMNFState::GetGhostCameraCount() const {
    uint32_t playerPtr = telemetry_.playerPtr;
    if (!IsValidPtr(playerPtr)) return 0;
    uint32_t camSet = 0;
    uint32_t camMaster = 0;
    uint32_t count = 0;
    if (mem::ReadUInt32(playerPtr + kPlayerCameraSetOff, camSet) && IsValidPtr(camSet) &&
        mem::ReadUInt32(camSet + kCameraSetMasterOff, camMaster) && IsValidPtr(camMaster) &&
        mem::ReadUInt32(camMaster + kCameraMasterCamsCountOff, count) && count <= 64u) {
        return static_cast<int32_t>(count);
    }
    return 0;
}

bool TMNFState::SetGhostCameraIndex(int32_t idx) {
    if (idx < 0) return false;
    std::lock_guard<std::mutex> lock(actionMtx_);
    PendingAction act;
    act.kind = PendingActionKind::SetCameraIdx;
    act.intArg = idx;
    pendingActions_.push_back(std::move(act));
    return true;
}

std::string TMNFState::GetLastLoaderStatus() const {
    std::lock_guard<std::mutex> lock(actionMtx_);
    return lastLoaderStatus_;
}

void TMNFState::ProcessPendingActions(void* gameHwnd, uint32_t appPtr, uint32_t playgroundPtr, uint32_t playerPtr, uint32_t playerInfoPtr) {
    std::vector<PendingAction> actions;
    bool hasEnabledGhosts = false;
    bool spectatingNow = false;
    {
        std::lock_guard<std::mutex> lock(actionMtx_);
        actions.swap(pendingActions_);
        hasEnabledGhosts = !enabledGhostPaths_.empty();
        spectatingNow = isSpectatingGhost_;
    }
    if (actions.empty() && !hasEnabledGhosts && !spectatingNow) return;

    auto clearSpectateState = [&]() {
        uint32_t prevSpecPtr = 0;
        {
            std::lock_guard<std::mutex> lock(actionMtx_);
            prevSpecPtr = spectatingGhostPtr_;
            isSpectatingGhost_ = false;
            spectatingGhostPath_.clear();
            spectatingGhostName_.clear();
            spectatingGhostPtr_ = 0;
            spectatingGhostMobilId_ = 0;
            spectateGhostStartTime_ = 0;
            spectateGhostDurationMs_ = 0;
            ghostScrubPaused_ = false;
            ghostScrubTimeMs_ = 0.0;
            ghostScrubNeedCamReset_ = false;
        }
        ClearSpectateSmoothTargets();
        SehClearGhostOverrideTimes(playgroundPtr, prevSpecPtr);
    };

    auto beginSpectatingGhost = [&](const std::string& path, uint32_t ghostPtr, bool preserveScrub = false) -> bool {
        if (!IsValidPtr(playgroundPtr) || !IsValidPtr(playerPtr) || !IsValidPtr(ghostPtr)) return false;
        if (telemetry_.raceState == 2 || telemetry_.inDialogs) return false;

        uint32_t nowMs = SehGetChronoGameTime(moduleBase_, playgroundPtr);
        uint32_t mobilId = 0;
        uint32_t durMs = 0;
        if (!SehSpawnAndSpectateGhost(moduleBase_, playgroundPtr, playerPtr, ghostPtr, nowMs, &mobilId, &durMs)) {
            return false;
        }

        std::string gName = mem::ReadFastStringInt(ghostPtr + kGhostNicknameOff, 64);
        if (gName.empty() && !path.empty()) {
            gName = std::filesystem::path(path).stem().string();
        }
        if (gName.empty()) {
            gName = mem::ReadFastString(ghostPtr + kGhostLoginOff, 64);
        }
        if (gName.empty()) {
            gName = "Ghost";
        }
        uint32_t curRaceStartTime = 0;
        if (IsValidPtr(playerInfoPtr)) {
            mem::ReadUInt32(playerInfoPtr + kInfoRaceStartTimeOff, curRaceStartTime);
        }

        double initialTimeMs = 0.0;
        bool syncAllNow = true;
        {
            std::lock_guard<std::mutex> lock(actionMtx_);
            isSpectatingGhost_ = true;
            spectatingGhostPath_ = path;
            spectatingGhostName_ = gName;
            spectatingGhostPtr_ = ghostPtr;
            spectatingGhostMobilId_ = mobilId;
            spectateGhostStartTime_ = nowMs;
            spectateGhostDurationMs_ = durMs;
            spectateEnteredTick_ = GetTickCount();
            spectateStartRaceState_ = telemetry_.raceState;
            spectateStartNbRespawns_ = telemetry_.nbRespawns;
            spectateStartRaceTime_ = curRaceStartTime;
            spectateLastGameTime_ = nowMs;
            spectatePrevDelDown_ = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0;
            spectatePrevBackDown_ = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
            spectatePrevRetDown_ = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
            if (preserveScrub) {
                if (durMs > 0 && ghostScrubTimeMs_ > static_cast<double>(durMs)) {
                    ghostScrubTimeMs_ = static_cast<double>(durMs);
                }
                if (ghostScrubTimeMs_ < 0.0) ghostScrubTimeMs_ = 0.0;
                ghostScrubNeedCamReset_ = true;
            } else {
                ghostScrubPaused_ = false;
                ghostScrubSpeed_ = 1.0f;
                ghostScrubTimeMs_ = 0.0;
                ghostScrubNeedCamReset_ = true;
                forceGhostResync_ = true;
            }
            initialTimeMs = ghostScrubTimeMs_;
            syncAllNow = ghostScrubSyncAll_;
            lastLoaderStatus_ = "Spectating ghost (press Give Up or Respawn to race)";
        }
        RequestSpectateSmoothReset();
        SehApplyGhostScrubTime(playgroundPtr, ghostPtr, static_cast<uint32_t>(initialTimeMs), syncAllNow);
        SehResetPlayerCamera(moduleBase_, playerPtr);
        Logger::Instance().Info("Loader", "SpectateGhost: Started spectating '" + gName + "' (mobilId=" + std::to_string(mobilId) + ", durMs=" + std::to_string(durMs) + ")");
        return true;
    };

    auto resolvePathToFid = [&](const std::string& utf8Path, bool isReplay) -> uint32_t {
        std::filesystem::path p(utf8Path);
        std::wstring fullW = p.wstring();
        std::wstring relUserW;
        std::wstring relSubW;
        std::wstring relDlW;

        if (!tracksDir_.empty()) {
            std::filesystem::path userDataDir = tracksDir_.parent_path();
            std::error_code ec;
            auto relU = std::filesystem::relative(p, userDataDir, ec);
            if (!ec && !relU.empty() && relU.native().rfind(L"..", 0) != 0) {
                relUserW = relU.wstring();
            }
            std::filesystem::path subRoot = tracksDir_ / (isReplay ? "Replays" : "Challenges");
            auto relS = std::filesystem::relative(p, subRoot, ec);
            if (!ec && !relS.empty() && relS.native().rfind(L"..", 0) != 0) {
                relSubW = relS.wstring();
            }
            std::filesystem::path dlRoot = subRoot / "Downloaded";
            auto relD = std::filesystem::relative(p, dlRoot, ec);
            if (!ec && !relD.empty() && relD.native().rfind(L"..", 0) != 0) {
                relDlW = relD.wstring();
            }
        }

        return SehResolveFid(
            moduleBase_,
            appPtr,
            fullW.c_str(),
            relUserW.empty() ? nullptr : relUserW.c_str(),
            relSubW.empty() ? nullptr : relSubW.c_str(),
            relDlW.empty() ? nullptr : relDlW.c_str(),
            isReplay
        );
    };

    for (const auto& act : actions) {
        switch (act.kind) {
            case PendingActionKind::LoadMap: {
                clearSpectateState();
                uint32_t fid = resolvePathToFid(act.path, false);
                uint32_t exitRes = 0;
                if (!IsValidPtr(fid)) {
                    Logger::Instance().Warn("Loader", "LoadMapNow: Could not resolve FID for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Failed to resolve map file in TMNF";
                } else if (SehPlayChallenge(moduleBase_, appPtr, playgroundPtr, fid, &exitRes)) {
                    if (IsValidPtr(playgroundPtr)) {
                        abortPendingMapSwitch_ = true;
                    }
                    Logger::Instance().Info("Loader", "LoadMapNow: PlayChallenge queued (exitMode=" + std::to_string(exitRes) + ") for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Loading map...";
                } else {
                    Logger::Instance().Warn("Loader", "LoadMapNow: PlayChallenge call failed for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "PlayChallenge call failed";
                }
                break;
            }
            case PendingActionKind::WatchReplay: {
                clearSpectateState();
                uint32_t fid = resolvePathToFid(act.path, true);
                uint32_t exitRes = 0;
                if (!IsValidPtr(fid)) {
                    Logger::Instance().Warn("Loader", "WatchReplay: Could not resolve FID for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Failed to resolve replay file in TMNF";
                } else if (SehOpenReplay(moduleBase_, appPtr, playgroundPtr, fid, &exitRes)) {
                    if (IsValidPtr(playgroundPtr)) {
                        abortPendingMapSwitch_ = true;
                    }
                    Logger::Instance().Info("Loader", "WatchReplay: OpenReplay queued (exitMode=" + std::to_string(exitRes) + ") for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Opening replay...";
                } else {
                    Logger::Instance().Warn("Loader", "WatchReplay: OpenReplay call failed for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "OpenReplay call failed";
                }
                break;
            }
            case PendingActionKind::AddGhost: {
                if (!IsValidPtr(playgroundPtr)) {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Enter the map first to load ghosts";
                    break;
                }
                std::string normKey = NormalizeGhostKey(act.path);
                uint32_t existingGhostPtr = 0;
                {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    auto it = addedGhosts_.find(normKey);
                    if (it != addedGhosts_.end() && !it->second.empty()) {
                        existingGhostPtr = it->second[0];
                    }
                }
                if (IsValidPtr(existingGhostPtr)) {
                    if (act.flag) {
                        beginSpectatingGhost(act.path, existingGhostPtr);
                    } else {
                        std::lock_guard<std::mutex> lock(actionMtx_);
                        lastLoaderStatus_ = "Ghost already loaded";
                    }
                    break;
                }
                uint32_t fid = resolvePathToFid(act.path, true);
                if (!IsValidPtr(fid)) {
                    Logger::Instance().Warn("Loader", "AddReplayGhost: Could not resolve FID for '" + act.path + "'");
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "Failed to resolve replay file";
                    break;
                }
                uint32_t raceStartTime = 0;
                if (IsValidPtr(playerInfoPtr)) {
                    mem::ReadUInt32(playerInfoPtr + kInfoRaceStartTimeOff, raceStartTime);
                }
                uint32_t spawnStartTime = raceStartTime;
                {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    if (isSpectatingGhost_ && spectateGhostStartTime_ != 0 && spectateGhostStartTime_ != 0xFFFFFFFFu) {
                        spawnStartTime = spectateGhostStartTime_;
                    }
                }
                bool spawnNow = (!act.flag && telemetry_.raceState != 2 && spawnStartTime != 0 && spawnStartTime != 0xFFFFFFFFu);
                uint32_t addedPtrs[16] = {};
                int addedCount = SehLoadAndAddReplayGhosts(
                    moduleBase_, playgroundPtr, spawnStartTime, spawnNow, fid, addedPtrs, 16
                );
                if (addedCount > 0) {
                    {
                        std::lock_guard<std::mutex> lock(actionMtx_);
                        bool alreadyInList = false;
                        for (const auto& ep : enabledGhostPaths_) {
                            if (NormalizeGhostKey(ep) == normKey) { alreadyInList = true; break; }
                        }
                        if (!alreadyInList) enabledGhostPaths_.push_back(act.path);
                        auto& vec = addedGhosts_[normKey];
                        vec.assign(addedPtrs, addedPtrs + addedCount);
                        lastLoaderStatus_ = "Ghost enabled!";
                    }
                    Logger::Instance().Info("Loader", "AddReplayGhost: Added " + std::to_string(addedCount) + " ghost(s) from '" + act.path + "'");
                    if (act.flag) {
                        if (!beginSpectatingGhost(act.path, addedPtrs[0])) {
                            // If we couldn't spectate right now (e.g. post-finish dialog), still spawn normally if in race
                            if (telemetry_.raceState != 2 && raceStartTime != 0 && raceStartTime != 0xFFFFFFFFu) {
                                SehVerifyAndRespawnGhosts(moduleBase_, playgroundPtr, raceStartTime, addedPtrs, addedCount, true, 0);
                            }
                        }
                    }
                } else {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    lastLoaderStatus_ = "No ghosts found in replay file";
                    Logger::Instance().Warn("Loader", "AddReplayGhost: 0 ghosts loaded from '" + act.path + "'");
                }
                break;
            }
            case PendingActionKind::RemoveGhost: {
                std::string normKey = NormalizeGhostKey(act.path);
                std::vector<uint32_t> ptrs;
                bool wasSpectatingThis = false;
                bool removedEnabled = false;
                {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    if (isSpectatingGhost_ && NormalizeGhostKey(spectatingGhostPath_) == normKey) {
                        wasSpectatingThis = true;
                    }
                    for (auto it = enabledGhostPaths_.begin(); it != enabledGhostPaths_.end(); ) {
                        if (NormalizeGhostKey(*it) == normKey) {
                            it = enabledGhostPaths_.erase(it);
                            removedEnabled = true;
                        } else {
                            ++it;
                        }
                    }
                    auto it = addedGhosts_.find(normKey);
                    if (it != addedGhosts_.end()) {
                        ptrs = std::move(it->second);
                        addedGhosts_.erase(it);
                    }
                }
                if (wasSpectatingThis) {
                    clearSpectateState();
                    if (IsValidPtr(playerPtr)) {
                        SehRestorePlayerCamera(moduleBase_, playerPtr);
                    }
                }
                if (!ptrs.empty() && IsValidPtr(playgroundPtr)) {
                    SehDespawnAndRemoveGhosts(moduleBase_, playgroundPtr, ptrs.data(), static_cast<int>(ptrs.size()));
                }
                Logger::Instance().Info(
                    "Loader",
                    "RemoveReplayGhost: Disabled '" + act.path + "' (despawned=" + std::to_string(ptrs.size()) +
                    ", removedEnabled=" + std::to_string(removedEnabled ? 1 : 0) + ")"
                );
                break;
            }
            case PendingActionKind::ClearGhosts: {
                std::vector<uint32_t> allPtrs;
                bool wasSpectating = false;
                size_t prevEnabledCount = 0;
                {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    wasSpectating = isSpectatingGhost_;
                    prevEnabledCount = enabledGhostPaths_.size();
                    enabledGhostPaths_.clear();
                    for (auto& kv : addedGhosts_) {
                        allPtrs.insert(allPtrs.end(), kv.second.begin(), kv.second.end());
                    }
                    addedGhosts_.clear();
                }
                if (wasSpectating) {
                    clearSpectateState();
                    if (IsValidPtr(playerPtr)) {
                        SehRestorePlayerCamera(moduleBase_, playerPtr);
                    }
                }
                if (!allPtrs.empty() && IsValidPtr(playgroundPtr)) {
                    SehDespawnAndRemoveGhosts(moduleBase_, playgroundPtr, allPtrs.data(), static_cast<int>(allPtrs.size()));
                }
                Logger::Instance().Info(
                    "Loader",
                    "ClearAddedGhosts: Cleared " + std::to_string(prevEnabledCount) +
                    " enabled ghost(s) (despawned=" + std::to_string(allPtrs.size()) + ")"
                );
                break;
            }
            case PendingActionKind::StopSpectate: {
                bool wasSpec = false;
                {
                    std::lock_guard<std::mutex> lock(actionMtx_);
                    wasSpec = isSpectatingGhost_;
                }
                if (wasSpec) {
                    clearSpectateState();
                    if (act.flag && IsValidPtr(playgroundPtr) && IsValidPtr(playerPtr) && !telemetry_.inDialogs) {
                        SehRestartRace(moduleBase_, playgroundPtr, playerPtr);
                        forceGhostResync_ = true;
                    } else if (IsValidPtr(playerPtr)) {
                        SehRestorePlayerCamera(moduleBase_, playerPtr);
                    }
                }
                break;
            }
            case PendingActionKind::SpectateGhostIdx: {
                if (act.intArg >= 0 && static_cast<size_t>(act.intArg) < telemetry_.ghosts.size()) {
                    const auto& gi = telemetry_.ghosts[static_cast<size_t>(act.intArg)];
                    if (!gi.isCurrent && IsValidPtr(gi.ptr)) {
                        bool alreadySpec = false;
                        {
                            std::lock_guard<std::mutex> lock(actionMtx_);
                            alreadySpec = isSpectatingGhost_;
                        }
                        beginSpectatingGhost("", gi.ptr, alreadySpec);
                    }
                }
                break;
            }
            case PendingActionKind::SetCameraIdx: {
                if (IsValidPtr(playerPtr) && act.intArg >= 0) {
                    SehSetPlayerCameraIndex(moduleBase_, playerPtr, act.intArg);
                }
                break;
            }
        }
    }

    // Active ghost spectate update: monitor Give Up / Respawn, lock camera, and loop ghost if it finishes
    {
        bool specActive = false;
        std::string specPath;
        uint32_t specGhostPtr = 0;
        uint32_t specMobilId = 0;
        uint32_t specStartTime = 0;
        uint32_t specDurMs = 0;
        {
            std::lock_guard<std::mutex> lock(actionMtx_);
            specActive = isSpectatingGhost_;
            specPath = spectatingGhostPath_;
            specGhostPtr = spectatingGhostPtr_;
            specMobilId = spectatingGhostMobilId_;
            specStartTime = spectateGhostStartTime_;
            specDurMs = spectateGhostDurationMs_;
        }

        if (specActive) {
            if (!IsValidPtr(playgroundPtr) || !IsValidPtr(playerPtr) || !IsValidPtr(playerInfoPtr) || telemetry_.raceState == 2) {
                clearSpectateState();
                if (IsValidPtr(playerPtr)) {
                    SehRestorePlayerCamera(moduleBase_, playerPtr);
                }
            } else {
                uint32_t nowMs = SehGetChronoGameTime(moduleBase_, playgroundPtr);
                uint32_t curRaceStartTime = 0;
                mem::ReadUInt32(playerInfoPtr + kInfoRaceStartTimeOff, curRaceStartTime);

                bool delDown = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0;
                bool backDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
                bool retDown = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;

                bool delPressed = delDown && !spectatePrevDelDown_;
                bool backPressed = backDown && !spectatePrevBackDown_;
                bool retPressed = retDown && !spectatePrevRetDown_;
                spectatePrevDelDown_ = delDown;
                spectatePrevBackDown_ = backDown;
                spectatePrevRetDown_ = retDown;

                bool wantTextInput = (ImGui::GetCurrentContext() != nullptr && ImGui::GetIO().WantTextInput);
                bool windowFocused = (!gameHwnd || GetForegroundWindow() == static_cast<HWND>(gameHwnd));
                uint32_t elapsedTick = GetTickCount() - spectateEnteredTick_;

                // Detect Give Up / Respawn via TMNF state changes (works for ANY custom keybind!) or standard keys
                bool tmnfRestarted =
                    (spectateStartRaceState_ != 0 && telemetry_.raceState == 0) ||
                    (curRaceStartTime != 0 && curRaceStartTime != 0xFFFFFFFFu &&
                     spectateStartRaceTime_ != 0 && curRaceStartTime != spectateStartRaceTime_) ||
                    (nowMs + 250u < spectateLastGameTime_);
                bool tmnfRespawned = (telemetry_.nbRespawns != spectateStartNbRespawns_);
                bool keyExit = (elapsedTick >= 180u) && windowFocused && !wantTextInput && !telemetry_.inDialogs &&
                               (delPressed || backPressed || retPressed);

                // Track raceState 0 -> 1 transition cleanly (countdown ending is NOT Give Up)
                if (spectateStartRaceState_ == 0 && telemetry_.raceState == 1) {
                    spectateStartRaceState_ = 1;
                }
                spectateLastGameTime_ = nowMs;

                if (tmnfRestarted || tmnfRespawned || keyExit) {
                    Logger::Instance().Info(
                        "Loader",
                        "SpectateGhost: Exiting spectate and starting run (tmnfRestart=" + std::to_string(tmnfRestarted ? 1 : 0) +
                        " respawn=" + std::to_string(tmnfRespawned ? 1 : 0) +
                        " key=" + std::to_string(keyExit ? 1 : 0) + ")"
                    );
                    clearSpectateState();
                    if (!tmnfRestarted && !telemetry_.inDialogs) {
                        SehRestartRace(moduleBase_, playgroundPtr, playerPtr);
                    } else {
                        SehRestorePlayerCamera(moduleBase_, playerPtr);
                    }
                    forceGhostResync_ = true;
                } else {
                    // Advance Ghosts++ scrubber clock smoothly (stutterless pause / slow-mo / fast-forward / scrub)
                    double clampedDt = static_cast<double>(dt_);
                    if (clampedDt < 0.0) clampedDt = 0.0;
                    if (clampedDt > 0.1) clampedDt = 0.1;

                    uint32_t scrubMs = 0;
                    bool syncAll = true;
                    bool needCamReset = false;
                    {
                        std::lock_guard<std::mutex> lock(actionMtx_);
                        if (!ghostScrubPaused_ && !telemetry_.inDialogs) {
                            ghostScrubTimeMs_ += clampedDt * 1000.0 * static_cast<double>(ghostScrubSpeed_);
                        }
                        if (specDurMs > 0 && ghostScrubTimeMs_ >= static_cast<double>(specDurMs)) {
                            if (ghostScrubLoop_) {
                                ghostScrubTimeMs_ = 0.0;
                                ghostScrubNeedCamReset_ = true;
                                forceGhostResync_ = true;
                            } else {
                                ghostScrubTimeMs_ = static_cast<double>(specDurMs);
                                ghostScrubPaused_ = true;
                            }
                        }
                        if (ghostScrubTimeMs_ < 0.0) {
                            ghostScrubTimeMs_ = 0.0;
                        }
                        scrubMs = static_cast<uint32_t>(ghostScrubTimeMs_);
                        syncAll = ghostScrubSyncAll_;
                        needCamReset = ghostScrubNeedCamReset_;
                        ghostScrubNeedCamReset_ = false;
                    }

                    // Keep ghost alive, camera locked onto it, and drive OverrideTime (+0x14)
                    uint32_t visMobil = 0;
                    mem::ReadUInt32(specGhostPtr + kGhostVisualMobilOff, visMobil);
                    if (!IsValidPtr(visMobil)) {
                        uint32_t newMobilId = 0;
                        uint32_t newDur = specDurMs;
                        if (SehSpawnAndSpectateGhost(moduleBase_, playgroundPtr, playerPtr, specGhostPtr, nowMs, &newMobilId, &newDur)) {
                            std::lock_guard<std::mutex> lock(actionMtx_);
                            spectatingGhostMobilId_ = newMobilId;
                            spectateGhostStartTime_ = nowMs;
                            spectateGhostDurationMs_ = newDur;
                            specMobilId = newMobilId;
                        }
                        needCamReset = true;
                    } else {
                        uint32_t liveMobilId = 0;
                        if (mem::ReadUInt32(visMobil + kMobilGameMobilIdOff, liveMobilId)) {
                            specMobilId = liveMobilId;
                        }
                        uint32_t camSet = 0;
                        uint32_t curCamTarget = 0;
                        if (mem::ReadUInt32(playerPtr + kPlayerCameraSetOff, camSet) && IsValidPtr(camSet) &&
                            mem::ReadUInt32(camSet + kCameraSetTargetMobilIdOff, curCamTarget) &&
                            curCamTarget != specMobilId) {
                            SehSetCameraTargetMobilId(moduleBase_, playerPtr, specMobilId);
                        }
                    }

                    SehApplyGhostScrubTime(playgroundPtr, specGhostPtr, scrubMs, syncAll);
                    if (needCamReset) {
                        SehResetPlayerCamera(moduleBase_, playerPtr);
                    }
                }
            }
        }
    }

    // Per-frame ghost integrity & restart guard:
    // Because CTrackManiaRace1P::RebuildRaceGhosts (0x00473BF0) wipes RaceGhosts (+0x520) after Finish -> Improve
    // AND 0x004822B2 resets g_pChrono to 0.0f (giving Run 2 the exact same RaceStartTime as Run 1),
    // we verify presence, visual mobil (+0x90), playback task (+0x6C), playing flag (+0x190), and StartTime (+0x70)
    // every frame while not in Finished state (raceState != 2).
    if (IsValidPtr(playgroundPtr) && IsValidPtr(playerInfoPtr)) {
        uint32_t curGameTime = SehGetChronoGameTime(moduleBase_, playgroundPtr);
        bool exitedFinished = (prevGhostRaceState_ == 2 && telemetry_.raceState != 2);
        bool chronoReset = (curGameTime + 250u < prevGhostGameTime_);
        if (exitedFinished || chronoReset) {
            forceGhostResync_ = true;
        }
        prevGhostRaceState_ = telemetry_.raceState;
        prevGhostGameTime_ = curGameTime;

        if (telemetry_.raceState != 2) {
            uint32_t raceStartTime = 0;
            mem::ReadUInt32(playerInfoPtr + kInfoRaceStartTimeOff, raceStartTime);
            std::vector<std::string> enabledCopy;
            uint32_t specGhostSkip = 0;
            bool specActiveNow = false;
            uint32_t specStartTimeNow = 0;
            uint32_t specScrubMsNow = 0;
            bool specSyncAllNow = true;
            {
                std::lock_guard<std::mutex> lock(actionMtx_);
                enabledCopy = enabledGhostPaths_;
                specActiveNow = isSpectatingGhost_;
                if (isSpectatingGhost_) {
                    specGhostSkip = spectatingGhostPtr_;
                    specStartTimeNow = spectateGhostStartTime_;
                    specScrubMsNow = static_cast<uint32_t>(ghostScrubTimeMs_ >= 0.0 ? ghostScrubTimeMs_ : 0.0);
                    specSyncAllNow = ghostScrubSyncAll_;
                }
            }
            uint32_t targetStartTime = (specActiveNow && specStartTimeNow != 0 && specStartTimeNow != 0xFFFFFFFFu)
                ? specStartTimeNow
                : raceStartTime;
            if (targetStartTime != 0 && targetStartTime != 0xFFFFFFFFu) {
                if (!enabledCopy.empty()) {
                    bool doForce = forceGhostResync_;
                    forceGhostResync_ = false;

                    // Pass 1: Snapshot live RaceGhosts (+0x520) BEFORE reloading anything so heap
                    // reuse after RebuildRaceGhosts can never alias another ghost's stale pointer.
                    uint32_t liveBuf[128] = {};
                    int liveCount = SehReadRaceGhostPtrs(playgroundPtr, liveBuf, 128);
                    std::unordered_set<uint32_t> liveSet(liveBuf, liveBuf + liveCount);
                    std::unordered_set<uint32_t> claimedPtrs;
                    {
                        std::lock_guard<std::mutex> lock(actionMtx_);
                        for (const auto& path : enabledCopy) {
                            std::string key = NormalizeGhostKey(path);
                            auto it = addedGhosts_.find(key);
                            if (it == addedGhosts_.end() || it->second.empty()) continue;
                            bool allLiveAndUnique = true;
                            for (uint32_t gPtr : it->second) {
                                if (!IsValidPtr(gPtr) || liveSet.find(gPtr) == liveSet.end() || claimedPtrs.find(gPtr) != claimedPtrs.end()) {
                                    allLiveAndUnique = false;
                                    break;
                                }
                            }
                            if (allLiveAndUnique) {
                                for (uint32_t gPtr : it->second) {
                                    claimedPtrs.insert(gPtr);
                                }
                            } else {
                                it->second.clear();
                            }
                        }
                    }

                    // Pass 2: Reload any cleared/missing ghosts and verify/respawn live ghosts.
                    bool anySynced = false;
                    for (const auto& path : enabledCopy) {
                        std::string key = NormalizeGhostKey(path);
                        std::vector<uint32_t> curPtrs;
                        {
                            std::lock_guard<std::mutex> lock(actionMtx_);
                            auto it = addedGhosts_.find(key);
                            if (it != addedGhosts_.end()) curPtrs = it->second;
                        }
                        int status = 0;
                        if (!curPtrs.empty()) {
                            status = SehVerifyAndRespawnGhosts(
                                moduleBase_, playgroundPtr, targetStartTime,
                                curPtrs.data(), static_cast<int>(curPtrs.size()),
                                doForce, specGhostSkip
                            );
                        }
                        if (status == 2) {
                            anySynced = true;
                            Logger::Instance().Info("Loader", "GhostSync: Respawned ghost for synced playback (startTime=" + std::to_string(targetStartTime) + ")");
                        } else if (status == 0) {
                            // Ghost was wiped from RaceGhosts (+0x520) by TMNF (e.g. Finish -> Improve): reload cleanly
                            uint32_t fid = resolvePathToFid(path, true);
                            if (IsValidPtr(fid)) {
                                uint32_t addedPtrs[16] = {};
                                int addedCount = SehLoadAndAddReplayGhosts(
                                    moduleBase_, playgroundPtr, targetStartTime, true, fid, addedPtrs, 16
                                );
                                if (addedCount > 0) {
                                    anySynced = true;
                                    std::lock_guard<std::mutex> lock(actionMtx_);
                                    addedGhosts_[key].assign(addedPtrs, addedPtrs + addedCount);
                                    Logger::Instance().Info("Loader", "GhostSync: Reloaded " + std::to_string(addedCount) + " ghost(s) after RaceGhosts reset (startTime=" + std::to_string(targetStartTime) + ")");
                                }
                            }
                        }
                    }
                    // If we respawned/reloaded any ghost while spectating, immediately apply the shared
                    // scrub time so all ghosts play together on the exact same frame without staggering.
                    if (specActiveNow && anySynced) {
                        SehApplyGhostScrubTime(playgroundPtr, specGhostSkip, specScrubMsNow, specSyncAllNow);
                    }
                }
            }
        }
    }
}

void TMNFState::ClearGhostInputEventsCache() {
    cachedGhostEventsPtr_ = 0;
    cachedGhostEventsDataPtr_ = 0;
    cachedGhostEventsCount_ = 0;
    cachedGhostEvents_.clear();
}

bool TMNFState::RefreshGhostInputEvents(uint32_t ghostPtr) {
    if (!IsValidPtr(ghostPtr)) {
        ClearGhostInputEventsCache();
        return false;
    }

    const uint32_t storePtr = ghostPtr + kGhostInputStoreOff;
    uint32_t count = 0;
    uint32_t dataPtr = 0;
    uint32_t cap = 0;
    uint32_t head = 0;
    if (!mem::ReadUInt32(storePtr + kInputStoreCountOff, count) ||
        !mem::ReadUInt32(storePtr + kInputStoreDataOff, dataPtr) ||
        !mem::ReadUInt32(storePtr + kInputStoreCapOff, cap) ||
        !mem::ReadUInt32(storePtr + kInputStoreHeadOff, head)) {
        ClearGhostInputEventsCache();
        return false;
    }

    if (count == 0 || count > 262144u || cap == 0 || count > cap || head >= cap || !IsValidPtr(dataPtr)) {
        ClearGhostInputEventsCache();
        return false;
    }

    if (cachedGhostEventsPtr_ == ghostPtr &&
        cachedGhostEventsDataPtr_ == dataPtr &&
        cachedGhostEventsCount_ == count) {
        return !cachedGhostEvents_.empty();
    }

    cachedGhostEventsPtr_ = ghostPtr;
    cachedGhostEventsDataPtr_ = dataPtr;
    cachedGhostEventsCount_ = count;
    cachedGhostEvents_.clear();

    uint32_t namesCount = 0;
    uint32_t namesData = 0;
    if (!mem::ReadUInt32(storePtr + kInputStoreNamesCountOff, namesCount) ||
        namesCount == 0 || namesCount > 128u ||
        !mem::ReadUInt32(storePtr + kInputStoreNamesDataOff, namesData) ||
        !IsValidPtr(namesData)) {
        return false;
    }

    // Map each ControlNames index (0..namesCount-1) to a tracked input kind
    int8_t idxToKind[128];
    for (int i = 0; i < 128; ++i) idxToKind[i] = -1;

    for (uint32_t i = 0; i < namesCount; ++i) {
        uint32_t mwId = 0;
        if (!mem::ReadUInt32(namesData + i * 4u, mwId)) continue;
        std::string name = ReadMwIdString(moduleBase_, mwId);
        if (name == "Accelerate") idxToKind[i] = static_cast<int8_t>(GhostInputKind::Accelerate);
        else if (name == "Brake") idxToKind[i] = static_cast<int8_t>(GhostInputKind::Brake);
        else if (name == "SteerLeft") idxToKind[i] = static_cast<int8_t>(GhostInputKind::SteerLeft);
        else if (name == "SteerRight") idxToKind[i] = static_cast<int8_t>(GhostInputKind::SteerRight);
        else if (name == "Steer") idxToKind[i] = static_cast<int8_t>(GhostInputKind::Steer);
        else if (name == "Gas") idxToKind[i] = static_cast<int8_t>(GhostInputKind::Gas);
        else if (name == "_FakeFinishLine") idxToKind[i] = static_cast<int8_t>(GhostInputKind::FinishLine);
    }

    // Read the ring buffer entries in chronological order (k = count - 1 down to 0, since k = 0 is newest).
    // Read contiguous chunks via SEH-safe ReadBytes to avoid thousands of tiny reads.
    struct RawEventEntry {
        uint32_t timeMs;
        uint32_t packed;
    };
    static_assert(sizeof(RawEventEntry) == 8, "RawEventEntry must be 8 bytes");

    std::vector<RawEventEntry> raw(count);
    uint32_t tailStart = head;
    uint32_t firstSpan = std::min(count, cap - tailStart);
    if (!mem::ReadBytes(dataPtr + tailStart * 8u, raw.data(), firstSpan * 8u)) {
        return false;
    }
    if (firstSpan < count) {
        uint32_t rem = count - firstSpan;
        if (!mem::ReadBytes(dataPtr, raw.data() + firstSpan, rem * 8u)) {
            return false;
        }
    }

    cachedGhostEvents_.reserve(count);
    for (uint32_t i = count; i > 0; --i) {
        const RawEventEntry& e = raw[i - 1];
        uint8_t ctrlIdx = static_cast<uint8_t>(e.packed >> 24);
        if (ctrlIdx >= namesCount) continue;
        int8_t kindVal = idxToKind[ctrlIdx];
        if (kindVal < 0) continue;

        GhostInputEvent ev{};
        ev.timeMs = e.timeMs;
        ev.kind = static_cast<GhostInputKind>(kindVal);
        if (ev.kind == GhostInputKind::Steer || ev.kind == GhostInputKind::Gas) {
            // Signed 24-bit fixed-point value divided by 65536.0 (verified at 0x008F694D)
            int32_t s24 = static_cast<int32_t>(e.packed << 8) >> 8;
            ev.analogVal = static_cast<float>(s24) / 65536.0f;
        } else {
            ev.digitalVal = ((e.packed & 0x00FFFFFFu) != 0u) ? 1u : 0u;
        }
        cachedGhostEvents_.push_back(ev);
    }

    std::stable_sort(
        cachedGhostEvents_.begin(),
        cachedGhostEvents_.end(),
        [](const GhostInputEvent& a, const GhostInputEvent& b) {
            return a.timeMs < b.timeMs;
        }
    );

    Logger::Instance().Info(
        "GhostInputs",
        "Cached " + std::to_string(cachedGhostEvents_.size()) +
        " input events from CInputEventsStore (rawCount=" + std::to_string(count) + ")"
    );
    return !cachedGhostEvents_.empty();
}

bool TMNFState::SampleSpectatedGhostTelemetry(uint32_t playgroundPtr, uint32_t ghostPtr, float dt) {
    if (!IsValidPtr(ghostPtr)) return false;

    // Resolve the ghost's CSceneVehicleCar* via VisualMobil (+0x90) -> SceneMobil (+0x14),
    // falling back to CGameGhost::ReplayMobil (+0x20).
    uint32_t ghostVehiclePtr = 0;
    uint32_t visMobilPtr = 0;
    if (mem::ReadUInt32(ghostPtr + kGhostVisualMobilOff, visMobilPtr) && IsValidPtr(visMobilPtr)) {
        mem::ReadUInt32(visMobilPtr + kMobilSceneMobilOff, ghostVehiclePtr);
    }
    if (!IsValidPtr(ghostVehiclePtr)) {
        mem::ReadUInt32(ghostPtr + kGhostReplayMobilOff, ghostVehiclePtr);
    }

    // Determine ghost's live playback time matching CGameGhost replay task (0x006769A0)
    uint32_t nowMs = 0xFFFFFFFFu;
    mem::ReadUInt32(ghostPtr + kGhostOverrideTimeOff, nowMs);
    if (nowMs == 0xFFFFFFFFu) {
        nowMs = SehGetChronoGameTime(moduleBase_, playgroundPtr);
    }
    uint32_t ghostStartTime = 0xFFFFFFFFu;
    mem::ReadUInt32(ghostPtr + kGhostStartTimeOff, ghostStartTime);
    if (ghostStartTime == 0xFFFFFFFFu) {
        std::lock_guard<std::mutex> lock(actionMtx_);
        if (isSpectatingGhost_ && spectatingGhostPtr_ == ghostPtr) {
            ghostStartTime = spectateGhostStartTime_;
        }
    }

    uint32_t eventsDurMs = 0;
    if (!mem::ReadUInt32(ghostPtr + kGhostEventsDurationOff, eventsDurMs) || eventsDurMs == 0xFFFFFFFFu) {
        eventsDurMs = 0;
    }

    int64_t elapsedMs = 0;
    if (ghostStartTime != 0xFFFFFFFFu) {
        elapsedMs = static_cast<int64_t>(nowMs) - static_cast<int64_t>(ghostStartTime);
    }

    // 1. Decode exact recorded inputs from CInputEventsStore (100Hz tick resolution, full analog precision)
    bool decodedFromEvents = false;
    if (RefreshGhostInputEvents(ghostPtr)) {
        int64_t targetEventTime64 = static_cast<int64_t>(kInputEventTimeBaseMs) + elapsedMs;
        if (targetEventTime64 < 0) targetEventTime64 = 0;
        uint32_t targetEventTime = static_cast<uint32_t>(targetEventTime64);

        uint32_t accelTime = 0, brakeTime = 0, gasAxisTime = 0;
        uint32_t steerLeftTime = 0, steerRightTime = 0, steerAxisTime = 0;
        bool accelOn = false, brakeOn = false;
        bool steerLeftOn = false, steerRightOn = false;
        float gasAxisVal = 0.0f, steerAxisVal = 0.0f;
        bool finished = false;

        for (const auto& ev : cachedGhostEvents_) {
            if (ev.timeMs > targetEventTime) break;
            switch (ev.kind) {
                case GhostInputKind::Accelerate:
                    accelTime = ev.timeMs;
                    accelOn = (ev.digitalVal != 0);
                    break;
                case GhostInputKind::Brake:
                    brakeTime = ev.timeMs;
                    brakeOn = (ev.digitalVal != 0);
                    break;
                case GhostInputKind::Gas:
                    gasAxisTime = ev.timeMs;
                    gasAxisVal = ev.analogVal;
                    break;
                case GhostInputKind::SteerLeft:
                    steerLeftTime = ev.timeMs;
                    steerLeftOn = (ev.digitalVal != 0);
                    break;
                case GhostInputKind::SteerRight:
                    steerRightTime = ev.timeMs;
                    steerRightOn = (ev.digitalVal != 0);
                    break;
                case GhostInputKind::Steer:
                    steerAxisTime = ev.timeMs;
                    steerAxisVal = ev.analogVal;
                    break;
                case GhostInputKind::FinishLine:
                    if (ev.digitalVal != 0) finished = true;
                    break;
            }
        }

        if (finished || (eventsDurMs > 0 && elapsedMs > static_cast<int64_t>(eventsDurMs) + 100)) {
            telemetry_.inputGas = 0.0f;
            telemetry_.inputBrake = 0.0f;
            telemetry_.inputSteer = 0.0f;
        } else {
            // Exact replica of CTrackManiaPlayer::ApplyPlayerInputsToVehicle (0x004FE080)
            uint32_t maxDigGasTime = (accelTime >= brakeTime) ? accelTime : brakeTime;
            bool useAnalogGas = (gasAxisTime > maxDigGasTime) ||
                                (gasAxisTime == maxDigGasTime && !accelOn && !brakeOn && std::fabs(gasAxisVal) > 0.01f);
            if (useAnalogGas) {
                telemetry_.inputGas = (gasAxisVal >= 0.30f) ? 1.0f : 0.0f;
                telemetry_.inputBrake = (gasAxisVal <= -0.30f) ? 1.0f : 0.0f;
            } else {
                telemetry_.inputGas = accelOn ? 1.0f : 0.0f;
                telemetry_.inputBrake = brakeOn ? 1.0f : 0.0f;
            }

            uint32_t maxDigSteerTime = (steerLeftTime >= steerRightTime) ? steerLeftTime : steerRightTime;
            bool useAnalogSteer = (steerAxisTime > maxDigSteerTime) ||
                                  (steerAxisTime == maxDigSteerTime && !steerLeftOn && !steerRightOn && std::fabs(steerAxisVal) > 0.01f);
            if (useAnalogSteer) {
                // Analog Steer in CInputEventsStore is positive = left, negative = right;
                // ApplyPlayerInputsToVehicle negates it (0x004FE15C fchs) to match InputSteer (-1 left, +1 right).
                telemetry_.inputSteer = std::clamp(-steerAxisVal, -1.0f, 1.0f);
            } else if (steerLeftOn) {
                telemetry_.inputSteer = -1.0f;
            } else if (steerRightOn) {
                telemetry_.inputSteer = 1.0f;
            } else {
                telemetry_.inputSteer = 0.0f;
            }
        }
        decodedFromEvents = true;
    }

    // 2. Read live speed, RPM, gear, turbo (and fallback inputs if CInputEventsStore is absent) from ghost's CSceneVehicleCar
    if (IsValidPtr(ghostVehiclePtr)) {
        if (!decodedFromEvents) {
            float vGas = 0.0f, vBrake = 0.0f, vSteer = 0.0f;
            if (mem::ReadFloat(ghostVehiclePtr + kVehicleVisInputGasOff, vGas) && std::isfinite(vGas)) {
                telemetry_.inputGas = std::clamp(vGas, 0.0f, 1.0f);
            }
            if (mem::ReadFloat(ghostVehiclePtr + kVehicleVisInputBrakeOff, vBrake) && std::isfinite(vBrake)) {
                telemetry_.inputBrake = std::clamp(vBrake, 0.0f, 1.0f);
            }
            if (mem::ReadFloat(ghostVehiclePtr + kVehicleVisInputSteerOff, vSteer) && std::isfinite(vSteer)) {
                telemetry_.inputSteer = std::clamp(vSteer, -1.0f, 1.0f);
            }
        }

        float visFrontMs = 0.0f;
        float visSideMs = 0.0f;
        bool hasVisFront = mem::ReadFloat(ghostVehiclePtr + kVehicleVisFrontSpeedMsOff, visFrontMs) &&
                           std::isfinite(visFrontMs) && std::fabs(visFrontMs) < 900.0f;
        bool hasVisSide = mem::ReadFloat(ghostVehiclePtr + kVehicleVisSideSpeedMsOff, visSideMs) &&
                          std::isfinite(visSideMs) && std::fabs(visSideMs) < 900.0f;
        if (hasVisFront) {
            telemetry_.frontSpeedKmh = visFrontMs * 3.6f;
        }

        // 3D speed from ghost's CHmsDyna CurState velocity (updated by CHmsItem::ReadGhostSample 0x0053BCD0)
        bool got3DSpeed = false;
        uint32_t gHmsItem = 0;
        if (mem::ReadUInt32(ghostVehiclePtr + kSceneMobilItemOff, gHmsItem) && IsValidPtr(gHmsItem)) {
            uint32_t elemCount = 0, elemData = 0, elem0 = 0, dynaPtr = 0, dynaStatePtr = 0;
            if (mem::ReadUInt32(gHmsItem + kHmsItemElemsCountOff, elemCount) && elemCount > 0 && elemCount < 64 &&
                mem::ReadUInt32(gHmsItem + kHmsItemElemsDataOff, elemData) && IsValidPtr(elemData) &&
                mem::ReadUInt32(elemData, elem0) && IsValidPtr(elem0) &&
                mem::ReadUInt32(elem0 + kZoneElemDynaOff, dynaPtr) && IsValidPtr(dynaPtr) &&
                mem::ReadUInt32(dynaPtr + kDynaCurStateOff, dynaStatePtr) && IsValidPtr(dynaStatePtr)) {
                float vx = 0.0f, vy = 0.0f, vz = 0.0f;
                if (mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 0, vx) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 4, vy) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 8, vz) &&
                    std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz)) {
                    float kmh = std::sqrt(vx * vx + vy * vy + vz * vz) * 3.6f;
                    if (kmh >= 0.0f && kmh < 3000.0f) {
                        telemetry_.speedKmh = kmh;
                        got3DSpeed = true;
                    }
                }
            }
        }
        if (!got3DSpeed && hasVisFront) {
            float spdMs = hasVisSide ? std::hypot(visFrontMs, visSideMs) : std::fabs(visFrontMs);
            telemetry_.speedKmh = spdMs * 3.6f;
        }
        telemetry_.displaySpeedKmh = static_cast<int32_t>(std::lround(telemetry_.speedKmh));

        int32_t isTurbo = 0;
        if (mem::ReadInt32(ghostVehiclePtr + kVehicleVisIsTurboOff, isTurbo)) {
            telemetry_.isTurbo = (isTurbo != 0);
        }
        float turboRatio = 0.0f;
        if (mem::ReadFloat(ghostVehiclePtr + kVehicleVisTurboRatioOff, turboRatio) && std::isfinite(turboRatio)) {
            telemetry_.turboRatio = turboRatio;
        }

        float visRpm = 0.0f;
        bool hasVisRpm = mem::ReadFloat(ghostVehiclePtr + kVehicleVisRpmOff, visRpm) &&
                         std::isfinite(visRpm) && visRpm >= 0.0f && visRpm < 50000.0f;
        bool ghostStationary = telemetry_.speedKmh < 1.5f &&
                               std::fabs(telemetry_.frontSpeedKmh) < 1.5f &&
                               telemetry_.inputGas < 0.05f;
        if (ghostStationary || !hasVisRpm) {
            smoothedRpm_ = 0.0f;
            telemetry_.rpm = 0.0f;
        } else {
            float clampedDt = (dt > 0.0f && dt < 0.25f) ? dt : 0.016f;
            float alpha = 1.0f - std::exp(-clampedDt / 0.035f);
            smoothedRpm_ += (visRpm - smoothedRpm_) * alpha;
            if (smoothedRpm_ < 1.0f) smoothedRpm_ = 0.0f;
            telemetry_.rpm = smoothedRpm_;
        }

        // Infer gear from VisFrontSpeed & VisRpm against the car's own CarTuning::GearRatios (+0x2C4)
        if (hasVisFront && visFrontMs < -0.5f) {
            telemetry_.isReverse = true;
            telemetry_.gear = -1;
        } else {
            telemetry_.isReverse = false;
            int32_t bestGear = 1;
            if (hasVisFront && hasVisRpm && std::fabs(visFrontMs) >= 1.0f && visRpm > 500.0f) {
                uint32_t tuningMgr = 0;
                uint32_t bufLen = 0, bufData = 0, curIdx = 0;
                if (mem::ReadUInt32(ghostVehiclePtr + kVehicleTuningMgrOff, tuningMgr) && IsValidPtr(tuningMgr) &&
                    mem::ReadUInt32(tuningMgr + kTuningMgrBufCountOff, bufLen) &&
                    mem::ReadUInt32(tuningMgr + kTuningMgrBufDataOff, bufData) &&
                    mem::ReadUInt32(tuningMgr + kTuningMgrCurIdxOff, curIdx) &&
                    curIdx < bufLen && bufLen <= 32u && IsValidPtr(bufData)) {
                    uint32_t carTuning = 0;
                    uint32_t grLen = 0, grData = 0;
                    if (mem::ReadUInt32(bufData + curIdx * 4u, carTuning) && IsValidPtr(carTuning) &&
                        mem::ReadUInt32(carTuning + kCarTuningGearRatiosCntOff, grLen) &&
                        mem::ReadUInt32(carTuning + kCarTuningGearRatiosDatOff, grData) &&
                        grLen >= 2u && grLen <= 12u && IsValidPtr(grData)) {
                        float absSpd = std::fabs(visFrontMs);
                        float bestErr = 1e9f;
                        for (uint32_t g = 1; g < grLen; ++g) {
                            float ratio = 0.0f;
                            if (mem::ReadFloat(grData + g * 4u, ratio) && std::isfinite(ratio) && ratio > 1.0f) {
                                float err = std::fabs(visRpm - absSpd * ratio);
                                if (err < bestErr) {
                                    bestErr = err;
                                    bestGear = static_cast<int32_t>(g);
                                }
                            }
                        }
                    }
                }
            }
            telemetry_.gear = bestGear;
        }
    }

    return decodedFromEvents || IsValidPtr(ghostVehiclePtr);
}

void TMNFState::Update(void* gameHwnd, float fps, float dt) {
    fps_ = fps;
    dt_ = dt;

    if (gameHwnd) {
        HWND hwnd = static_cast<HWND>(gameHwnd);
        RECT rc{};
        if (GetClientRect(hwnd, &rc)) {
            windowWidth_ = rc.right - rc.left;
            windowHeight_ = rc.bottom - rc.top;
        }
        char title[256] = {};
        if (GetWindowTextA(hwnd, title, sizeof(title)) > 0) {
            windowTitle_ = title;
        }
    }

    telemetry_ = TelemetrySnapshot{};

    uint32_t appPtr = 0;
    if (!mem::ReadUInt32(appStaticAddr_, appPtr) || !IsValidPtr(appPtr)) {
        ClearSpectateSmoothTargets();
        smoothedRpm_ = 0.0f;
        runInvalidated_ = false;
        CancelVehiclePreroll();
        vehicleHistory_.clear();
        historyBaseInitialized_ = false;
        return;
    }
    telemetry_.appPtr = appPtr;

    // Player username from CGamePlayerProfile (+0x168) / CGamePlayerScore (+0x16C) (available in menus and solo races)
    {
        uint32_t profilePtr = 0;
        if (mem::ReadUInt32(appPtr + kAppCurrentProfileOff, profilePtr) && IsValidPtr(profilePtr)) {
            telemetry_.playerName = mem::ReadFastStringInt(profilePtr + kProfileNickNameOff, 64);
            if (telemetry_.playerName.empty()) {
                telemetry_.playerName = mem::ReadFastString(profilePtr + kProfileOnlineLoginOff, 64);
            }
            if (telemetry_.playerName.empty()) {
                telemetry_.playerName = mem::ReadFastString(profilePtr + kProfileNameOff, 64);
            }
        }
        if (telemetry_.playerName.empty()) {
            uint32_t scoresPtr = 0;
            if (mem::ReadUInt32(appPtr + kAppCurrentScoresOff, scoresPtr) && IsValidPtr(scoresPtr)) {
                telemetry_.playerName = mem::ReadFastStringInt(scoresPtr + kScoreNickNameOff, 64);
                if (telemetry_.playerName.empty()) {
                    telemetry_.playerName = mem::ReadFastString(scoresPtr + kScorePlayerNameOff, 64);
                }
            }
        }
    }

    // Active map / challenge (CGameCtnApp::Challenge)
    uint32_t challengePtr = 0;
    if (mem::ReadUInt32(appPtr + kAppChallengeOff, challengePtr) && IsValidPtr(challengePtr)) {
        telemetry_.challengePtr = challengePtr;
        telemetry_.mapName = mem::ReadFastStringInt(challengePtr + kChallengeNameOff, 128);

        uint32_t authorId = 0;
        if (mem::ReadUInt32(challengePtr + kChallengeAuthorIdOff, authorId)) {
            telemetry_.mapAuthor = ReadMwIdString(moduleBase_, authorId);
        }
        uint32_t uidId = 0;
        if (mem::ReadUInt32(challengePtr + kChallengeUidIdOff, uidId)) {
            telemetry_.mapUid = ReadMwIdString(moduleBase_, uidId);
        }

        uint32_t paramsPtr = 0;
        if (mem::ReadUInt32(challengePtr + kChallengeParamsOff, paramsPtr) && IsValidPtr(paramsPtr)) {
            uint32_t t = 0;
            if (mem::ReadUInt32(paramsPtr + kParamsAuthorTimeOff, t) && t != 0xFFFFFFFFu) {
                telemetry_.authorTimeMs = static_cast<int32_t>(t);
            }
            if (mem::ReadUInt32(paramsPtr + kParamsGoldTimeOff, t) && t != 0xFFFFFFFFu) {
                telemetry_.goldTimeMs = static_cast<int32_t>(t);
            }
            if (mem::ReadUInt32(paramsPtr + kParamsSilverTimeOff, t) && t != 0xFFFFFFFFu) {
                telemetry_.silverTimeMs = static_cast<int32_t>(t);
            }
            if (mem::ReadUInt32(paramsPtr + kParamsBronzeTimeOff, t) && t != 0xFFFFFFFFu) {
                telemetry_.bronzeTimeMs = static_cast<int32_t>(t);
            }
            if (mem::ReadUInt32(paramsPtr + kParamsAuthorScoreOff, t) && t != 0xFFFFFFFFu) {
                telemetry_.authorScore = static_cast<int32_t>(t);
            }
        }
    }

    // Active playground / race (CTrackMania::CurrentPlayground)
    uint32_t playgroundPtr = 0;
    if (!mem::ReadUInt32(appPtr + kAppCurrentPlaygroundOff, playgroundPtr) || !IsValidPtr(playgroundPtr)) {
        ClearSpectateSmoothTargets();
        smoothedRpm_ = 0.0f;
        runInvalidated_ = false;
        CancelVehiclePreroll();
        vehicleHistory_.clear();
        historyBaseInitialized_ = false;
        // Once RunMainMenu has popped our PlayChallenge/OpenReplay command from app+0x3EC,
        // clear app+0x408 (AbortMode) so TMNF does not kick us out of the newly loaded map!
        if (abortPendingMapSwitch_) {
            uint32_t queuedCmds = 0;
            mem::ReadUInt32(appPtr + kAppCmdQueueOff, queuedCmds);
            if (queuedCmds == 0) {
                mem::WriteInt32(appPtr + kAppAbortModeOff, 0);
                uint32_t menuMgr = 0;
                if (mem::ReadUInt32(appPtr + kAppMenuManagerOff, menuMgr) && IsValidPtr(menuMgr)) {
                    mem::WriteInt32(menuMgr + kMenuMgrActionCodeOff, 0);
                }
                abortPendingMapSwitch_ = false;
            }
        }
        if (lastGhostPlayground_ != 0) {
            std::lock_guard<std::mutex> lock(actionMtx_);
            addedGhosts_.clear();
            lastGhostPlayground_ = 0;
            prevGhostRaceState_ = -1;
            prevGhostGameTime_ = 0;
            forceGhostResync_ = false;
            isSpectatingGhost_ = false;
            spectatingGhostPath_.clear();
            spectatingGhostName_.clear();
            spectatingGhostPtr_ = 0;
            spectatingGhostMobilId_ = 0;
            if (telemetry_.challengePtr == 0) {
                enabledGhostPaths_.clear();
                lastGhostMapKey_.clear();
            }
        }
        ClearGhostInputEventsCache();
        ProcessPendingActions(gameHwnd, appPtr, 0, 0, 0);
        return;
    }
    telemetry_.playgroundPtr = playgroundPtr;
    {
        std::string curMapKey = telemetry_.mapUid + "|" + telemetry_.mapName;
        if (curMapKey != lastGhostMapKey_) {
            std::lock_guard<std::mutex> lock(actionMtx_);
            enabledGhostPaths_.clear();
            addedGhosts_.clear();
            lastGhostMapKey_ = curMapKey;
            prevGhostRaceState_ = -1;
            prevGhostGameTime_ = 0;
            forceGhostResync_ = false;
            isSpectatingGhost_ = false;
            spectatingGhostPath_.clear();
            spectatingGhostName_.clear();
            spectatingGhostPtr_ = 0;
            spectatingGhostMobilId_ = 0;
            ClearGhostInputEventsCache();
        }
        if (playgroundPtr != lastGhostPlayground_) {
            // Also clear abort flag if TMNF transitioned directly to a new playground pointer
            if (abortPendingMapSwitch_) {
                mem::WriteInt32(appPtr + kAppAbortModeOff, 0);
                uint32_t menuMgr = 0;
                if (mem::ReadUInt32(appPtr + kAppMenuManagerOff, menuMgr) && IsValidPtr(menuMgr)) {
                    mem::WriteInt32(menuMgr + kMenuMgrActionCodeOff, 0);
                }
                abortPendingMapSwitch_ = false;
            }
            std::lock_guard<std::mutex> lock(actionMtx_);
            addedGhosts_.clear();
            lastGhostPlayground_ = playgroundPtr;
            prevGhostRaceState_ = -1;
            prevGhostGameTime_ = 0;
            forceGhostResync_ = true;
            isSpectatingGhost_ = false;
            spectatingGhostPath_.clear();
            spectatingGhostName_.clear();
            spectatingGhostPtr_ = 0;
            spectatingGhostMobilId_ = 0;
            ClearGhostInputEventsCache();
        }
    }

    int32_t inDialogs = 0;
    if (mem::ReadInt32(playgroundPtr + kPlaygroundInDialogsOff, inDialogs)) {
        telemetry_.inDialogs = (inDialogs != 0);
    }
    int32_t bestVis = 1;
    if (mem::ReadInt32(playgroundPtr + kRaceBestGhostVisibleOff, bestVis)) {
        telemetry_.isBestGhostVisible = (bestVis != 0);
    }

    // Read loaded ghosts (RaceGhosts + BestRaceGhost + CurrentRaceGhost)
    {
        auto readGhost = [](uint32_t ptr, bool isBest, bool isCur, GhostInfo& out) -> bool {
            if (!IsValidPtr(ptr)) return false;
            out = GhostInfo{};
            out.ptr = ptr;
            out.isBest = isBest;
            out.isCurrent = isCur;
            out.nickname = mem::ReadFastStringInt(ptr + kGhostNicknameOff, 64);
            out.login = mem::ReadFastString(ptr + kGhostLoginOff, 64);
            uint32_t rt = 0, resp = 0, stunts = 0, dur = 0;
            if (mem::ReadUInt32(ptr + kGhostRaceTimeOff, rt) && rt != 0xFFFFFFFFu) {
                out.raceTimeMs = static_cast<int32_t>(rt);
            }
            if (mem::ReadUInt32(ptr + kGhostNbRespawnsOff, resp) && resp < 100000u) {
                out.nbRespawns = static_cast<int32_t>(resp);
            }
            if (mem::ReadUInt32(ptr + kGhostStuntsScoreOff, stunts) && stunts < 10000000u) {
                out.stuntsScore = static_cast<int32_t>(stunts);
            }
            if (mem::ReadUInt32(ptr + kGhostEventsDurationOff, dur) && dur != 0xFFFFFFFFu) {
                out.eventsDurationMs = static_cast<int32_t>(dur);
            }
            return true;
        };

        uint32_t bestGhostPtr = 0;
        mem::ReadUInt32(playgroundPtr + kRaceBestGhostOff, bestGhostPtr);
        uint32_t curGhostPtr = 0;
        mem::ReadUInt32(playgroundPtr + kRaceCurrentGhostOff, curGhostPtr);

        auto alreadyAdded = [&](uint32_t p) {
            for (const auto& g : telemetry_.ghosts) {
                if (g.ptr == p) return true;
            }
            return false;
        };

        uint32_t ghostsCount = 0;
        uint32_t ghostsData = 0;
        if (mem::ReadUInt32(playgroundPtr + kRaceGhostsCountOff, ghostsCount) &&
            ghostsCount > 0 && ghostsCount <= 64 &&
            mem::ReadUInt32(playgroundPtr + kRaceGhostsDataOff, ghostsData) &&
            IsValidPtr(ghostsData)) {
            for (uint32_t i = 0; i < ghostsCount; ++i) {
                uint32_t gPtr = 0;
                if (mem::ReadUInt32(ghostsData + i * 4, gPtr) && IsValidPtr(gPtr) && !alreadyAdded(gPtr)) {
                    GhostInfo gi;
                    if (readGhost(gPtr, gPtr == bestGhostPtr, gPtr == curGhostPtr, gi)) {
                        telemetry_.ghosts.push_back(std::move(gi));
                    }
                }
            }
        }
        if (IsValidPtr(bestGhostPtr) && !alreadyAdded(bestGhostPtr)) {
            GhostInfo gi;
            if (readGhost(bestGhostPtr, true, bestGhostPtr == curGhostPtr, gi)) {
                telemetry_.ghosts.push_back(std::move(gi));
            }
        }
        if (IsValidPtr(curGhostPtr) && !alreadyAdded(curGhostPtr)) {
            GhostInfo gi;
            if (readGhost(curGhostPtr, curGhostPtr == bestGhostPtr, true, gi)) {
                telemetry_.ghosts.push_back(std::move(gi));
            }
        }
    }

    uint32_t dispSpeed = 0;
    if (mem::ReadUInt32(playgroundPtr + kRaceCarSpeedDisplayOff, dispSpeed) && dispSpeed < 5000) {
        telemetry_.displaySpeedKmh = static_cast<int32_t>(dispSpeed);
    }
    uint32_t lapCount = 0;
    if (mem::ReadUInt32(playgroundPtr + kRaceLapCountOff, lapCount) && lapCount < 1000) {
        telemetry_.lapCount = static_cast<int32_t>(lapCount);
    }
    uint32_t cpCount = 0;
    if (mem::ReadUInt32(playgroundPtr + kRaceCheckpointsCountOff, cpCount) && cpCount < 10000) {
        telemetry_.checkpointCount = static_cast<int32_t>(cpCount);
    }

    // Local player: CGamePlayground::Players[0]
    uint32_t playersCount = 0;
    uint32_t playersData = 0;
    if (!mem::ReadUInt32(playgroundPtr + kPlaygroundPlayersCountOff, playersCount) ||
        playersCount == 0 || playersCount > 256 ||
        !mem::ReadUInt32(playgroundPtr + kPlaygroundPlayersDataOff, playersData) ||
        !IsValidPtr(playersData)) {
        ProcessPendingActions(gameHwnd, appPtr, playgroundPtr, 0, 0);
        return;
    }
    telemetry_.playerCount = static_cast<int32_t>(playersCount);

    uint32_t playerPtr = 0;
    if (!mem::ReadUInt32(playersData, playerPtr) || !IsValidPtr(playerPtr)) {
        ProcessPendingActions(gameHwnd, appPtr, playgroundPtr, 0, 0);
        return;
    }
    telemetry_.playerPtr = playerPtr;
    {
        std::string pName = mem::ReadFastStringInt(playerPtr + kPlayerNameOff, 64);
        if (!pName.empty()) {
            telemetry_.playerName = std::move(pName);
        }
    }

    // CTrackManiaPlayerInfo
    uint32_t playerInfoPtr = 0;
    if (mem::ReadUInt32(playerPtr + kPlayerInfoOff, playerInfoPtr) && IsValidPtr(playerInfoPtr)) {
        telemetry_.playerInfoPtr = playerInfoPtr;
        {
            std::string infoName = mem::ReadFastStringInt(playerInfoPtr + kInfoNetNameOff, 64);
            if (infoName.empty()) {
                infoName = mem::ReadFastString(playerInfoPtr + kInfoNetLoginOff, 64);
            }
            if (!infoName.empty()) {
                telemetry_.playerName = std::move(infoName);
            }
        }

        int32_t raceState = 0;
        if (mem::ReadInt32(playerInfoPtr + kInfoRaceStateOff, raceState)) {
            telemetry_.raceState = raceState;
        }
        // Live race timer matching CTrackManiaRace::GetCurrentTime (0x0047B220):
        // Finished -> RaceTime (+0x2B0); Running -> RaceGameTime (playground + 0x274) - RaceStartTime (+0x2AC).
        int32_t hasFinished = 0;
        mem::ReadInt32(playerInfoPtr + kInfoHasFinishedOff, hasFinished);
        uint32_t finalRt = 0xFFFFFFFFu;
        mem::ReadUInt32(playerInfoPtr + kInfoRaceTimeOff, finalRt);

        if ((telemetry_.raceState == 2 || hasFinished != 0) && finalRt != 0xFFFFFFFFu) {
            telemetry_.raceTimeMs = static_cast<int32_t>(finalRt);
        } else if (telemetry_.raceState == 1) {
            uint32_t raceGameTime = 0;
            uint32_t raceStartTime = 0;
            if (mem::ReadUInt32(playgroundPtr + kRaceGameTimeOff, raceGameTime) &&
                mem::ReadUInt32(playerInfoPtr + kInfoRaceStartTimeOff, raceStartTime) &&
                raceStartTime != 0 && raceStartTime != 0xFFFFFFFFu &&
                raceGameTime >= raceStartTime) {
                telemetry_.raceTimeMs = static_cast<int32_t>(raceGameTime - raceStartTime);
            }
        } else {
            telemetry_.raceTimeMs = 0;
        }
        uint32_t bestTime = 0;
        if (mem::ReadUInt32(playerInfoPtr + kInfoRaceBestTimeOff, bestTime) && bestTime != 0xFFFFFFFFu) {
            telemetry_.bestTimeMs = static_cast<int32_t>(bestTime);
        }
        // CTrackManiaPlayerInfo +0x334 counts total checkpoints passed in the run:
        // 0 before CP 1 (reset at 0x004AF119), 1 after CP 1, 2 after CP 2, ..., N+1 at Finish.
        // (+0x2E4 cannot distinguish before-CP-1 from CP-1 because both hold 0.)
        uint32_t cpPassed = 0;
        if (mem::ReadUInt32(playerInfoPtr + kInfoCurCheckpointCountOff, cpPassed) && cpPassed < 100000u) {
            telemetry_.curCheckpoint = static_cast<int32_t>(cpPassed);
        }
        uint32_t lap = 0;
        if (mem::ReadUInt32(playerInfoPtr + kInfoCurLapOff, lap) && lap < 1000) {
            telemetry_.curLap = static_cast<int32_t>(lap);
        }
        uint32_t respawns = 0;
        if (mem::ReadUInt32(playerInfoPtr + kInfoNbRespawnsOff, respawns) && respawns < 100000) {
            telemetry_.nbRespawns = static_cast<int32_t>(respawns);
        }
        if (telemetry_.raceState == 0) {
            runInvalidated_ = false;
            CancelVehiclePreroll();
            RewindCancelPreview();
            ArchiveCurrentRewindTape();
            vehicleHistory_.clear();
            historyBaseInitialized_ = false;
        } else if (runInvalidated_ && telemetry_.raceState == 1) {
            // Keep Finish blocked for the remainder of a tainted run even if the plugin was disabled mid-run
            int32_t laps = telemetry_.lapCount > 0 ? telemetry_.lapCount : 1;
            if (telemetry_.curLap + 1 >= laps) {
                uint32_t flagsLen = 0;
                uint32_t flagsData = 0;
                if (mem::ReadUInt32(playerInfoPtr + kInfoCrossedFlagsCountOff, flagsLen) &&
                    flagsLen > 0 && flagsLen <= 1024u &&
                    mem::ReadUInt32(playerInfoPtr + kInfoCrossedFlagsDataOff, flagsData) &&
                    IsValidPtr(flagsData)) {
                    mem::WriteInt32(flagsData + (flagsLen - 1u) * 4u, 1);
                }
            }
        }
    }

    // Process queued native map loads / replay opens / ghost toggles / spectate safely on the main thread
    ProcessPendingActions(gameHwnd, appPtr, playgroundPtr, playerPtr, playerInfoPtr);

    // CGamePlayer::Mobil -> CGameMobil::SceneMobil (CSceneVehicleCar*)
    uint32_t mobilPtr = 0;
    mem::ReadUInt32(playerPtr + kPlayerMobilOff, mobilPtr);
    uint32_t vehiclePtr = 0;
    if (IsValidPtr(mobilPtr)) {
        mem::ReadUInt32(mobilPtr + kMobilSceneMobilOff, vehiclePtr);
    }

    // Check if the player is currently spectating a ghost (either via Openplanet spectate mode
    // or any camera targeting a ghost's GameMobilId in RaceGhosts / BestRaceGhost).
    uint32_t spectatedGhostPtr = 0;
    {
        std::lock_guard<std::mutex> lock(actionMtx_);
        if (isSpectatingGhost_ && IsValidPtr(spectatingGhostPtr_)) {
            spectatedGhostPtr = spectatingGhostPtr_;
        }
    }
    if (spectatedGhostPtr == 0 && IsValidPtr(playerPtr)) {
        uint32_t camSet = 0;
        uint32_t camTargetId = 0;
        uint32_t localMobilId = 0xFFFFFFFFu;
        if (IsValidPtr(mobilPtr)) {
            mem::ReadUInt32(mobilPtr + kMobilGameMobilIdOff, localMobilId);
        }
        if (mem::ReadUInt32(playerPtr + kPlayerCameraSetOff, camSet) && IsValidPtr(camSet) &&
            mem::ReadUInt32(camSet + kCameraSetTargetMobilIdOff, camTargetId) &&
            camTargetId != 0 && camTargetId != 0xFFFFFFFFu && camTargetId != localMobilId) {
            for (const auto& gi : telemetry_.ghosts) {
                uint32_t gVisMobil = 0;
                uint32_t gMobilId = 0;
                if (IsValidPtr(gi.ptr) &&
                    mem::ReadUInt32(gi.ptr + kGhostVisualMobilOff, gVisMobil) && IsValidPtr(gVisMobil) &&
                    mem::ReadUInt32(gVisMobil + kMobilGameMobilIdOff, gMobilId) &&
                    gMobilId == camTargetId) {
                    spectatedGhostPtr = gi.ptr;
                    break;
                }
            }
        }
    }

    // Update spectate smoothing hook targets for the currently spectated ghost & player camera master
    if (IsValidPtr(spectatedGhostPtr) && IsValidPtr(playerPtr)) {
        uint32_t gVisMobil = 0, gVehicle = 0, gHmsItem = 0, gZoneElem = 0;
        if (mem::ReadUInt32(spectatedGhostPtr + kGhostVisualMobilOff, gVisMobil) && IsValidPtr(gVisMobil)) {
            mem::ReadUInt32(gVisMobil + kMobilSceneMobilOff, gVehicle);
        }
        if (!IsValidPtr(gVehicle)) {
            mem::ReadUInt32(spectatedGhostPtr + kGhostReplayMobilOff, gVehicle);
        }
        if (IsValidPtr(gVehicle) && mem::ReadUInt32(gVehicle + kSceneMobilItemOff, gHmsItem) && IsValidPtr(gHmsItem)) {
            uint32_t elemCount = 0, elemData = 0;
            if (mem::ReadUInt32(gHmsItem + kHmsItemElemsCountOff, elemCount) && elemCount > 0 && elemCount < 64 &&
                mem::ReadUInt32(gHmsItem + kHmsItemElemsDataOff, elemData) && IsValidPtr(elemData)) {
                mem::ReadUInt32(elemData, gZoneElem);
            }
        }
        uint32_t camSet = 0, camMaster = 0;
        if (mem::ReadUInt32(playerPtr + kPlayerCameraSetOff, camSet) && IsValidPtr(camSet)) {
            mem::ReadUInt32(camSet + kCameraSetMasterOff, camMaster);
        }
        uint32_t prevElem = g_specZoneElemPtr.load(std::memory_order_relaxed);
        if (IsValidPtr(gZoneElem) && gZoneElem != prevElem) {
            RequestSpectateSmoothReset();
        }
        g_specZoneElemPtr.store(IsValidPtr(gZoneElem) ? gZoneElem : 0, std::memory_order_relaxed);
        g_specHmsItemPtr.store(IsValidPtr(gHmsItem) ? gHmsItem : 0, std::memory_order_relaxed);
        g_specCamMasterPtr.store(IsValidPtr(camMaster) ? camMaster : 0, std::memory_order_relaxed);
        g_specSmoothActive.store(IsValidPtr(gZoneElem) || IsValidPtr(camMaster), std::memory_order_release);
    } else {
        if (g_specSmoothActive.load(std::memory_order_relaxed)) {
            ClearSpectateSmoothTargets();
        }
    }

    if (!IsValidPtr(vehiclePtr)) {
        if (IsValidPtr(spectatedGhostPtr)) {
            telemetry_.inRace = true;
            SampleSpectatedGhostTelemetry(playgroundPtr, spectatedGhostPtr, dt);
            return;
        }
        smoothedRpm_ = 0.0f;
        return;
    }
    telemetry_.vehiclePtr = vehiclePtr;
    telemetry_.inRace = true;

    // Inputs
    float gas = 0.0f, brake = 0.0f, steer = 0.0f;
    if (mem::ReadFloat(vehiclePtr + kVehicleInputGasOff, gas) && std::isfinite(gas)) {
        telemetry_.inputGas = gas;
    }
    if (mem::ReadFloat(vehiclePtr + kVehicleInputBrakeOff, brake) && std::isfinite(brake)) {
        telemetry_.inputBrake = brake;
    }
    if (mem::ReadFloat(vehiclePtr + kVehicleInputSteerOff, steer) && std::isfinite(steer)) {
        telemetry_.inputSteer = steer;
    }

    // Engine & gearbox
    float visRpm = 0.0f;
    bool hasVisRpm = (mem::ReadFloat(vehiclePtr + kVehicleVisRpmOff, visRpm) ||
                      mem::ReadFloat(vehiclePtr + kVehicleRpmOff, visRpm)) &&
                     std::isfinite(visRpm) && visRpm >= 0.0f && visRpm < 50000.0f;

    float targetRpm = 0.0f;
    bool hasTargetRpm = mem::ReadFloat(vehiclePtr + kVehicleTargetRpmOff, targetRpm) &&
                        std::isfinite(targetRpm) && targetRpm >= 0.0f && targetRpm < 50000.0f;

    if (hasVisRpm) {
        telemetry_.rpm = visRpm;
    }
    float gearTimer = 0.0f;
    if (mem::ReadFloat(vehiclePtr + kVehicleGearChangeTimerOff, gearTimer) && std::isfinite(gearTimer)) {
        telemetry_.turboTime = gearTimer;
    }
    int32_t isTurbo = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleVisIsTurboOff, isTurbo)) {
        telemetry_.isTurbo = (isTurbo != 0);
    }
    float turboRatio = 0.0f;
    if (mem::ReadFloat(vehiclePtr + kVehicleVisTurboRatioOff, turboRatio) && std::isfinite(turboRatio)) {
        telemetry_.turboRatio = turboRatio;
    }
    int32_t isRev = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleIsReverseOff, isRev)) {
        telemetry_.isReverse = (isRev != 0);
    }
    int32_t gear = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleCurGearOff, gear) && gear >= 0 && gear <= 10) {
        telemetry_.gear = telemetry_.isReverse ? -1 : gear;
    }

    float frontSpeedMs = 0.0f;
    if (mem::ReadFloat(vehiclePtr + kVehicleFrontSpeedMsOff, frontSpeedMs) && std::isfinite(frontSpeedMs)) {
        float frontKmh = frontSpeedMs * 3.6f;
        if (std::fabs(frontKmh) < 3000.0f) {
            telemetry_.frontSpeedKmh = frontKmh;
        }
    }

    // Local velocity (side, up, forward in m/s), sliding, freewheeling & 4-wheel contact/surface state
    float localVel[3] = {0.0f, 0.0f, 0.0f};
    if (mem::ReadBytes(vehiclePtr + kVehicleLocalVelOff, localVel, sizeof(localVel)) &&
        std::isfinite(localVel[0]) && std::isfinite(localVel[1]) && std::isfinite(localVel[2])) {
        telemetry_.localVelX = localVel[0];
        telemetry_.localVelY = localVel[1];
        telemetry_.localVelZ = localVel[2];
        float sideKmh = localVel[0] * 3.6f;
        if (std::fabs(sideKmh) < 3000.0f) {
            telemetry_.sideSpeedKmh = sideKmh;
        }
    } else {
        float visSideMs = 0.0f;
        if (mem::ReadFloat(vehiclePtr + kVehicleVisSideSpeedMsOff, visSideMs) && std::isfinite(visSideMs)) {
            telemetry_.sideSpeedKmh = visSideMs * 3.6f;
        }
    }
    int32_t isSliding = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleIsSlidingOff, isSliding)) {
        telemetry_.isSliding = (isSliding != 0);
    }
    int32_t slideState = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleSlideStateOff, slideState)) {
        telemetry_.slideState = slideState;
    }
    int32_t isFreeWheel = 0;
    if (mem::ReadInt32(vehiclePtr + kVehicleIsFreeWheelOff, isFreeWheel)) {
        telemetry_.isFreeWheeling = (isFreeWheel != 0);
    }

    uint32_t wCount = 0;
    uint32_t wData = 0;
    if (mem::ReadUInt32(vehiclePtr + kVehicleWheelsCountOff, wCount) &&
        wCount > 0 && wCount <= 8u &&
        mem::ReadUInt32(vehiclePtr + kVehicleWheelsDataOff, wData) &&
        IsValidPtr(wData)) {
        int32_t groundCnt = 0;
        uint32_t gMask = 0;
        uint32_t sMask = 0;
        uint32_t limit = (wCount < 4u) ? wCount : 4u;
        for (uint32_t i = 0; i < limit; ++i) {
            int32_t og = 0;
            int32_t sp = 0;
            uint16_t mat = 0;
            mem::ReadInt32(wData + i * kVehicleWheelStride + kWheelOnGroundOff, og);
            mem::ReadInt32(wData + i * kVehicleWheelStride + kWheelIsSlippingOff, sp);
            mem::ReadBytes(wData + i * kVehicleWheelStride + kWheelSurfaceIdOff, &mat, sizeof(mat));
            if (og != 0) {
                ++groundCnt;
                gMask |= (1u << i);
            }
            if (sp != 0) {
                sMask |= (1u << i);
            }
            telemetry_.wheelSurfaceIds[i] = static_cast<int32_t>(mat);
        }
        telemetry_.wheelsOnGroundCount = groundCnt;
        telemetry_.wheelsOnGroundMask = gMask;
        telemetry_.wheelsSlippingMask = sMask;
    }

    // Physics body: CHmsItem -> ZoneElems[0] -> CHmsDyna -> SHmsDynaState
    bool got3DSpeed = false;
    uint32_t hmsItemPtr = 0;
    if (mem::ReadUInt32(vehiclePtr + kSceneMobilItemOff, hmsItemPtr) && IsValidPtr(hmsItemPtr)) {
        telemetry_.hmsItemPtr = hmsItemPtr;
        uint32_t elemCount = 0;
        uint32_t elemData = 0;
        if (mem::ReadUInt32(hmsItemPtr + kHmsItemElemsCountOff, elemCount) && elemCount > 0 && elemCount < 64 &&
            mem::ReadUInt32(hmsItemPtr + kHmsItemElemsDataOff, elemData) && IsValidPtr(elemData)) {
            uint32_t elem0 = 0;
            uint32_t dynaPtr = 0;
            uint32_t dynaStatePtr = 0;
            if (mem::ReadUInt32(elemData, elem0) && IsValidPtr(elem0)) {
                telemetry_.zoneElemPtr = elem0;
            }
            if (IsValidPtr(elem0) &&
                mem::ReadUInt32(elem0 + kZoneElemDynaOff, dynaPtr) && IsValidPtr(dynaPtr) &&
                mem::ReadUInt32(dynaPtr + kDynaCurStateOff, dynaStatePtr) && IsValidPtr(dynaStatePtr)) {
                telemetry_.dynaPtr = dynaPtr;
                telemetry_.dynaStatePtr = dynaStatePtr;

                float px = 0.0f, py = 0.0f, pz = 0.0f;
                if (mem::ReadFloat(dynaStatePtr + kDynaStatePosOff + 0, px) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStatePosOff + 4, py) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStatePosOff + 8, pz) &&
                    std::isfinite(px) && std::isfinite(py) && std::isfinite(pz)) {
                    telemetry_.posX = px;
                    telemetry_.posY = py;
                    telemetry_.posZ = pz;
                }

                float vx = 0.0f, vy = 0.0f, vz = 0.0f;
                if (mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 0, vx) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 4, vy) &&
                    mem::ReadFloat(dynaStatePtr + kDynaStateVelOff + 8, vz) &&
                    std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz)) {
                    telemetry_.velX = vx;
                    telemetry_.velY = vy;
                    telemetry_.velZ = vz;
                    float kmh = std::sqrt(vx * vx + vy * vy + vz * vz) * 3.6f;
                    if (kmh >= 0.0f && kmh < 3000.0f) {
                        telemetry_.speedKmh = kmh;
                        got3DSpeed = true;
                    }
                }
            }
        }
    }

    // Keep local car safely parked while spectating a ghost so it cannot drift into CPs or Finish
    if (IsSpectatingGhost() && IsValidPtr(telemetry_.dynaPtr)) {
        const float zero3[3] = {0.0f, 0.0f, 0.0f};
        uint32_t prevStatePtr = 0;
        uint32_t curStatePtr = 0;
        mem::ReadUInt32(telemetry_.dynaPtr + kDynaPrevStateOff, prevStatePtr);
        mem::ReadUInt32(telemetry_.dynaPtr + kDynaCurStateOff, curStatePtr);
        if (IsValidPtr(curStatePtr)) {
            mem::WriteBytes(curStatePtr + kDynaStateVelOff, zero3, sizeof(zero3));
            mem::WriteBytes(curStatePtr + kDynaStateAngVelOff, zero3, sizeof(zero3));
        }
        if (IsValidPtr(prevStatePtr) && prevStatePtr != curStatePtr) {
            mem::WriteBytes(prevStatePtr + kDynaStateVelOff, zero3, sizeof(zero3));
            mem::WriteBytes(prevStatePtr + kDynaStateAngVelOff, zero3, sizeof(zero3));
        }
        mem::WriteFloat(vehiclePtr + kVehicleInputGasOff, 0.0f);
    } else {
        std::string curMapKey = !telemetry_.mapUid.empty() ? telemetry_.mapUid : telemetry_.mapName;
        if (!curMapKey.empty() && curMapKey != rewindMapKey_) {
            rewindMapKey_ = curMapKey;
            ClearRewindTapes();
        }
        if (telemetry_.raceState == 1 && rewindLastRaceTimeMs_ > 1500 && telemetry_.raceTimeMs < 1000) {
            ArchiveCurrentRewindTape();
        }

        if (rewindPreviewActive_) {
            if (telemetry_.raceState != 1 || !IsValidPtr(telemetry_.hmsItemPtr)) {
                RewindCancelPreview();
            } else {
                rewindPreviewHmsItemPtr_ = telemetry_.hmsItemPtr;
                SehSetHmsItemKinematicOnly(moduleBase_, rewindPreviewHmsItemPtr_, true);
            }
        } else if (prerollActive_) {
            StepVehiclePreroll();
        } else if (telemetry_.raceState == 1 && !telemetry_.inDialogs) {
            StepHandoverTrace();
            RecordVehicleHistorySample();
            RecordRewindTapeSample();
        }
    }

    // When spectating a ghost, populate Dashboard inputs & vehicle telemetry from the spectated ghost
    if (IsValidPtr(spectatedGhostPtr)) {
        SampleSpectatedGhostTelemetry(playgroundPtr, spectatedGhostPtr, dt);
        return;
    }

    if (!got3DSpeed) {
        telemetry_.speedKmh = std::fabs(telemetry_.frontSpeedKmh);
    }

    // Suppress TMNF StadiumCar bang-bang RPM integrator flicker:
    // UpdateEngine (0x007BD453..0x007BD549) steps EngineRpm (+0x5B4 / +0x420) toward TargetRpm (+0x5B8)
    // without clamping overshoot, causing hundreds of RPM of 50Hz sawtooth jitter at idle and steady speed.
    const bool stationaryNoGas =
        telemetry_.speedKmh < 1.5f &&
        std::fabs(telemetry_.frontSpeedKmh) < 1.5f &&
        telemetry_.inputGas < 0.05f;
    const bool frozenBeforeStart =
        telemetry_.raceState == 0 &&
        telemetry_.speedKmh < 1.0f;

    if (stationaryNoGas || frozenBeforeStart) {
        smoothedRpm_ = 0.0f;
        telemetry_.rpm = 0.0f;
    } else if (hasVisRpm) {
        float rawRpm = visRpm;
        // When EngineRpm is oscillating around TargetRpm on the ground, use clean TargetRpm
        if (hasTargetRpm && std::fabs(visRpm - targetRpm) < 850.0f) {
            rawRpm = targetRpm;
        }
        float clampedDt = (dt > 0.0f && dt < 0.25f) ? dt : 0.016f;
        float alpha = 1.0f - std::exp(-clampedDt / 0.045f);
        smoothedRpm_ += (rawRpm - smoothedRpm_) * alpha;
        if (smoothedRpm_ < 1.0f) {
            smoothedRpm_ = 0.0f;
        }
        telemetry_.rpm = smoothedRpm_;
    }
}

} // namespace op
