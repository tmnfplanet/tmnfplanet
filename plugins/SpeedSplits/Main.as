bool g_enabled = true;
bool g_showSettings = false;
bool g_alwaysVisible = false;
bool g_useFrontSpeed = false;
float g_displayDurationSec = 3.0f;

const string HUD_ID = "SpeedSplits";
const string SETTINGS_PATH = "SpeedSplits/settings.ini";
const float HUD_W = 136.0f;
const float HUD_H = 38.0f;

string g_mapKey = "";
int g_prevCp = 0;
int g_prevRaceTime = 0;
int g_prevRaceState = 0;
int g_knownBestTime = 0;
int g_sessionBestTime = 0;
bool g_seededBestTime = false;
bool g_finishedThisRun = false;

array<float> g_curRunSpeeds;
array<float> g_lastFinishedSpeeds;
array<float> g_pbSpeeds;
float g_curFinishSpeed = -1.0f;
float g_lastFinishedFinishSpeed = -1.0f;
float g_pbFinishSpeed = -1.0f;

bool g_hasPopup = false;
float g_popupSpeed = 0.0f;
float g_popupDiff = 0.0f;
bool g_popupHasRef = false;
float g_popupAgeSec = 0.0f;

float AbsF(float v) {
    return v < 0.0f ? -v : v;
}

void EnsureSize(array<float> &inout arr, uint needed) {
    uint oldLen = arr.length();
    if (needed > oldLen) {
        arr.resize(needed);
        for (uint i = oldLen; i < needed; i++) {
            arr[i] = -1.0f;
        }
    }
}

string GetMapSplitPath(const string &in mapKey) {
    if (mapKey == "") return "";
    return "SpeedSplits/" + IO::SanitizeFilename(mapKey) + ".txt";
}

void SaveMapSplits(const string &in mapKey) {
    string path = GetMapSplitPath(mapKey);
    if (path == "") return;

    string outText = "pb_time=" + g_sessionBestTime + "\n";
    outText += "finish=" + formatFloat(g_pbFinishSpeed, "", 0, 2) + "\n";
    outText += "cp=";
    for (uint i = 1; i < g_pbSpeeds.length(); i++) {
        if (i > 1) outText += ",";
        outText += formatFloat(g_pbSpeeds[i], "", 0, 2);
    }
    outText += "\n";

    IO::WriteText(path, outText);
}

void LoadMapSplits(const string &in mapKey) {
    string path = GetMapSplitPath(mapKey);
    if (path == "" || !IO::FileExists(path)) return;

    string content = IO::ReadText(path);
    if (content == "") return;

    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = lines[i];
        // Strip trailing CR if present
        if (line.length() > 0 && line.substr(line.length() - 1) == "\r") {
            line = line.substr(0, line.length() - 1);
        }
        int eq = line.findFirst("=");
        if (eq <= 0) continue;

        string key = line.substr(0, eq);
        string val = line.substr(eq + 1);

        if (key == "pb_time") {
            g_sessionBestTime = int(parseInt(val));
        } else if (key == "finish") {
            g_pbFinishSpeed = float(parseFloat(val));
        } else if (key == "cp" && val != "") {
            array<string>@ parts = val.split(",");
            g_pbSpeeds.resize(parts.length() + 1);
            g_pbSpeeds[0] = -1.0f;
            for (uint j = 0; j < parts.length(); j++) {
                g_pbSpeeds[j + 1] = float(parseFloat(parts[j]));
            }
        }
    }
}

void ResetMapData(bool deleteSavedFile = false) {
    if (deleteSavedFile && g_mapKey != "") {
        IO::DeleteFile(GetMapSplitPath(g_mapKey));
    }
    g_curRunSpeeds.resize(0);
    g_lastFinishedSpeeds.resize(0);
    g_pbSpeeds.resize(0);
    g_curFinishSpeed = -1.0f;
    g_lastFinishedFinishSpeed = -1.0f;
    g_pbFinishSpeed = -1.0f;
    g_prevCp = 0;
    g_prevRaceTime = 0;
    g_prevRaceState = 0;
    g_knownBestTime = 0;
    g_sessionBestTime = 0;
    g_seededBestTime = false;
    g_finishedThisRun = false;
    g_hasPopup = false;
}

