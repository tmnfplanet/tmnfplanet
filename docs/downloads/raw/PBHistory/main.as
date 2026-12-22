// PB History & Session Tracker for TMNFPlanet
// Persists every legitimate Personal Best improvement to PluginData/PBHistory/history.tsv.

const string HUD_ID = "PBHistory";
const string SETTINGS_PATH = "PBHistory/settings.ini";
const string HISTORY_PATH = "PBHistory/history.tsv";
const uint MAX_HISTORY_ENTRIES = 500;

bool g_enabled = true;
bool g_showHud = true;
bool g_showOnlyInRace = true;
bool g_windowOpen = false;
float g_bgOpacity = 0.82f;
bool g_filterCurrentMap = false;
string g_searchFilter = "";
bool g_confirmClear = false;

class PBRecord {
    int64 stamp;
    string mapUid;
    string mapName;
    int oldPbMs;
    int newPbMs;
    string medal;
}

array<PBRecord@> g_records;

// Current map & live finish gating state
string g_curMapKey = "";
string g_curMapUid = "";
string g_curMapName = "";
int g_knownPbMs = 0;
bool g_sawRunning = false;
bool g_loggedThisFinish = false;

// Session summary counters
int g_sessionPbCount = 0;
int g_sessionTimeSavedMs = 0;
int g_lastSessionDeltaMs = 0;
string g_lastSessionMap = "";
float g_flashTimer = 0.0f;
string g_flashText = "";

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string ToLowerAscii(const string &in s) {
    string outStr = s;
    for (uint i = 0; i < outStr.length(); i++) {
        uint8 c = outStr[i];
        if (c >= 65 && c <= 90) {
            outStr[i] = c + 32;
        }
    }
    return outStr;
}

string CleanField(const string &in s) {
    string outStr = "";
    for (uint i = 0; i < s.length(); i++) {
        string ch = s.substr(i, 1);
        if (ch == "\t" || ch == "\n" || ch == "\r") outStr += " ";
        else outStr += ch;
    }
    return outStr;
}

string DetermineMedal(int timeMs) {
    if (timeMs <= 0) return "-";
    int at = Game::GetAuthorTime();
    int gt = Game::GetGoldTime();
    int st = Game::GetSilverTime();
    int bt = Game::GetBronzeTime();
    if (at > 0 && timeMs <= at) return "AT";
    if (gt > 0 && timeMs <= gt) return "Gold";
    if (st > 0 && timeMs <= st) return "Silver";
    if (bt > 0 && timeMs <= bt) return "Bronze";
    return "None";
}

vec4 MedalColor(const string &in m) {
    if (m == "AT") return vec4(0.28f, 0.94f, 0.56f, 1.0f);
    if (m == "Gold") return vec4(0.98f, 0.84f, 0.25f, 1.0f);
    if (m == "Silver") return vec4(0.80f, 0.84f, 0.90f, 1.0f);
    if (m == "Bronze") return vec4(0.86f, 0.55f, 0.30f, 1.0f);
    return vec4(0.58f, 0.64f, 0.72f, 1.0f);
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "show_hud=" + (g_showHud ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "opacity=" + g_bgOpacity + "\n";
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
        string v = line.substr(eq + 1);
        if (k == "enabled") g_enabled = (parseInt(v) != 0);
        else if (k == "show_hud") g_showHud = (parseInt(v) != 0);
        else if (k == "only_race") g_showOnlyInRace = (parseInt(v) != 0);
        else if (k == "opacity") {
            float op = float(parseFloat(v));
            if (op >= 0.2f && op <= 1.0f) g_bgOpacity = op;
        }
    }
}

void SaveHistory() {
    string t = "";
    for (uint i = 0; i < g_records.length(); i++) {
        PBRecord@ r = g_records[i];
        t += r.stamp + "\t" + CleanField(r.mapUid) + "\t" + CleanField(r.mapName) +
             "\t" + r.oldPbMs + "\t" + r.newPbMs + "\t" + CleanField(r.medal) + "\n";
    }
    IO::WriteText(HISTORY_PATH, t);
}

void LoadHistory() {
    g_records.resize(0);
    if (!IO::FileExists(HISTORY_PATH)) return;
    string content = IO::ReadText(HISTORY_PATH);
    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        if (line == "") continue;
        array<string>@ cols = line.split("\t");
        if (cols.length() < 6) continue;
        PBRecord r;
        r.stamp = parseInt(cols[0]);
        r.mapUid = cols[1];
        r.mapName = cols[2];
        r.oldPbMs = int(parseInt(cols[3]));
        r.newPbMs = int(parseInt(cols[4]));
        r.medal = cols[5];
        if (r.newPbMs > 0) {
            g_records.insertLast(@r);
        }
    }
}

