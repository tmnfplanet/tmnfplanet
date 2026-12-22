// Ultimate Medals Extended for TMNFPlanet
// Extensible API: other plugins may register medals via:
//   Shared::Set("ume.medal.<id>", "Name|timeMs|r,g,b|sortOrder")
//   Shared::Remove("ume.medal.<id>")

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showHeader = true;
bool g_showAuthorName = true;
bool g_showDeltas = true;
bool g_swapDeltaSign = false;
bool g_useSessionForDelta = false;
bool g_fallbackSessionDelta = true;
bool g_sortByTime = true;

bool g_showAuthor = true;
bool g_showGold = true;
bool g_showSilver = true;
bool g_showBronze = true;
bool g_showPb = true;
bool g_showSessionBest = false;
bool g_showPrevRun = false;
bool g_showAutoGold = false;
bool g_showAutoSilver = false;
bool g_showAutoBronze = false;

const string HUD_ID = "UltimateMedalsExtended";
const string SETTINGS_PATH = "UltimateMedalsExtended/settings.ini";

string g_mapKey = "";
int g_sessionBestMs = 0;
int g_prevRunMs = 0;
int g_prevRaceState = 0;
int g_prevRaceTime = 0;
bool g_finishedThisRun = false;

// Custom per-map medals saved on disk
class MedalRow {
    string name;
    int timeMs;
    vec4 color;
    bool isPbRow;
    bool isEarned;
    int sortOrder;
}

array<MedalRow@> g_customMapMedals;
string g_newMedalName = "Target";
string g_newMedalTimeSec = "25.00";
int g_newMedalColorIdx = 0;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

int ParseTimeInputMs(const string &in raw) {
    string s = TrimCR(raw);
    if (s == "") return 0;
    int colon = s.findFirst(":");
    if (colon >= 0) {
        int mins = int(parseInt(s.substr(0, colon)));
        double secs = parseFloat(s.substr(colon + 1));
        return mins * 60000 + int(secs * 1000.0 + 0.5);
    }
    double secs = parseFloat(s);
    if (secs > 1000.0 && s.findFirst(".") < 0) {
        return int(secs);
    }
    return int(secs * 1000.0 + 0.5);
}

vec4 PresetColor(int idx) {
    if (idx == 0) return vec4(1.00f, 0.42f, 0.80f, 1.0f); // Pink (Champion)
    if (idx == 1) return vec4(0.32f, 0.78f, 1.00f, 1.0f); // Cyan (Warrior)
    if (idx == 2) return vec4(1.00f, 0.58f, 0.18f, 1.0f); // Orange
    if (idx == 3) return vec4(0.70f, 0.48f, 1.00f, 1.0f); // Purple
    return vec4(0.92f, 0.94f, 0.98f, 1.0f);
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "header=" + (g_showHeader ? 1 : 0) + "\n";
    t += "show_author_name=" + (g_showAuthorName ? 1 : 0) + "\n";
    t += "deltas=" + (g_showDeltas ? 1 : 0) + "\n";
    t += "swap_sign=" + (g_swapDeltaSign ? 1 : 0) + "\n";
    t += "session_delta=" + (g_useSessionForDelta ? 1 : 0) + "\n";
    t += "fallback_session=" + (g_fallbackSessionDelta ? 1 : 0) + "\n";
    t += "sort_time=" + (g_sortByTime ? 1 : 0) + "\n";
    t += "author=" + (g_showAuthor ? 1 : 0) + "\n";
    t += "gold=" + (g_showGold ? 1 : 0) + "\n";
    t += "silver=" + (g_showSilver ? 1 : 0) + "\n";
    t += "bronze=" + (g_showBronze ? 1 : 0) + "\n";
    t += "pb=" + (g_showPb ? 1 : 0) + "\n";
    t += "session_best=" + (g_showSessionBest ? 1 : 0) + "\n";
    t += "prev_run=" + (g_showPrevRun ? 1 : 0) + "\n";
    t += "auto_gold=" + (g_showAutoGold ? 1 : 0) + "\n";
    t += "auto_silver=" + (g_showAutoSilver ? 1 : 0) + "\n";
    t += "auto_bronze=" + (g_showAutoBronze ? 1 : 0) + "\n";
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
        else if (k == "header") g_showHeader = b;
        else if (k == "show_author_name") g_showAuthorName = b;
        else if (k == "deltas") g_showDeltas = b;
        else if (k == "swap_sign") g_swapDeltaSign = b;
        else if (k == "session_delta") g_useSessionForDelta = b;
        else if (k == "fallback_session") g_fallbackSessionDelta = b;
        else if (k == "sort_time") g_sortByTime = b;
        else if (k == "author") g_showAuthor = b;
        else if (k == "gold") g_showGold = b;
        else if (k == "silver") g_showSilver = b;
        else if (k == "bronze") g_showBronze = b;
        else if (k == "pb") g_showPb = b;
        else if (k == "session_best") g_showSessionBest = b;
        else if (k == "prev_run") g_showPrevRun = b;
        else if (k == "auto_gold") g_showAutoGold = b;
        else if (k == "auto_silver") g_showAutoSilver = b;
        else if (k == "auto_bronze") g_showAutoBronze = b;
    }
}

