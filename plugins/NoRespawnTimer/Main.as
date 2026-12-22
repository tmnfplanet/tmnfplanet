// No-Respawn Timer for TMNFPlanet

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_onlyWhenRespawned = true;
bool g_showLostTime = true;

const string HUD_ID = "NoRespawnTimer";
const string SETTINGS_PATH = "NoRespawnTimer/settings.ini";
const float HUD_W = 218.0f;
const float HUD_H = 54.0f;

string g_mapKey = "";
int g_prevCp = 0;
int g_prevRespawns = 0;
int g_prevRaceTime = 0;
int g_prevRaceState = 0;
int g_segmentStartMs = 0;
int g_lostMs = 0;
int g_lastRespawnMs = -10000;
bool g_wasPrerollActive = false;
bool g_prerollIsRespawn = false;
bool g_finishedThisRun = false;
int g_finalNoRespawnMs = 0;
int g_finalLostMs = 0;
int g_finalRespawns = 0;

void ResetRun() {
    g_prevCp = 0;
    g_prevRespawns = 0;
    g_segmentStartMs = 0;
    g_lostMs = 0;
    g_lastRespawnMs = -10000;
    g_wasPrerollActive = false;
    g_prerollIsRespawn = false;
    g_finishedThisRun = false;
    g_finalNoRespawnMs = 0;
    g_finalLostMs = 0;
    g_finalRespawns = 0;
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "only_respawned=" + (g_onlyWhenRespawned ? 1 : 0) + "\n";
    t += "show_lost=" + (g_showLostTime ? 1 : 0) + "\n";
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
        bool b = (parseInt(line.substr(eq + 1)) != 0);
        if (k == "enabled") g_enabled = b;
        else if (k == "only_race") g_showOnlyInRace = b;
        else if (k == "only_respawned") g_onlyWhenRespawned = b;
        else if (k == "show_lost") g_showLostTime = b;
    }
}