void RecordNewPB(int oldPbMs, int newPbMs) {
    PBRecord r;
    r.stamp = Time::Stamp;
    r.mapUid = g_curMapUid;
    r.mapName = Text::StripFormatCodes(g_curMapName);
    if (r.mapName == "") r.mapName = g_curMapUid;
    r.oldPbMs = oldPbMs;
    r.newPbMs = newPbMs;
    r.medal = DetermineMedal(newPbMs);

    g_records.insertAt(0, @r);
    while (g_records.length() > MAX_HISTORY_ENTRIES) {
        g_records.removeLast();
    }
    SaveHistory();

    g_sessionPbCount++;
    int deltaMs = (oldPbMs > 0) ? (oldPbMs - newPbMs) : 0;
    if (deltaMs > 0) g_sessionTimeSavedMs += deltaMs;
    g_lastSessionDeltaMs = deltaMs;
    g_lastSessionMap = r.mapName;

    if (deltaMs > 0) {
        g_flashText = "NEW PB! -" + Text::FormatTimeMs(deltaMs) + " (" + Text::FormatTimeMs(newPbMs) + ")";
    } else {
        g_flashText = "FIRST PB! " + Text::FormatTimeMs(newPbMs);
    }
    g_flashTimer = 4.0f;
}

void Main() {
    LoadSettings();
    LoadHistory();
    print("PB History & Session Tracker initialized (" + g_records.length() + " records).");
}

void RenderMenu() {
    if (UI::MenuItem("PB History & Session Tracker", "", g_windowOpen)) {
        g_windowOpen = !g_windowOpen;
    }
}

void Update(float dt) {
    if (g_flashTimer > 0.0f) {
        g_flashTimer -= dt;
        if (g_flashTimer < 0.0f) g_flashTimer = 0.0f;
    }
    if (!g_enabled) return;

    string rawName = Game::GetMapName();
    string uid = Game::GetMapUid();
    string key = (uid != "") ? uid : rawName;

    if (key != "" && key != g_curMapKey) {
        g_curMapKey = key;
        g_curMapUid = uid;
        g_curMapName = rawName;
        g_knownPbMs = Game::GetBestTime();
        g_sawRunning = false;
        g_loggedThisFinish = false;
    } else if (key == "" && g_curMapKey != "") {
        g_curMapKey = "";
        g_curMapUid = "";
        g_curMapName = "";
        g_knownPbMs = 0;
        g_sawRunning = false;
        g_loggedThisFinish = false;
    }

    if (!Game::IsInRace() || g_curMapKey == "") {
        g_sawRunning = false;
        g_loggedThisFinish = false;
        return;
    }

    int rs = Game::GetRaceState();
    int rt = Game::GetRaceTime();
    int curBest = Game::GetBestTime();

    if (rs == 0) {
        g_sawRunning = false;
        g_loggedThisFinish = false;
        if (curBest > 0 && (g_knownPbMs <= 0 || curBest < g_knownPbMs)) {
            g_knownPbMs = curBest;
        }
    } else if (rs == 1) {
        g_sawRunning = true;
        g_loggedThisFinish = false;
        if (g_knownPbMs <= 0 && curBest > 0) {
            g_knownPbMs = curBest;
        }
    } else if (rs == 2 && g_sawRunning && !g_loggedThisFinish) {
        g_loggedThisFinish = true;
        g_sawRunning = false;
        if (!Game::IsRunInvalidForFinish() && rt > 0) {
            int finishMs = rt;
            if (g_knownPbMs <= 0 || finishMs < g_knownPbMs) {
                int prevPb = g_knownPbMs;
                g_knownPbMs = finishMs;
                RecordNewPB(prevPb, finishMs);
            }
        }
    }
}

void Render() {
    if (!g_enabled || !g_showHud) return;
    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    float w = 220.0f;
    float h = (g_flashTimer > 0.0f) ? 62.0f : 44.0f;
    vec2 win = Game::GetWindowSize();
    vec2 pos = UI::HudWidget(HUD_ID, vec2(16.0f, 128.0f), vec2(w, h));

    vec4 accentCol = (g_flashTimer > 0.0f) ? vec4(0.18f, 0.88f, 0.48f, 0.95f) : vec4(0.0f, 0.0f, 0.0f, 0.0f);
    UI::DrawCard(pos, vec2(w, h), g_bgOpacity, 8.0f, accentCol);

    float x = float(int(pos.x + 12.0f));
    float y = float(int(pos.y + 8.0f));

    // Row 1: Session PBs & total saved
    string leftTxt = "Session PBs  " + g_sessionPbCount;
    UI::DrawTextBold(vec2(x, y), leftTxt, vec4(0.95f, 0.97f, 1.0f, 1.0f), 14.0f);

    string savedTxt = (g_sessionTimeSavedMs > 0) ? ("-" + Text::FormatTimeMs(g_sessionTimeSavedMs)) : "0.00";
    vec2 sSz = UI::MeasureTextBold(savedTxt, 14.0f);
    vec4 sCol = (g_sessionTimeSavedMs > 0) ? vec4(0.24f, 0.90f, 0.52f, 1.0f) : vec4(0.56f, 0.61f, 0.69f, 1.0f);
    UI::DrawTextBold(vec2(float(int(pos.x + w - 12.0f - sSz.x)), y), savedTxt, sCol, 14.0f);

    // Row 2: Total logged or last PB
    y += 18.0f;
    if (g_lastSessionMap != "") {
        string shortMap = (g_lastSessionMap.length() > 18) ? (g_lastSessionMap.substr(0, 15) + "...") : g_lastSessionMap;
        string sub = "Last: " + shortMap;
        UI::DrawTextEx(vec2(x, y), sub, vec4(0.64f, 0.69f, 0.77f, 1.0f), 13.0f);
    } else {
        UI::DrawTextEx(vec2(x, y), "History: " + g_records.length() + " PBs", vec4(0.60f, 0.65f, 0.74f, 1.0f), 13.0f);
    }

    if (g_flashTimer > 0.0f) {
        y += 18.0f;
        UI::DrawTextBold(vec2(x, y), g_flashText, vec4(0.26f, 0.94f, 0.56f, 1.0f), 13.5f);
    }
}