string GetCustomMedalsPath(const string &in mapKey) {
    if (mapKey == "") return "";
    return "UltimateMedalsExtended/custom_" + IO::SanitizeFilename(mapKey) + ".txt";
}

void SaveCustomMedals() {
    if (g_mapKey == "") return;
    string path = GetCustomMedalsPath(g_mapKey);
    if (g_customMapMedals.length() == 0) {
        IO::DeleteFile(path);
        return;
    }
    string t = "";
    for (uint i = 0; i < g_customMapMedals.length(); i++) {
        MedalRow@ m = g_customMapMedals[i];
        t += m.name + "|" + m.timeMs + "|" +
             formatFloat(m.color.x, "", 0, 2) + "," +
             formatFloat(m.color.y, "", 0, 2) + "," +
             formatFloat(m.color.z, "", 0, 2) + "\n";
    }
    IO::WriteText(path, t);
}

void LoadCustomMedals(const string &in mapKey) {
    g_customMapMedals.resize(0);
    string path = GetCustomMedalsPath(mapKey);
    if (path == "" || !IO::FileExists(path)) return;
    string content = IO::ReadText(path);
    array<string>@ lines = content.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        if (line == "") continue;
        array<string>@ parts = line.split("|");
        if (parts.length() < 2) continue;
        MedalRow@ m = MedalRow();
        m.name = parts[0];
        m.timeMs = int(parseInt(parts[1]));
        m.color = vec4(1.0f, 0.45f, 0.80f, 1.0f);
        if (parts.length() >= 3) {
            array<string>@ rgb = parts[2].split(",");
            if (rgb.length() >= 3) {
                m.color = vec4(float(parseFloat(rgb[0])), float(parseFloat(rgb[1])), float(parseFloat(rgb[2])), 1.0f);
            }
        }
        m.isPbRow = false;
        m.sortOrder = 5;
        g_customMapMedals.insertLast(m);
    }
}