void CopyArray(const array<float> &in src, array<float> &inout dst) {
    dst.resize(src.length());
    for (uint i = 0; i < src.length(); i++) {
        dst[i] = src[i];
    }
}

float ReadCurrentSpeed() {
    if (g_useFrontSpeed) {
        return AbsF(Game::GetFrontSpeedKmh());
    }
    return Game::GetSpeedKmh();
}

void TriggerCheckpointSplit(int cpIndex, float curSpeed) {
    if (cpIndex <= 0) return;
    uint idx = uint(cpIndex);

    EnsureSize(g_curRunSpeeds, idx + 1);
    g_curRunSpeeds[idx] = curSpeed;

    float refSpeed = -1.0f;
    if (idx < g_pbSpeeds.length() && g_pbSpeeds[idx] >= 0.0f) {
        refSpeed = g_pbSpeeds[idx];
    }

    g_hasPopup = true;
    g_popupSpeed = curSpeed;
    g_popupHasRef = (refSpeed >= 0.0f);
    g_popupDiff = g_popupHasRef ? (curSpeed - refSpeed) : 0.0f;
    g_popupAgeSec = 0.0f;
}

void TriggerFinishSplit(float curSpeed) {
    g_curFinishSpeed = curSpeed;

    float refSpeed = (g_pbFinishSpeed >= 0.0f) ? g_pbFinishSpeed : -1.0f;

    g_hasPopup = true;
    g_popupSpeed = curSpeed;
    g_popupHasRef = (refSpeed >= 0.0f);
    g_popupDiff = g_popupHasRef ? (curSpeed - refSpeed) : 0.0f;
    g_popupAgeSec = 0.0f;
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "always_visible=" + (g_alwaysVisible ? 1 : 0) + "\n";
    t += "front_speed=" + (g_useFrontSpeed ? 1 : 0) + "\n";
    t += "duration=" + formatFloat(g_displayDurationSec, "", 0, 2) + "\n";
    IO::WriteText(SETTINGS_PATH, t);
}

void LoadSettings() {
    if (!IO::FileExists(SETTINGS_PATH)) return;
    string content = IO::ReadText(SETTINGS_PATH);
    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = lines[i];
        if (line.length() > 0 && line.substr(line.length() - 1) == "\r") {
            line = line.substr(0, line.length() - 1);
        }
        int eq = line.findFirst("=");
        if (eq <= 0) continue;
        string k = line.substr(0, eq);
        string v = line.substr(eq + 1);
        if (k == "enabled") g_enabled = (parseInt(v) != 0);
        else if (k == "always_visible") g_alwaysVisible = (parseInt(v) != 0);
        else if (k == "front_speed") g_useFrontSpeed = (parseInt(v) != 0);
        else if (k == "duration") {
            float d = float(parseFloat(v));
            if (d >= 1.0f && d <= 10.0f) g_displayDurationSec = d;
        }
    }
}