void RenderInterface() {
    if (!g_windowOpen) return;
    UI::SetNextWindowSize(vec2(560.0f, 440.0f));
    if (UI::Begin("PB History & Session Tracker", g_windowOpen)) {
        // Session summary banner
        UI::TextColored(vec4(0.42f, 0.84f, 1.0f, 1.0f),
            "Session: " + g_sessionPbCount + " PBs  |  Time Saved: -" + Text::FormatTimeMs(g_sessionTimeSavedMs) +
            "  |  Total Logged: " + g_records.length());

        UI::Separator();

        // Filter & settings controls
        g_filterCurrentMap = UI::Checkbox("Current map only", g_filterCurrentMap);
        UI::SameLine();
        UI::SetNextItemWidth(200.0f);
        g_searchFilter = UI::InputText("Search map", g_searchFilter);

        if (UI::CollapsingHeader("HUD & Settings")) {
            bool changed = false;
            bool b = UI::Checkbox("Enable PB Tracker", g_enabled);
            if (b != g_enabled) { g_enabled = b; changed = true; }
            b = UI::Checkbox("Show compact session HUD", g_showHud);
            if (b != g_showHud) { g_showHud = b; changed = true; }
            b = UI::Checkbox("Show HUD only in race", g_showOnlyInRace);
            if (b != g_showOnlyInRace) { g_showOnlyInRace = b; changed = true; }
            float op = UI::SliderFloat("HUD Opacity", g_bgOpacity, 0.2f, 1.0f);
            if (op != g_bgOpacity) { g_bgOpacity = op; changed = true; }
            if (changed) SaveSettings();

            if (UI::Button("Reset HUD Position")) {
                UI::ResetHudPos(HUD_ID);
            }
            UI::SameLine();
            if (!g_confirmClear) {
                if (UI::Button("Clear All History")) {
                    g_confirmClear = true;
                }
            } else {
                if (UI::Button("Confirm Clear?")) {
                    g_records.resize(0);
                    SaveHistory();
                    g_confirmClear = false;
                }
                UI::SameLine();
                if (UI::Button("Cancel")) {
                    g_confirmClear = false;
                }
            }
        }

        UI::Separator();
        UI::BeginChild("pb_hist_list", vec2(0.0f, 0.0f), true);
        if (g_records.length() == 0) {
            UI::TextColored(vec4(0.65f, 0.70f, 0.78f, 1.0f), "No PBs recorded yet. Finish a valid run faster than your PB to log it here.");
        } else {
            string filterLower = ToLowerAscii(g_searchFilter);
            int shown = 0;
            for (uint i = 0; i < g_records.length(); i++) {
                PBRecord@ r = g_records[i];
                if (g_filterCurrentMap && g_curMapKey != "") {
                    bool matchUid = (g_curMapUid != "" && r.mapUid == g_curMapUid);
                    bool matchName = (Text::StripFormatCodes(g_curMapName) == r.mapName);
                    if (!matchUid && !matchName) continue;
                }
                if (filterLower != "" && ToLowerAscii(r.mapName).findFirst(filterLower) < 0) {
                    continue;
                }

                string dateStr = Time::FormatStamp(r.stamp);
                if (dateStr == "") dateStr = "----";
                string deltaStr = (r.oldPbMs > 0) ? ("-" + Text::FormatTimeMs(r.oldPbMs - r.newPbMs)) : "First";

                UI::TextColored(vec4(0.58f, 0.65f, 0.75f, 1.0f), dateStr);
                UI::SameLine();
                UI::TextColored(MedalColor(r.medal), "[" + r.medal + "]");
                UI::SameLine();
                UI::Text(Text::FormatTimeMs(r.newPbMs));
                UI::SameLine();
                UI::TextColored(vec4(0.32f, 0.94f, 0.56f, 1.0f), "(" + deltaStr + ")");
                UI::SameLine();
                UI::TextColored(vec4(0.88f, 0.92f, 0.98f, 1.0f), r.mapName);
                shown++;
            }
            if (shown == 0) {
                UI::TextColored(vec4(0.65f, 0.70f, 0.78f, 1.0f), "No matching PB records.");
            }
        }
        UI::EndChild();
    }
    UI::End();
}
