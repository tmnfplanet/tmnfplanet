// Grinding Stats for TMNFPlanet (persisted per map under PluginData/GrindingStats)

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showSession = true;
bool g_showTotal = true;

const string HUD_ID = "GrindingStats";
const string SETTINGS_PATH = "GrindingStats/settings.ini";

string g_mapKey = "";
float g_sessTimeSec = 0.0f;
int g_sessResets = 0;
int g_sessFinishes = 0;
int g_sessRespawns = 0;

float g_totalTimeSec = 0.0f;
int g_totalResets = 0;
int g_totalFinishes = 0;
int g_totalRespawns = 0;

int g_prevRaceState = 0;
int g_prevRaceTime = 0;
int g_prevRespawns = 0;
bool g_ranSinceReset = false;
bool g_finishedThisRun = false;
float g_saveTimer = 0.0f;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string GetStatsPath(const string &in mapKey) {
    if (mapKey == "") return "";
    return "GrindingStats/" + IO::SanitizeFilename(mapKey) + ".txt";
}

void SaveStats() {
    if (g_mapKey == "") return;
    string t = "";
    t += "time=" + int(g_totalTimeSec) + "\n";
    t += "resets=" + g_totalResets + "\n";
    t += "finishes=" + g_totalFinishes + "\n";
    t += "respawns=" + g_totalRespawns + "\n";
    IO::WriteText(GetStatsPath(g_mapKey), t);
}

void LoadStats(const string &in mapKey) {
    g_sessTimeSec = 0.0f;
    g_sessResets = 0;
    g_sessFinishes = 0;
    g_sessRespawns = 0;
    g_totalTimeSec = 0.0f;
    g_totalResets = 0;
    g_totalFinishes = 0;
    g_totalRespawns = 0;
    g_ranSinceReset = false;
    g_finishedThisRun = false;

    string path = GetStatsPath(mapKey);
    if (path == "" || !IO::FileExists(path)) return;
    string content = IO::ReadText(path);
    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        int eq = line.findFirst("=");
        if (eq <= 0) continue;
        string k = line.substr(0, eq);
        int v = int(parseInt(line.substr(eq + 1)));
        if (k == "time") g_totalTimeSec = float(v);
        else if (k == "resets") g_totalResets = v;
        else if (k == "finishes") g_totalFinishes = v;
        else if (k == "respawns") g_totalRespawns = v;
    }
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "show_session=" + (g_showSession ? 1 : 0) + "\n";
    t += "show_total=" + (g_showTotal ? 1 : 0) + "\n";
    IO::WriteText(SETTINGS_PATH, t);
}

void LoadSettings() {
    if (!IO::FileExists(SETTINGS_PATH)) return;
    string content = IO::ReadText(SETTINGS_PATH);
    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        int eq = line.findFirst("=");
        if (eq <= 0) continue;
        string k = line.substr(0, eq);
        bool b = (parseInt(line.substr(eq + 1)) != 0);
        if (k == "enabled") g_enabled = b;
        else if (k == "only_race") g_showOnlyInRace = b;
        else if (k == "show_session") g_showSession = b;
        else if (k == "show_total") g_showTotal = b;
    }
}

void Main() {
    LoadSettings();
    print("Grinding Stats initialized.");
}

void OnDestroyed() {
    SaveStats();
}