void Main() {
    LoadSettings();
    print("Speed Splits plugin initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Speed Splits Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    if (g_hasPopup) {
        g_popupAgeSec += dt;
    }

    bool inRace = Game::IsInRace();
    string mapName = Game::GetMapName();
    if (mapName != "" && mapName != g_mapKey) {
        g_mapKey = mapName;
        ResetMapData(false);
        LoadMapSplits(g_mapKey);
    }

    if (!inRace) {
        g_prevCp = 0;
        g_prevRaceTime = 0;
        g_prevRaceState = 0;
        g_finishedThisRun = false;
        g_curRunSpeeds.resize(0);
        g_curFinishSpeed = -1.0f;
        return;
    }

    int curCp = Game::GetCurrentCheckpoint();
    int cpCount = Game::GetCheckpointCount();
    int lapCount = Game::GetLapCount();
    int raceTime = Game::GetRaceTime();
    int bestTime = Game::GetBestTime();
    int raceState = Game::GetRaceState(); // 0=BeforeStart, 1=Running, 2=Finished, 3=Eliminated

    if (!g_seededBestTime) {
        g_knownBestTime = bestTime;
        g_seededBestTime = true;
    }

    // Detect restart / before start (never wipe current run speeds on the Finished state)
    bool restarted = (raceState == 0) ||
                     (raceState == 1 && ((curCp == 0 && g_prevCp > 0) || (raceTime < g_prevRaceTime && raceTime < 1500)));
    if (restarted) {
        g_curRunSpeeds.resize(0);
        g_curFinishSpeed = -1.0f;
        g_prevCp = curCp;
        g_finishedThisRun = false;
    }

    int effectiveLaps = (lapCount > 0) ? lapCount : 1;
    int finishCpThreshold = (cpCount >= 0) ? ((cpCount + 1) * effectiveLaps) : -1;

    bool justFinished = (!g_finishedThisRun && raceState == 2 && g_prevRaceState == 1);
    bool newPb = (bestTime > 0 && (g_knownBestTime <= 0 || bestTime < g_knownBestTime));

    if (justFinished) {
        float finSpeed = ReadCurrentSpeed();
        TriggerFinishSplit(finSpeed);
        g_finishedThisRun = true;

        CopyArray(g_curRunSpeeds, g_lastFinishedSpeeds);
        g_lastFinishedFinishSpeed = g_curFinishSpeed;

        int finishTime = (raceTime > 0) ? raceTime : g_prevRaceTime;
        bool betterSession = (finishTime > 0 && (g_sessionBestTime <= 0 || finishTime < g_sessionBestTime));
        if (newPb || betterSession || g_pbFinishSpeed < 0.0f) {
            CopyArray(g_lastFinishedSpeeds, g_pbSpeeds);
            g_pbFinishSpeed = g_lastFinishedFinishSpeed;
            if (finishTime > 0) {
                g_sessionBestTime = finishTime;
            }
            SaveMapSplits(g_mapKey);
        }
    } else if (raceState == 1 && curCp > g_prevCp && curCp > 0) {
        if (finishCpThreshold <= 0 || curCp < finishCpThreshold) {
            float spd = ReadCurrentSpeed();
            TriggerCheckpointSplit(curCp, spd);
        }
    }

    // If TMNF commits RaceBestTime a few frames later (or on Retry after finishing a PB),
    // promote the completed run snapshot and persist it
    if (newPb) {
        g_knownBestTime = bestTime;
        if (g_lastFinishedFinishSpeed >= 0.0f) {
            CopyArray(g_lastFinishedSpeeds, g_pbSpeeds);
            g_pbFinishSpeed = g_lastFinishedFinishSpeed;
            if (bestTime > 0) {
                g_sessionBestTime = bestTime;
            }
            SaveMapSplits(g_mapKey);
        }
    }

    g_prevCp = curCp;
    g_prevRaceTime = raceTime;
    g_prevRaceState = raceState;
}