void Main() {
    LoadSettings();
    print("No-Respawn Timer initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("No-Respawn Timer Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    string mapName = Game::GetMapName();
    if (mapName != "" && mapName != g_mapKey) {
        g_mapKey = mapName;
        ResetRun();
    }

    if (!Game::IsInRace()) {
        ResetRun();
        g_prevRaceTime = 0;
        g_prevRaceState = 0;
        return;
    }

    int curCp = Game::GetCurrentCheckpoint();
    int respawns = Game::GetRespawnCount();
    int raceTime = Game::GetRaceTime();
    int raceState = Game::GetRaceState();

    bool restarted = (raceState == 0) ||
                     (raceState == 1 && ((curCp == 0 && g_prevCp > 0) || (raceTime < g_prevRaceTime && raceTime < 1500)));
    if (restarted) {
        ResetRun();
    }

    bool prerollNow = Game::IsVehiclePrerollActive();

    if (raceState == 1) {
        if (!prerollNow && curCp > g_prevCp && curCp > 0) {
            g_segmentStartMs = raceTime;
        }
        if (respawns > g_prevRespawns) {
            int lost = raceTime - g_segmentStartMs;
            if (lost > 0) {
                g_lostMs += lost;
            }
            g_segmentStartMs = raceTime;
            g_lastRespawnMs = raceTime;
        }
        // Exclude flying-respawn preroll time (and the brief trigger delay before preroll starts)
        // so the No-Respawn timer stays paused at the CP time until control hands back to the player.
        if (prerollNow && !g_wasPrerollActive) {
            g_prerollIsRespawn = (raceTime - g_lastRespawnMs >= 0 && raceTime - g_lastRespawnMs < 350);
        }
        if (prerollNow || g_wasPrerollActive) {
            if (g_prerollIsRespawn) {
                int extraLost = raceTime - g_segmentStartMs;
                if (extraLost > 0) {
                    g_lostMs += extraLost;
                }
                g_segmentStartMs = raceTime;
            } else {
                // Non-respawn practice spot load (e.g. F7): exclude only the preroll frames themselves
                int dtMs = raceTime - g_prevRaceTime;
                if (dtMs > 0 && dtMs < 500) {
                    g_lostMs += dtMs;
                }
            }
        }
        if (!prerollNow) {
            g_prerollIsRespawn = false;
        }
    } else if (!g_finishedThisRun && raceState == 2 && g_prevRaceState == 1) {
        int finTime = (raceTime > 0) ? raceTime : g_prevRaceTime;
        g_finalNoRespawnMs = finTime - g_lostMs;
        if (g_finalNoRespawnMs < 0) g_finalNoRespawnMs = 0;
        g_finalLostMs = g_lostMs;
        g_finalRespawns = respawns;
        g_finishedThisRun = true;
    }

    g_wasPrerollActive = (raceState == 1) ? prerollNow : false;
    g_prevCp = curCp;
    g_prevRespawns = respawns;
    g_prevRaceTime = raceTime;
    g_prevRaceState = raceState;
}

string GetMedalName(int ms) {
    if (ms <= 0) return "";
    int at = Game::GetAuthorTime();
    int gt = Game::GetGoldTime();
    int st = Game::GetSilverTime();
    int bt = Game::GetBronzeTime();
    if (at > 0 && ms <= at) return "Author";
    if (gt > 0 && ms <= gt) return "Gold";
    if (st > 0 && ms <= st) return "Silver";
    if (bt > 0 && ms <= bt) return "Bronze";
    return "";
}

vec4 GetMedalColor(const string &in medal) {
    if (medal == "Author") return vec4(0.10f, 0.88f, 0.42f, 1.0f);
    if (medal == "Gold") return vec4(0.98f, 0.82f, 0.24f, 1.0f);
    if (medal == "Silver") return vec4(0.78f, 0.83f, 0.88f, 1.0f);
    if (medal == "Bronze") return vec4(0.84f, 0.52f, 0.26f, 1.0f);
    return vec4(0.32f, 0.84f, 1.00f, 1.0f);
}

void Render() {
    if (!g_enabled) return;

    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    int respawns = inRace ? (g_finishedThisRun ? g_finalRespawns : Game::GetRespawnCount()) : 2;
    if (!editMode && g_onlyWhenRespawned && respawns <= 0) return;

    vec2 winSz = Game::GetWindowSize();
    vec2 defaultPos = vec2(winSz.x * 0.5f - HUD_W * 0.5f, winSz.y - HUD_H - 86.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(HUD_W, HUD_H));

    bool preview = (!inRace && editMode);
    int nrTime = preview ? 23840 : (g_finishedThisRun ? g_finalNoRespawnMs : (Game::GetRaceTime() - g_lostMs));
    if (nrTime < 0) nrTime = 0;
    int lostMs = preview ? 3420 : (g_finishedThisRun ? g_finalLostMs : g_lostMs);

    string medal = (!preview && g_finishedThisRun) ? GetMedalName(nrTime) : (preview ? "Author" : "");
    vec4 accent = (medal != "") ? GetMedalColor(medal) : vec4(0.32f, 0.84f, 1.00f, 1.0f);

    UI::DrawCard(pos, vec2(HUD_W, HUD_H), 0.78f, 8.0f, accent);

    string topLabel = "NO-RESPAWN";
    string topVal = Text::FormatTimeMs(nrTime);
    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 10.0f))), topLabel, vec4(0.60f, 0.65f, 0.73f, 1.0f), 12.5f);
    vec2 vSz = UI::MeasureTextBold(topVal, 17.5f);
    UI::DrawTextShadow(vec2(float(int(pos.x + HUD_W - 12.0f - vSz.x)), float(int(pos.y + 7.0f))), topVal, accent, 17.5f, true);

    string subText = "";
    if (g_finishedThisRun && medal != "") {
        subText = medal + "  (-" + Text::FormatTimeMs(lostMs) + ")";
    } else if (g_showLostTime) {
        subText = "Lost -" + Text::FormatTimeMs(lostMs) + "  (" + respawns + " resp)";
    } else {
        subText = "Respawns: " + respawns;
    }
    UI::DrawTextEx(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 31.0f))), subText, vec4(0.68f, 0.73f, 0.80f, 0.95f), 13.0f);
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(350, 210));
    if (UI::Begin("No-Respawn Timer Settings", g_showSettings)) {
        bool changed = false;
        bool v;
        v = UI::Checkbox("Enable No-Respawn Timer", g_enabled); if (v != g_enabled) { g_enabled = v; changed = true; }
        v = UI::Checkbox("Only show in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }
        v = UI::Checkbox("Only show after a respawn", g_onlyWhenRespawned); if (v != g_onlyWhenRespawned) { g_onlyWhenRespawned = v; changed = true; }
        v = UI::Checkbox("Show time lost", g_showLostTime); if (v != g_showLostTime) { g_showLostTime = v; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (UI::Button(UI::IsHudEditMode() ? "Done Editing HUD" : "Move HUD on Screen (F4)")) {
            UI::SetHudEditMode(!UI::IsHudEditMode());
        }
        UI::SameLine();
        if (UI::Button("Reset Position")) {
            UI::ResetHudPos(HUD_ID);
        }
    }
    UI::End();
}