void RenderMenu() {
    if (UI::MenuItem("Grinding Stats Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    string mapName = Game::GetMapName();
    if (mapName != "" && mapName != g_mapKey) {
        if (g_mapKey != "") {
            SaveStats();
        }
        g_mapKey = mapName;
        LoadStats(g_mapKey);
    }

    if (!Game::IsInRace()) {
        if (g_saveTimer > 0.5f && g_mapKey != "") {
            SaveStats();
            g_saveTimer = 0.0f;
        }
        g_prevRaceState = 0;
        g_prevRaceTime = 0;
        g_prevRespawns = 0;
        g_ranSinceReset = false;
        g_finishedThisRun = false;
        return;
    }

    if (!Game::IsInDialogs() && dt > 0.0f && dt < 0.5f) {
        g_sessTimeSec += dt;
        g_totalTimeSec += dt;
        g_saveTimer += dt;
        if (g_saveTimer >= 10.0f) {
            SaveStats();
            g_saveTimer = 0.0f;
        }
    }

    int raceState = Game::GetRaceState();
    int raceTime = Game::GetRaceTime();
    int respawns = Game::GetRespawnCount();

    if (raceState == 1 && raceTime > 500) {
        g_ranSinceReset = true;
    }

    // Count reset when transitioning back to BeforeStart or restarting mid-run
    bool restarted = (raceState == 0 && g_prevRaceState != 0) ||
                     (raceState == 1 && g_prevRaceState == 1 && raceTime < g_prevRaceTime && raceTime < 1500);
    if (restarted) {
        if (g_ranSinceReset) {
            g_sessResets++;
            g_totalResets++;
            g_ranSinceReset = false;
        }
        g_finishedThisRun = false;
        g_prevRespawns = 0;
    }

    if (raceState == 1 && respawns > g_prevRespawns) {
        int diff = respawns - g_prevRespawns;
        g_sessRespawns += diff;
        g_totalRespawns += diff;
    }

    if (!g_finishedThisRun && raceState == 2 && g_prevRaceState == 1) {
        g_sessFinishes++;
        g_totalFinishes++;
        g_finishedThisRun = true;
        g_ranSinceReset = false;
        SaveStats();
        g_saveTimer = 0.0f;
    }

    g_prevRaceState = raceState;
    g_prevRaceTime = raceTime;
    g_prevRespawns = respawns;
}

void Render() {
    if (!g_enabled || (!g_showSession && !g_showTotal)) return;

    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    bool preview = (!inRace && editMode);
    int sTime = preview ? 492 : int(g_sessTimeSec);
    int tTime = preview ? 3812 : int(g_totalTimeSec);
    int sRes = preview ? 18 : g_sessResets;
    int tRes = preview ? 142 : g_totalResets;
    int sFin = preview ? 6 : g_sessFinishes;
    int tFin = preview ? 39 : g_totalFinishes;
    int sRsp = preview ? 9 : g_sessRespawns;
    int tRsp = preview ? 64 : g_totalRespawns;

    bool both = g_showSession && g_showTotal;
    float hudW = both ? 248.0f : 178.0f;
    float hudH = 112.0f;

    vec2 defaultPos = vec2(24.0f, 24.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    UI::DrawCard(pos, vec2(hudW, hudH), 0.78f, 8.0f);

    float y = pos.y + 9.0f;
    float col1Right = both ? (pos.x + hudW - 84.0f) : (pos.x + hudW - 12.0f);
    float col2Right = pos.x + hudW - 12.0f;

    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(y))), "Grinding Stats", vec4(0.96f, 0.98f, 1.0f, 1.0f), 14.5f);
    if (g_showSession) {
        vec2 sz = UI::MeasureTextBold("Sess", 12.5f);
        UI::DrawTextBold(vec2(float(int(col1Right - sz.x)), float(int(y + 1.0f))), "Sess", vec4(0.32f, 0.82f, 0.98f, 1.0f), 12.5f);
    }
    if (g_showTotal) {
        vec2 sz = UI::MeasureTextBold("Total", 12.5f);
        float rx = both ? col2Right : col1Right;
        UI::DrawTextBold(vec2(float(int(rx - sz.x)), float(int(y + 1.0f))), "Total", vec4(0.94f, 0.76f, 0.28f, 1.0f), 12.5f);
    }
    UI::DrawLine(vec2(pos.x + 10.0f, y + 20.0f), vec2(pos.x + hudW - 10.0f, y + 20.0f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);

    array<string> labels = {"Time", "Resets", "Finishes", "Respawns"};
    array<string> sessVals = {Text::FormatDurationSec(sTime), "" + sRes, "" + sFin, "" + sRsp};
    array<string> totVals = {Text::FormatDurationSec(tTime), "" + tRes, "" + tFin, "" + tRsp};

    y += 24.0f;
    for (uint i = 0; i < 4; i++) {
        float ry = float(int(y + float(i) * 20.0f));
        if (i % 2 == 1) {
            UI::DrawRectFilled(vec2(pos.x + 6.0f, ry - 1.0f), vec2(hudW - 12.0f, 18.0f), vec4(1.0f, 1.0f, 1.0f, 0.03f), 3.0f);
        }
        UI::DrawTextEx(vec2(float(int(pos.x + 12.0f)), ry), labels[i], vec4(0.68f, 0.73f, 0.81f, 1.0f), 14.0f);
        if (g_showSession) {
            vec2 sz = UI::MeasureTextEx(sessVals[i], 14.0f);
            UI::DrawTextEx(vec2(float(int(col1Right - sz.x)), ry), sessVals[i], vec4(0.94f, 0.96f, 1.0f, 1.0f), 14.0f);
        }
        if (g_showTotal) {
            vec2 sz = UI::MeasureTextEx(totVals[i], 14.0f);
            float rx = both ? col2Right : col1Right;
            UI::DrawTextEx(vec2(float(int(rx - sz.x)), ry), totVals[i], vec4(0.95f, 0.86f, 0.60f, 1.0f), 14.0f);
        }
    }
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(360, 225));
    if (UI::Begin("Grinding Stats Settings", g_showSettings)) {
        bool changed = false;
        bool v;
        v = UI::Checkbox("Enable Grinding Stats", g_enabled); if (v != g_enabled) { g_enabled = v; changed = true; }
        v = UI::Checkbox("Only show in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }
        v = UI::Checkbox("Show Session column", g_showSession); if (v != g_showSession) { g_showSession = v; changed = true; }
        v = UI::Checkbox("Show Total column", g_showTotal); if (v != g_showTotal) { g_showTotal = v; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (UI::Button(UI::IsHudEditMode() ? "Done Editing HUD" : "Move HUD on Screen (F4)")) {
            UI::SetHudEditMode(!UI::IsHudEditMode());
        }
        UI::SameLine();
        if (UI::Button("Reset Position")) {
            UI::ResetHudPos(HUD_ID);
        }

        if (UI::Button("Reset Session")) {
            g_sessTimeSec = 0.0f;
            g_sessResets = 0;
            g_sessFinishes = 0;
            g_sessRespawns = 0;
        }
        UI::SameLine();
        if (UI::Button("Reset Map Total")) {
            g_totalTimeSec = 0.0f;
            g_totalResets = 0;
            g_totalFinishes = 0;
            g_totalRespawns = 0;
            SaveStats();
        }
    }
    UI::End();
}