void Render() {
    if (!g_enabled) return;

    bool editMode = UI::IsHudEditMode();
    vec2 winSz = Game::GetWindowSize();
    vec2 defaultPos = vec2(winSz.x * 0.5f - HUD_W * 0.5f, winSz.y * 0.22f);

    bool shouldDraw = editMode;
    float alpha = 1.0f;

    if (!editMode && g_hasPopup && Game::IsInRace()) {
        if (g_alwaysVisible) {
            shouldDraw = true;
            alpha = 1.0f;
        } else if (g_popupAgeSec < g_displayDurationSec) {
            shouldDraw = true;
            float remaining = g_displayDurationSec - g_popupAgeSec;
            if (remaining < 0.45f) {
                alpha = remaining / 0.45f;
                if (alpha < 0.0f) alpha = 0.0f;
            }
        }
    }

    if (!shouldDraw) return;

    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(HUD_W, HUD_H));

    bool showPreview = editMode && !g_hasPopup;
    int speedInt = showPreview ? 384 : int(g_popupSpeed + 0.5f);
    bool hasRef = showPreview ? true : g_popupHasRef;
    int diffInt = showPreview ? 4 : int(g_popupDiff >= 0.0f ? (g_popupDiff + 0.5f) : (g_popupDiff - 0.5f));

    vec4 speedCol = vec4(0.98f, 0.99f, 1.00f, alpha);
    vec4 deltaBg = vec4(0.24f, 0.27f, 0.33f, 0.88f * alpha);

    if (hasRef) {
        if (diffInt > 0) {
            deltaBg = vec4(0.14f, 0.72f, 0.34f, 0.92f * alpha); // TM2020 vivid green ahead
        } else if (diffInt < 0) {
            deltaBg = vec4(0.90f, 0.44f, 0.12f, 0.92f * alpha); // TM2020 amber-orange behind
        }
    }

    // TM2020 Split Speeds two-cell banner: dark charcoal speed cell + semantic delta cell
    string speedStr = "" + speedInt;
    vec2 spdSz = UI::MeasureTextBold(speedStr, 20.0f);
    float textY = float(int(pos.y + (HUD_H - spdSz.y) * 0.5f));

    if (hasRef) {
        float leftW = float(int(HUD_W * 0.54f));
        float rightW = HUD_W - leftW;
        UI::DrawCard(pos, vec2(HUD_W, HUD_H), 0.82f * alpha, 7.0f);
        UI::DrawRectFilled(vec2(pos.x + leftW, pos.y + 1.0f), vec2(rightW - 1.0f, HUD_H - 2.0f), deltaBg, 6.0f);
        // Clean flush seam between left charcoal cell and right delta cell
        UI::DrawRectFilled(vec2(pos.x + leftW, pos.y + 1.0f), vec2(6.0f, HUD_H - 2.0f), deltaBg, 0.0f);

        float spdX = float(int(pos.x + (leftW - spdSz.x) * 0.5f));
        UI::DrawTextShadow(vec2(spdX, textY), speedStr, speedCol, 20.0f, true);

        string diffStr = (diffInt > 0 ? "+" : "") + diffInt;
        vec2 difSz = UI::MeasureTextBold(diffStr, 20.0f);
        float difX = float(int(pos.x + leftW + (rightW - difSz.x) * 0.5f));
        UI::DrawTextShadow(vec2(difX, textY), diffStr, vec4(1.0f, 1.0f, 1.0f, alpha), 20.0f, true);
    } else {
        UI::DrawCard(pos, vec2(HUD_W, HUD_H), 0.82f * alpha, 7.0f);
        float startX = float(int(pos.x + (HUD_W - spdSz.x) * 0.5f));
        UI::DrawTextShadow(vec2(startX, textY), speedStr, speedCol, 20.0f, true);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(340, 220));
    if (UI::Begin("Speed Splits Settings", g_showSettings)) {
        bool changed = false;
        bool bv;
        bv = UI::Checkbox("Enable Speed Splits", g_enabled); if (bv != g_enabled) { g_enabled = bv; changed = true; }
        bv = UI::Checkbox("Always keep last split visible", g_alwaysVisible); if (bv != g_alwaysVisible) { g_alwaysVisible = bv; changed = true; }
        bv = UI::Checkbox("Use Front Speed instead of 3D Speed", g_useFrontSpeed); if (bv != g_useFrontSpeed) { g_useFrontSpeed = bv; changed = true; }
        float fv = UI::SliderFloat("Display Duration (s)", g_displayDurationSec, 1.0f, 10.0f);
        if (fv != g_displayDurationSec) { g_displayDurationSec = fv; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (UI::Button(UI::IsHudEditMode() ? "Done Editing HUD" : "Move HUD on Screen (F4)")) {
            UI::SetHudEditMode(!UI::IsHudEditMode());
        }
        UI::SameLine();
        if (UI::Button("Reset Position")) {
            UI::ResetHudPos(HUD_ID);
        }
        UI::SameLine();
        if (UI::Button("Clear Splits")) {
            ResetMapData(true);
        }
    }
    UI::End();
}
