bool g_showHud = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showLabel = true;

const string HUD_ID = "CheckpointCounter";
const string SETTINGS_PATH = "CheckpointCounter/settings.ini";
const float HUD_W = 132.0f;
const float HUD_H = 38.0f;
vec2 g_lastPos = vec2(0.0f, 0.0f);

string g_mapKey = "";
int g_cachedTotalCp = 0;

void SaveSettings() {
    string t = "";
    t += "show_hud=" + (g_showHud ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "show_label=" + (g_showLabel ? 1 : 0) + "\n";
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
        if (k == "show_hud") g_showHud = b;
        else if (k == "only_race") g_showOnlyInRace = b;
        else if (k == "show_label") g_showLabel = b;
    }
}

void Main() {
    LoadSettings();
    print("Checkpoint Counter plugin initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Checkpoint Counter Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Render() {
    if (!g_showHud) return;

    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();

    string mapName = Game::GetMapName();
    if (mapName == "") {
        g_mapKey = "";
        g_cachedTotalCp = 0;
    } else if (mapName != g_mapKey) {
        g_mapKey = mapName;
        g_cachedTotalCp = 0;
    }

    if (g_showOnlyInRace && !inRace && !editMode) return;

    vec2 winSz = Game::GetWindowSize();
    vec2 defaultPos = vec2(winSz.x * 0.5f - HUD_W * 0.5f, winSz.y - HUD_H - 36.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(HUD_W, HUD_H));
    g_lastPos = pos;

    int curCp = 3;
    int totalCp = 8;
    bool finished = false;

    if (inRace) {
        int rawCp = Game::GetCurrentCheckpoint();
        int cpPerLap = Game::GetCheckpointCount();
        int lapCount = Game::GetLapCount();
        int effectiveLaps = (lapCount > 0) ? lapCount : 1;
        int raceState = Game::GetRaceState();

        int computedTotal = (cpPerLap >= 0) ? ((cpPerLap + 1) * effectiveLaps - 1) : 0;
        if (computedTotal < 0) computedTotal = 0;

        if (computedTotal > 0) {
            g_cachedTotalCp = computedTotal;
            totalCp = computedTotal;
        } else if (raceState == 2 && g_cachedTotalCp > 0) {
            // Preserve map checkpoint total during post-finish animations/replay when the race buffer clears
            totalCp = g_cachedTotalCp;
        } else {
            totalCp = 0;
        }

        curCp = rawCp;
        if (curCp < 0) curCp = 0;
        if (curCp > totalCp) {
            curCp = totalCp;
        }
        finished = (raceState == 2);
    }

    string valText = curCp + " / " + totalCp;
    vec4 textCol = finished ? vec4(0.22f, 0.92f, 0.52f, 1.0f) : vec4(0.98f, 0.99f, 1.00f, 1.0f);
    vec4 accentCol = finished ? vec4(0.18f, 0.86f, 0.48f, 0.95f) : vec4(0.0f, 0.0f, 0.0f, 0.0f);

    UI::DrawCard(pos, vec2(HUD_W, HUD_H), 0.76f, 8.0f, accentCol);

    // Subtle bottom checkpoint progress track
    float prog = (totalCp > 0) ? (float(curCp) / float(totalCp)) : 0.0f;
    if (prog < 0.0f) prog = 0.0f;
    if (prog > 1.0f) prog = 1.0f;
    float barW = HUD_W - 20.0f;
    float barX = pos.x + 10.0f;
    float barY = pos.y + HUD_H - 5.0f;
    UI::DrawRectFilled(vec2(barX, barY), vec2(barW, 2.5f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.5f);
    if (prog > 0.005f) {
        vec4 barCol = finished ? vec4(0.18f, 0.88f, 0.48f, 0.95f) : vec4(0.26f, 0.62f, 1.00f, 0.95f);
        UI::DrawRectFilled(vec2(barX, barY), vec2(barW * prog, 2.5f), barCol, 1.5f);
    }

    if (g_showLabel) {
        string lbl = "CP";
        vec2 lblSz = UI::MeasureTextBold(lbl, 12.5f);
        vec2 valSz = UI::MeasureTextBold(valText, 19.0f);
        float gap = 8.0f;
        float totalW = lblSz.x + gap + valSz.x;
        float startX = float(int(pos.x + (HUD_W - totalW) * 0.5f));
        float valY = float(int(pos.y + (HUD_H - 4.0f - valSz.y) * 0.5f));
        float lblY = float(int(valY + (valSz.y - lblSz.y) * 0.55f));
        UI::DrawTextBold(vec2(startX, lblY), lbl, vec4(0.60f, 0.65f, 0.74f, 0.95f), 12.5f);
        UI::DrawTextShadow(vec2(float(int(startX + lblSz.x + gap)), valY), valText, textCol, 19.0f, true);
    } else {
        vec2 valSz = UI::MeasureTextBold(valText, 20.0f);
        float textX = float(int(pos.x + (HUD_W - valSz.x) * 0.5f));
        float textY = float(int(pos.y + (HUD_H - 4.0f - valSz.y) * 0.5f));
        UI::DrawTextShadow(vec2(textX, textY), valText, textCol, 20.0f, true);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(340, 230));
    if (UI::Begin("Checkpoint Counter Settings", g_showSettings)) {
        bool changed = false;
        bool v;
        v = UI::Checkbox("Show HUD", g_showHud); if (v != g_showHud) { g_showHud = v; changed = true; }
        v = UI::Checkbox("Only show in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }
        v = UI::Checkbox("Show 'CP' label", g_showLabel); if (v != g_showLabel) { g_showLabel = v; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        vec2 winSz = Game::GetWindowSize();
        float maxX = winSz.x > HUD_W ? (winSz.x - HUD_W) : 1600.0f;
        float maxY = winSz.y > HUD_H ? (winSz.y - HUD_H) : 900.0f;

        float newX = UI::SliderFloat("Position X", g_lastPos.x, 0.0f, maxX);
        float newY = UI::SliderFloat("Position Y", g_lastPos.y, 0.0f, maxY);
        if (newX != g_lastPos.x || newY != g_lastPos.y) {
            g_lastPos = vec2(newX, newY);
            UI::SetHudPos(HUD_ID, g_lastPos);
        }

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