void Main() {
    LoadSettings();
    print("Ultimate Medals Extended initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Ultimate Medals Extended", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    string mapName = Game::GetMapName();
    if (mapName != "" && mapName != g_mapKey) {
        g_mapKey = mapName;
        g_sessionBestMs = 0;
        g_prevRunMs = 0;
        g_finishedThisRun = false;
        LoadCustomMedals(g_mapKey);
    }

    if (!Game::IsInRace()) {
        g_prevRaceState = 0;
        g_prevRaceTime = 0;
        g_finishedThisRun = false;
        return;
    }

    int raceState = Game::GetRaceState();
    int raceTime = Game::GetRaceTime();

    if (raceState == 0) {
        g_finishedThisRun = false;
    }

    if (!g_finishedThisRun && raceState == 2 && g_prevRaceState == 1) {
        int finTime = (raceTime > 0) ? raceTime : g_prevRaceTime;
        if (finTime > 0) {
            g_prevRunMs = finTime;
            if (g_sessionBestMs <= 0 || finTime < g_sessionBestMs) {
                g_sessionBestMs = finTime;
            }
        }
        g_finishedThisRun = true;
    }

    g_prevRaceState = raceState;
    g_prevRaceTime = raceTime;
}

int RoundTo10Ms(double v) {
    return int((v / 10.0) + 0.5) * 10;
}

void AppendRow(array<MedalRow@> &inout rows, const string &in name, int timeMs, const vec4 &in col, bool isPb, int order) {
    MedalRow@ r = MedalRow();
    r.name = name;
    r.timeMs = timeMs;
    r.color = col;
    r.isPbRow = isPb;
    r.isEarned = false;
    r.sortOrder = order;
    rows.insertLast(r);
}

void SortRowsByTime(array<MedalRow@> &inout rows) {
    for (uint i = 1; i < rows.length(); i++) {
        MedalRow@ key = rows[i];
        int j = int(i) - 1;
        while (j >= 0) {
            MedalRow@ cur = rows[uint(j)];
            bool keyValid = (key.timeMs > 0);
            bool curValid = (cur.timeMs > 0);
            bool move = false;
            if (keyValid && !curValid) move = true;
            else if (keyValid && curValid && key.timeMs < cur.timeMs) move = true;
            else if (keyValid == curValid && key.timeMs == cur.timeMs && key.sortOrder < cur.sortOrder) move = true;
            if (!move) break;
            @rows[uint(j + 1)] = cur;
            j--;
        }
        @rows[uint(j + 1)] = key;
    }
}

void CollectExternalMedals(array<MedalRow@> &inout rows) {
    string keysStr = Shared::ListKeys("ume.medal.");
    if (keysStr == "") return;
    array<string>@ keys = keysStr.split("\n");
    for (uint i = 0; i < keys.length(); i++) {
        string k = TrimCR(keys[i]);
        if (k == "") continue;
        string payload = Shared::Get(k);
        if (payload == "") continue;
        array<string>@ parts = payload.split("|");
        if (parts.length() < 2) continue;
        string name = parts[0];
        int ms = int(parseInt(parts[1]));
        if (ms <= 0) continue;
        vec4 col = vec4(1.0f, 0.55f, 0.85f, 1.0f);
        if (parts.length() >= 3) {
            array<string>@ rgb = parts[2].split(",");
            if (rgb.length() >= 3) {
                col = vec4(float(parseFloat(rgb[0])), float(parseFloat(rgb[1])), float(parseFloat(rgb[2])), 1.0f);
            }
        }
        int order = (parts.length() >= 4) ? int(parseInt(parts[3])) : 5;
        AppendRow(rows, name, ms, col, false, order);
    }
}

void Render() {
    if (!g_enabled) return;

    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    bool preview = (!inRace && editMode);
    int authorMs = preview ? 23450 : Game::GetAuthorTime();
    int goldMs = preview ? 25000 : Game::GetGoldTime();
    int silverMs = preview ? 29000 : Game::GetSilverTime();
    int bronzeMs = preview ? 36000 : Game::GetBronzeTime();
    int pbMs = preview ? 24120 : Game::GetBestTime();
    int sessMs = preview ? 24680 : g_sessionBestMs;
    int prevMs = preview ? 25140 : g_prevRunMs;
    string mapTitle = preview ? "A01-Race" : Text::StripFormatCodes(Game::GetMapName());
    string mapAuthor = preview ? "Nadeo" : Text::StripFormatCodes(Game::GetMapAuthor());

    int refMs = pbMs;
    if (g_useSessionForDelta) {
        refMs = sessMs;
    } else if (refMs <= 0 && g_fallbackSessionDelta) {
        refMs = sessMs;
    }

    array<MedalRow@> rows;
    if (g_showAuthor && authorMs > 0) AppendRow(rows, "Author", authorMs, vec4(0.10f, 0.88f, 0.42f, 1.0f), false, 10);
    if (g_showGold && goldMs > 0) AppendRow(rows, "Gold", goldMs, vec4(0.98f, 0.82f, 0.24f, 1.0f), false, 20);
    if (g_showSilver && silverMs > 0) AppendRow(rows, "Silver", silverMs, vec4(0.78f, 0.83f, 0.88f, 1.0f), false, 30);
    if (g_showBronze && bronzeMs > 0) AppendRow(rows, "Bronze", bronzeMs, vec4(0.84f, 0.52f, 0.26f, 1.0f), false, 40);

    if (authorMs > 0) {
        if (g_showAutoGold) AppendRow(rows, "Auto Gold", RoundTo10Ms(double(authorMs) * 1.06), vec4(0.95f, 0.78f, 0.35f, 1.0f), false, 25);
        if (g_showAutoSilver) AppendRow(rows, "Auto Silver", RoundTo10Ms(double(authorMs) * 1.20), vec4(0.72f, 0.77f, 0.83f, 1.0f), false, 35);
        if (g_showAutoBronze) AppendRow(rows, "Auto Bronze", RoundTo10Ms(double(authorMs) * 1.50), vec4(0.78f, 0.50f, 0.30f, 1.0f), false, 45);
    }

    // Custom per-map medals & external plugin medals
    for (uint i = 0; i < g_customMapMedals.length(); i++) {
        MedalRow@ c = g_customMapMedals[i];
        if (c.timeMs > 0) AppendRow(rows, c.name, c.timeMs, c.color, false, 8);
    }
    CollectExternalMedals(rows);

    if (g_showPb) AppendRow(rows, "Personal Best", pbMs, vec4(0.30f, 0.84f, 1.00f, 1.0f), true, 50);
    if (g_showSessionBest) AppendRow(rows, "Session Best", sessMs, vec4(0.68f, 0.54f, 1.00f, 1.0f), true, 55);
    if (g_showPrevRun) AppendRow(rows, "Previous Run", prevMs, vec4(0.64f, 0.70f, 0.78f, 1.0f), true, 60);

    if (g_sortByTime) {
        SortRowsByTime(rows);
    }

    for (uint i = 0; i < rows.length(); i++) {
        MedalRow@ r = rows[i];
        if (!r.isPbRow && refMs > 0 && r.timeMs > 0 && refMs <= r.timeMs) {
            r.isEarned = true;
        }
    }

    float hudW = g_showDeltas ? 278.0f : 212.0f;
    float rowH = 22.0f;
    bool hasHeaderTitle = g_showHeader && mapTitle != "";
    bool hasHeaderAuthor = hasHeaderTitle && g_showAuthorName && mapAuthor != "";
    float headerH = hasHeaderTitle ? (hasHeaderAuthor ? 42.0f : 26.0f) : 0.0f;
    float colHeaderH = 18.0f;
    float hudH = 16.0f + headerH + colHeaderH + float(rows.length()) * rowH;
    if (hudH < 52.0f) hudH = 52.0f;

    vec2 winSz = Game::GetWindowSize();
    vec2 defaultPos = vec2(winSz.x - hudW - 24.0f, 24.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    UI::DrawCard(pos, vec2(hudW, hudH), 0.78f, 8.0f);

    float y = pos.y + 9.0f;
    if (hasHeaderTitle) {
        string title = mapTitle;
        if (title.length() > 28) title = title.substr(0, 27) + "...";
        UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(y))), title, vec4(0.97f, 0.98f, 1.0f, 1.0f), 15.5f);
        if (hasHeaderAuthor) {
            string authorLine = "by " + mapAuthor;
            if (authorLine.length() > 34) authorLine = authorLine.substr(0, 33) + "...";
            UI::DrawTextEx(vec2(float(int(pos.x + 12.0f)), float(int(y + 18.0f))), authorLine, vec4(0.60f, 0.64f, 0.70f, 1.0f), 13.0f);
            UI::DrawLine(vec2(pos.x + 10.0f, y + 36.0f), vec2(pos.x + hudW - 10.0f, y + 36.0f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);
        } else {
            UI::DrawLine(vec2(pos.x + 10.0f, y + 21.0f), vec2(pos.x + hudW - 10.0f, y + 21.0f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);
        }
        y += headerH;
    }

    float timeRightX = g_showDeltas ? (pos.x + hudW - 78.0f) : (pos.x + hudW - 12.0f);
    float deltaRightX = pos.x + hudW - 12.0f;

    // Subtle TM2020 Ultimate Medals column headers
    vec4 hdrCol = vec4(0.56f, 0.60f, 0.67f, 0.95f);
    UI::DrawTextEx(vec2(float(int(pos.x + 12.0f)), float(int(y))), "Medal", hdrCol, 12.5f);
    vec2 tmHdrSz = UI::MeasureTextEx("Time", 12.5f);
    UI::DrawTextEx(vec2(float(int(timeRightX - tmHdrSz.x)), float(int(y))), "Time", hdrCol, 12.5f);
    if (g_showDeltas) {
        vec2 dlHdrSz = UI::MeasureTextEx("Delta", 12.5f);
        UI::DrawTextEx(vec2(float(int(deltaRightX - dlHdrSz.x)), float(int(y))), "Delta", hdrCol, 12.5f);
    }
    y += colHeaderH;

    for (uint i = 0; i < rows.length(); i++) {
        MedalRow@ r = rows[i];
        float ry = float(int(y + float(i) * rowH));

        if (r.isPbRow) {
            UI::DrawRectFilled(vec2(pos.x + 6.0f, ry - 1.0f), vec2(hudW - 12.0f, rowH - 2.0f), vec4(0.20f, 0.72f, 0.88f, 0.14f), 4.0f);
        }

        // Layered TM2020 medal badge (filled with subtle rim when earned/PB, crisp outline when unearned)
        vec2 dotC = vec2(pos.x + 18.0f, ry + 8.0f);
        if (r.isEarned || r.isPbRow) {
            UI::DrawCircleFilled(dotC, 4.8f, r.color);
            UI::DrawCircle(dotC, 4.8f, vec4(1.0f, 1.0f, 1.0f, 0.35f), 1.0f);
        } else {
            UI::DrawCircle(dotC, 4.5f, r.color, 1.5f);
        }

        vec4 nameCol = r.isPbRow ? vec4(0.32f, 0.86f, 0.98f, 1.0f) : (r.isEarned ? vec4(0.95f, 0.97f, 1.0f, 1.0f) : vec4(0.72f, 0.76f, 0.82f, 1.0f));
        if (r.isPbRow) {
            UI::DrawTextBold(vec2(float(int(pos.x + 29.0f)), ry), r.name, nameCol, 14.5f);
        } else {
            UI::DrawTextEx(vec2(float(int(pos.x + 29.0f)), ry), r.name, nameCol, 14.5f);
        }

        string timeStr = (r.timeMs > 0) ? Text::FormatTimeMs(r.timeMs) : "--:--.--";
        vec2 tSz = UI::MeasureTextEx(timeStr, 14.5f);
        UI::DrawTextEx(vec2(float(int(timeRightX - tSz.x)), ry), timeStr, vec4(0.93f, 0.96f, 0.99f, 1.0f), 14.5f);

        if (g_showDeltas && !r.isPbRow && refMs > 0 && r.timeMs > 0) {
            int diff = refMs - r.timeMs; // negative = faster than medal
            int displayDiff = g_swapDeltaSign ? -diff : diff;
            string sign = displayDiff > 0 ? "+" : (displayDiff < 0 ? "-" : "");
            int absD = displayDiff < 0 ? -displayDiff : displayDiff;
            string dStr = sign + Text::FormatTimeMs(absD);
            // TM2020 Ultimate Medals: cool blue ahead, coral-red behind
            vec4 dCol = (diff <= 0) ? vec4(0.32f, 0.62f, 1.00f, 1.0f) : vec4(0.92f, 0.34f, 0.34f, 1.0f);
            vec2 dSz = UI::MeasureTextEx(dStr, 14.0f);
            UI::DrawTextEx(vec2(float(int(deltaRightX - dSz.x)), ry), dStr, dCol, 14.0f);
        }
    }
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(410, 480));
    if (UI::Begin("Ultimate Medals Extended Settings", g_showSettings)) {
        bool changed = false;
        bool v;

        v = UI::Checkbox("Enable Ultimate Medals Extended", g_enabled); if (v != g_enabled) { g_enabled = v; changed = true; }
        v = UI::Checkbox("Only show in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }
        v = UI::Checkbox("Show map name header", g_showHeader); if (v != g_showHeader) { g_showHeader = v; changed = true; }
        v = UI::Checkbox("Show 'by Author' under map name", g_showAuthorName); if (v != g_showAuthorName) { g_showAuthorName = v; changed = true; }
        v = UI::Checkbox("Show delta times", g_showDeltas); if (v != g_showDeltas) { g_showDeltas = v; changed = true; }
        v = UI::Checkbox("Swap delta +/- signs", g_swapDeltaSign); if (v != g_swapDeltaSign) { g_swapDeltaSign = v; changed = true; }
        v = UI::Checkbox("Use Session Best for deltas", g_useSessionForDelta); if (v != g_useSessionForDelta) { g_useSessionForDelta = v; changed = true; }
        v = UI::Checkbox("Fallback to Session Best if no PB", g_fallbackSessionDelta); if (v != g_fallbackSessionDelta) { g_fallbackSessionDelta = v; changed = true; }
        v = UI::Checkbox("Sort medals by time", g_sortByTime); if (v != g_sortByTime) { g_sortByTime = v; changed = true; }

        if (UI::CollapsingHeader("Visible Medals")) {
            v = UI::Checkbox("Author Medal", g_showAuthor); if (v != g_showAuthor) { g_showAuthor = v; changed = true; }
            v = UI::Checkbox("Gold Medal", g_showGold); if (v != g_showGold) { g_showGold = v; changed = true; }
            v = UI::Checkbox("Silver Medal", g_showSilver); if (v != g_showSilver) { g_showSilver = v; changed = true; }
            v = UI::Checkbox("Bronze Medal", g_showBronze); if (v != g_showBronze) { g_showBronze = v; changed = true; }
            v = UI::Checkbox("Personal Best", g_showPb); if (v != g_showPb) { g_showPb = v; changed = true; }
            v = UI::Checkbox("Session Best", g_showSessionBest); if (v != g_showSessionBest) { g_showSessionBest = v; changed = true; }
            v = UI::Checkbox("Previous Run", g_showPrevRun); if (v != g_showPrevRun) { g_showPrevRun = v; changed = true; }
            v = UI::Checkbox("Auto Gold (Author x1.06)", g_showAutoGold); if (v != g_showAutoGold) { g_showAutoGold = v; changed = true; }
            v = UI::Checkbox("Auto Silver (Author x1.20)", g_showAutoSilver); if (v != g_showAutoSilver) { g_showAutoSilver = v; changed = true; }
            v = UI::Checkbox("Auto Bronze (Author x1.50)", g_showAutoBronze); if (v != g_showAutoBronze) { g_showAutoBronze = v; changed = true; }
        }

        if (UI::CollapsingHeader("Custom Medals (Current Map)")) {
            if (g_mapKey == "") {
                UI::TextColored(vec4(0.65f, 0.72f, 0.82f, 1.0f), "Load a map to add custom medals (e.g. Champion, WR, Target).");
            } else {
                UI::SetNextItemWidth(160.0f);
                g_newMedalName = UI::InputText("Medal Name", g_newMedalName);
                UI::SetNextItemWidth(160.0f);
                g_newMedalTimeSec = UI::InputText("Target Time (e.g. 23.10 or 1:05.20)", g_newMedalTimeSec);
                UI::SetNextItemWidth(160.0f);
                g_newMedalColorIdx = UI::Combo("Color", g_newMedalColorIdx, "Pink (Champion)|Cyan (Warrior)|Orange|Purple|White");
                if (UI::Button("Add Custom Medal")) {
                    int ms = ParseTimeInputMs(g_newMedalTimeSec);
                    if (g_newMedalName != "" && ms > 0) {
                        MedalRow@ m = MedalRow();
                        m.name = g_newMedalName;
                        m.timeMs = ms;
                        m.color = PresetColor(g_newMedalColorIdx);
                        m.isPbRow = false;
                        m.sortOrder = 8;
                        g_customMapMedals.insertLast(m);
                        SaveCustomMedals();
                    }
                }
                UI::Separator();
                for (uint i = 0; i < g_customMapMedals.length(); i++) {
                    MedalRow@ m = g_customMapMedals[i];
                    UI::Text(m.name + "  (" + Text::FormatTimeMs(m.timeMs) + ")");
                    UI::SameLine();
                    if (UI::Button("Remove##" + i)) {
                        g_customMapMedals.removeAt(i);
                        SaveCustomMedals();
                        break;
                    }
                }
            }
        }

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
