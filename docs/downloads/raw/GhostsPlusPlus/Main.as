// Ghosts++ for TMNFPlanet
// TM2020-style Ghost Scrubber, Playback Controls, Camera Switcher & Replay Manager

bool g_windowOpen = false;
bool g_showHud = false;
bool g_showOnlyInRace = true;
bool g_enableScrubber = true;
bool g_enableHotkeys = true;
int g_pinnedGhostIdx = -1;
string g_pinnedGhostKey = "ume.medal.ghostpp_target";
string g_replayFilter = "";

const string HUD_ID = "GhostsPlusPlus";
const string HUD_SCRUBBER_ID = "GhostsPlusPlus_Scrubber";
const string SETTINGS_PATH = "GhostsPlusPlus/settings.ini";

array<string> g_replayFiles;

// Speed presets matching Ghosts++
array<float> g_speedPresets = { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 4.0f };
array<float> g_barSpeedPresets = { 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };

// Hotkey edge-detection state
bool g_prevSpace = false;
bool g_prevLeft = false;
bool g_prevRight = false;
bool g_prevUp = false;
bool g_prevDown = false;
bool g_prevComma = false;
bool g_prevPeriod = false;
bool g_prevR = false;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string ToLowerAscii(const string &in s) {
    string outStr = "";
    for (uint i = 0; i < s.length(); i++) {
        uint8 c = s[i];
        if (c >= 65 && c <= 90) c += 32;
        outStr.resize(outStr.length() + 1);
        outStr[outStr.length() - 1] = c;
    }
    return outStr;
}

string FormatSpeed(float spd) {
    int hundredths = int(spd * 100.0f + 0.5f);
    if (hundredths % 100 == 0) return "" + (hundredths / 100) + "x";
    if (hundredths % 10 == 0) return "" + (hundredths / 100) + "." + ((hundredths / 10) % 10) + "x";
    int frac = hundredths % 100;
    return "" + (hundredths / 100) + "." + (frac < 10 ? "0" : "") + frac + "x";
}

void RefreshReplays() {
    g_replayFiles.resize(0);
    string listing = IO::ListFiles("replays");
    if (listing == "") return;
    array<string>@ lines = listing.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string f = TrimCR(lines[i]);
        if (f != "") g_replayFiles.insertLast(f);
    }
}

void PinGhostToUme(int idx) {
    int count = Game::GetGhostCount();
    if (idx < 0 || idx >= count) {
        Shared::Remove(g_pinnedGhostKey);
        g_pinnedGhostIdx = -1;
        return;
    }
    string nick = Text::StripFormatCodes(Game::GetGhostName(idx));
    if (nick == "") nick = Game::GetGhostLogin(idx);
    if (nick == "") nick = "Ghost #" + (idx + 1);
    int ms = Game::GetGhostTime(idx);
    if (ms > 0) {
        string label = "Ghost: " + nick;
        if (label.length() > 16) label = label.substr(0, 15) + "..";
        Shared::Set(g_pinnedGhostKey, label + "|" + ms + "|0.65,0.52,1.00|15");
        g_pinnedGhostIdx = idx;
    }
}

void SaveSettings() {
    string t = "";
    t += "show_hud=" + (g_showHud ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "enable_scrubber=" + (g_enableScrubber ? 1 : 0) + "\n";
    t += "enable_hotkeys=" + (g_enableHotkeys ? 1 : 0) + "\n";
    t += "scrub_loop=" + (Game::IsGhostScrubLoop() ? 1 : 0) + "\n";
    t += "scrub_sync=" + (Game::IsGhostScrubSyncAll() ? 1 : 0) + "\n";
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
        if (k == "show_hud") g_showHud = b;
        else if (k == "only_race") g_showOnlyInRace = b;
        else if (k == "enable_scrubber") g_enableScrubber = b;
        else if (k == "enable_hotkeys") g_enableHotkeys = b;
        else if (k == "scrub_loop") Game::SetGhostScrubLoop(b);
        else if (k == "scrub_sync") Game::SetGhostScrubSyncAll(b);
    }
}

void CycleSpectatedGhost(int dir) {
    int count = Game::GetGhostCount();
    if (count <= 0) return;

    array<int> valid;
    for (int i = 0; i < count; i++) {
        if (!Game::GetGhostIsCurrent(i)) {
            valid.insertLast(i);
        }
    }
    if (valid.length() == 0) return;

    int cur = Game::GetSpectatingGhostIndex();
    int pos = -1;
    for (uint i = 0; i < valid.length(); i++) {
        if (valid[i] == cur) {
            pos = int(i);
            break;
        }
    }
    int nextPos = 0;
    if (pos < 0) {
        nextPos = 0;
    } else {
        nextPos = (pos + dir + int(valid.length())) % int(valid.length());
    }
    Game::SpectateGhost(valid[nextPos]);
}

void StepSpeedPreset(int dir) {
    float cur = Game::GetGhostScrubSpeed();
    int bestIdx = 4; // 1.0x
    float bestDiff = 999.0f;
    for (uint i = 0; i < g_speedPresets.length(); i++) {
        float d = g_speedPresets[i] - cur;
        if (d < 0.0f) d = -d;
        if (d < bestDiff) {
            bestDiff = d;
            bestIdx = int(i);
        }
    }
    int nextIdx = bestIdx + dir;
    if (nextIdx < 0) nextIdx = 0;
    if (nextIdx >= int(g_speedPresets.length())) nextIdx = int(g_speedPresets.length()) - 1;
    Game::SetGhostScrubSpeed(g_speedPresets[nextIdx]);
}

void Main() {
    LoadSettings();
    RefreshReplays();
    print("Ghosts++ plugin initialized.");
}

void OnDisabled() {
    Shared::Remove("ghostpp.scrubber_active");
}

void OnDestroyed() {
    Shared::Remove(g_pinnedGhostKey);
    Shared::Remove("ghostpp.scrubber_active");
}

void Update(float dt) {
    bool spectating = Game::IsSpectatingGhost();
    Shared::Set("ghostpp.scrubber_active", (g_enableScrubber && spectating) ? "1" : "0");

    if (!spectating || !g_enableHotkeys || UI::IsOverlayShown() || Game::IsInDialogs()) {
        g_prevSpace = Input::IsKeyDown(0x20);
        g_prevLeft = Input::IsKeyDown(0x25);
        g_prevRight = Input::IsKeyDown(0x27);
        g_prevUp = Input::IsKeyDown(0x26);
        g_prevDown = Input::IsKeyDown(0x28);
        g_prevComma = Input::IsKeyDown(0xBC);
        g_prevPeriod = Input::IsKeyDown(0xBE);
        g_prevR = Input::IsKeyDown(0x52);
        return;
    }

    bool spaceDown = Input::IsKeyDown(0x20);
    bool leftDown = Input::IsKeyDown(0x25);
    bool rightDown = Input::IsKeyDown(0x27);
    bool upDown = Input::IsKeyDown(0x26);
    bool downDown = Input::IsKeyDown(0x28);
    bool commaDown = Input::IsKeyDown(0xBC);
    bool periodDown = Input::IsKeyDown(0xBE);
    bool rDown = Input::IsKeyDown(0x52);
    bool shiftHeld = Input::IsKeyDown(0x10);
    bool ctrlHeld = Input::IsKeyDown(0x11);

    if (spaceDown && !g_prevSpace) {
        Game::SetGhostScrubPaused(!Game::IsGhostScrubPaused());
    }
    if (leftDown && !g_prevLeft) {
        int step = ctrlHeld ? -5000 : (shiftHeld ? -100 : -1000);
        Game::StepGhostScrubMs(step);
    }
    if (rightDown && !g_prevRight) {
        int step = ctrlHeld ? 5000 : (shiftHeld ? 100 : 1000);
        Game::StepGhostScrubMs(step);
    }
    if (commaDown && !g_prevComma) {
        Game::SetGhostScrubPaused(true);
        Game::StepGhostScrubMs(-50);
    }
    if (periodDown && !g_prevPeriod) {
        Game::SetGhostScrubPaused(true);
        Game::StepGhostScrubMs(50);
    }
    if (upDown && !g_prevUp) {
        StepSpeedPreset(1);
    }
    if (downDown && !g_prevDown) {
        StepSpeedPreset(-1);
    }
    if (rDown && !g_prevR) {
        Game::SetGhostScrubTimeMs(0);
    }

    g_prevSpace = spaceDown;
    g_prevLeft = leftDown;
    g_prevRight = rightDown;
    g_prevUp = upDown;
    g_prevDown = downDown;
    g_prevComma = commaDown;
    g_prevPeriod = periodDown;
    g_prevR = rDown;
}

void RenderMenu() {
    if (UI::MenuItem("Ghosts++", "", g_windowOpen)) {
        g_windowOpen = !g_windowOpen;
        if (g_windowOpen) {
            RefreshReplays();
        }
    }
}

void RenderScrubberHud(bool editMode) {
    bool spectating = Game::IsSpectatingGhost();
    if (!g_enableScrubber && !editMode) return;
    if (!spectating && !editMode) return;

    bool preview = (!spectating && editMode);
    vec2 win = Game::GetWindowSize();
    float barW = 640.0f;
    float barH = 98.0f;
    vec2 defaultPos = vec2(float(int((win.x - barW) * 0.5f)), float(int(win.y - barH - 22.0f)));
    vec2 pos = UI::HudWidget(HUD_SCRUBBER_ID, defaultPos, vec2(barW, barH));

    if (!editMode) {
        UI::HudCaptureMouseRect(pos, vec2(barW, barH));
    }

    // Main panel background & subtle TM2020 accent
    UI::DrawCard(pos, vec2(barW, barH), 0.86f, 9.0f, vec4(0.92f, 0.14f, 0.46f, 0.90f));

    string ghostName = preview ? "Author Ghost (Preview)" : Text::StripFormatCodes(Game::GetSpectatingGhostName());
    if (ghostName == "") ghostName = "Ghost";
    if (ghostName.length() > 22) ghostName = ghostName.substr(0, 21) + "..";

    int curMs = preview ? 12450 : Game::GetSpectatingGhostTimeMs();
    int durMs = preview ? 24120 : Game::GetSpectatingGhostDurationMs();
    if (durMs < 1) durMs = 1;
    bool paused = preview ? false : Game::IsGhostScrubPaused();
    float speed = preview ? 1.0f : Game::GetGhostScrubSpeed();
    bool loopOn = preview ? true : Game::IsGhostScrubLoop();
    bool syncOn = preview ? true : Game::IsGhostScrubSyncAll();
    int camIdx = preview ? 0 : Game::GetGhostCameraIndex();
    int camCount = preview ? 4 : Game::GetGhostCameraCount();

    // Count spectatable ghosts for < / > buttons
    int spectatableCount = 0;
    if (!preview) {
        int gc = Game::GetGhostCount();
        for (int i = 0; i < gc; i++) {
            if (!Game::GetGhostIsCurrent(i)) spectatableCount++;
        }
    }

    // --- Row 1: Ghost switcher, Camera buttons, Sync, Loop, Exit ---
    float r1Y = float(int(pos.y + 8.0f));
    float x = float(int(pos.x + 12.0f));
    vec4 neutralBg = vec4(0.14f, 0.16f, 0.22f, 0.88f);
    vec4 neutralBd = vec4(1.00f, 1.00f, 1.00f, 0.16f);
    vec4 activeBg = vec4(0.92f, 0.14f, 0.46f, 0.92f);
    vec4 activeBd = vec4(1.00f, 0.46f, 0.70f, 0.65f);
    vec4 greenBg = vec4(0.14f, 0.58f, 0.34f, 0.92f);
    vec4 greenBd = vec4(0.32f, 0.90f, 0.56f, 0.60f);

    if (UI::HudButtonColored("gpp_prev_g", vec2(x, r1Y), vec2(20.0f, 20.0f), "<", neutralBg, neutralBd, !preview && spectatableCount > 1)) {
        CycleSpectatedGhost(-1);
    }
    x += 23.0f;
    if (UI::HudButtonColored("gpp_next_g", vec2(x, r1Y), vec2(20.0f, 20.0f), ">", neutralBg, neutralBd, !preview && spectatableCount > 1)) {
        CycleSpectatedGhost(1);
    }
    x += 27.0f;

    string title = ghostName + (paused ? "  [PAUSED]" : "");
    vec4 titleCol = paused ? vec4(0.98f, 0.78f, 0.28f, 1.0f) : vec4(0.96f, 0.98f, 1.0f, 1.0f);
    UI::DrawTextBold(vec2(x, float(int(r1Y + 2.0f))), title, titleCol, 14.5f);

    // Right side of Row 1 (right-to-left)
    float rx = float(int(pos.x + barW - 12.0f));

    // Exit button
    rx -= 44.0f;
    if (UI::HudButtonColored("gpp_exit", vec2(rx, r1Y), vec2(44.0f, 20.0f), "Exit",
            vec4(0.70f, 0.20f, 0.24f, 0.90f), vec4(1.00f, 0.45f, 0.48f, 0.55f), true)) {
        if (!preview) Game::StopSpectatingGhost(true);
    }

    // Loop toggle
    rx -= 46.0f;
    if (UI::HudButtonColored("gpp_loop", vec2(rx, r1Y), vec2(42.0f, 20.0f), "Loop", loopOn ? greenBg : neutralBg, loopOn ? greenBd : neutralBd, !preview)) {
        Game::SetGhostScrubLoop(!loopOn);
        SaveSettings();
    }

    // Sync All toggle
    rx -= 46.0f;
    if (UI::HudButtonColored("gpp_sync", vec2(rx, r1Y), vec2(42.0f, 20.0f), "Sync", syncOn ? activeBg : neutralBg, syncOn ? activeBd : neutralBd, !preview)) {
        Game::SetGhostScrubSyncAll(!syncOn);
        SaveSettings();
    }

    // Camera buttons (C1, C2, C3, and C4/Free if present)
    int showCams = camCount > 4 ? 4 : camCount;
    if (showCams < 0) showCams = 0;
    rx -= 6.0f;
    for (int ci = showCams - 1; ci >= 0; ci--) {
        rx -= 28.0f;
        bool isCur = (camIdx == ci);
        string camLbl = (ci == 3) ? "C7" : ("C" + (ci + 1));
        if (UI::HudButtonColored("gpp_cam_" + ci, vec2(rx, r1Y), vec2(25.0f, 20.0f), camLbl, isCur ? activeBg : neutralBg, isCur ? activeBd : neutralBd, !preview)) {
            Game::SetGhostCameraIndex(ci);
        }
    }

    // --- Row 2: Timeline Scrubber ---
    float r2Y = float(int(pos.y + 38.0f));
    string curStr = Text::FormatTimeMs(curMs);
    string durStr = Text::FormatTimeMs(durMs);
    vec2 curSz = UI::MeasureText(curStr);
    vec2 durSz = UI::MeasureText(durStr);

    UI::DrawText(vec2(float(int(pos.x + 10.0f)), r2Y), curStr, vec4(0.86f, 0.92f, 1.0f, 1.0f));
    UI::DrawText(vec2(float(int(pos.x + barW - 10.0f - durSz.x)), r2Y), durStr, vec4(0.68f, 0.74f, 0.86f, 1.0f));

    float trackX = float(int(pos.x + 18.0f + (curSz.x > 50.0f ? curSz.x : 50.0f)));
    float trackRight = float(int(pos.x + barW - 18.0f - (durSz.x > 50.0f ? durSz.x : 50.0f)));
    float trackW = trackRight - trackX;
    if (trackW < 80.0f) trackW = 80.0f;

    float scrubVal = float(curMs);
    if (UI::HudScrubber("ghostpp_timeline", vec2(trackX, float(int(r2Y + 3.0f))), vec2(trackW, 10.0f), scrubVal, 0.0f, float(durMs))) {
        if (!preview) {
            Game::SetGhostScrubTimeMs(int(scrubVal + 0.5f));
        }
    }

    // --- Row 3: Transport Controls & Speed Presets ---
    float r3Y = float(int(pos.y + 66.0f));
    float tx = float(int(pos.x + 10.0f));
    float bh = 22.0f;

    if (UI::HudButtonColored("gpp_start", vec2(tx, r3Y), vec2(26.0f, bh), "|<", neutralBg, neutralBd, !preview)) {
        Game::SetGhostScrubTimeMs(0);
    }
    tx += 30.0f;
    if (UI::HudButtonColored("gpp_m5", vec2(tx, r3Y), vec2(34.0f, bh), "-5s", neutralBg, neutralBd, !preview)) {
        Game::StepGhostScrubMs(-5000);
    }
    tx += 38.0f;
    if (UI::HudButtonColored("gpp_m05", vec2(tx, r3Y), vec2(38.0f, bh), "-0.5", neutralBg, neutralBd, !preview)) {
        Game::StepGhostScrubMs(-500);
    }
    tx += 42.0f;
    if (UI::HudButtonColored("gpp_m01", vec2(tx, r3Y), vec2(34.0f, bh), "-.1", neutralBg, neutralBd, !preview)) {
        Game::SetGhostScrubPaused(true);
        Game::StepGhostScrubMs(-100);
    }
    tx += 38.0f;

    string playLbl = paused ? "Play" : "Pause";
    vec4 playBg = paused ? greenBg : activeBg;
    vec4 playBd = paused ? greenBd : activeBd;
    if (UI::HudButtonColored("gpp_play", vec2(tx, r3Y), vec2(56.0f, bh), playLbl, playBg, playBd, !preview)) {
        Game::SetGhostScrubPaused(!paused);
    }
    tx += 60.0f;

    if (UI::HudButtonColored("gpp_p01", vec2(tx, r3Y), vec2(34.0f, bh), "+.1", neutralBg, neutralBd, !preview)) {
        Game::SetGhostScrubPaused(true);
        Game::StepGhostScrubMs(100);
    }
    tx += 38.0f;
    if (UI::HudButtonColored("gpp_p05", vec2(tx, r3Y), vec2(38.0f, bh), "+0.5", neutralBg, neutralBd, !preview)) {
        Game::StepGhostScrubMs(500);
    }
    tx += 42.0f;
    if (UI::HudButtonColored("gpp_p5", vec2(tx, r3Y), vec2(34.0f, bh), "+5s", neutralBg, neutralBd, !preview)) {
        Game::StepGhostScrubMs(5000);
    }

    // Speed preset buttons on the right
    float sx = float(int(pos.x + barW - 10.0f));
    for (int si = int(g_barSpeedPresets.length()) - 1; si >= 0; si--) {
        float sp = g_barSpeedPresets[si];
        string spLbl = FormatSpeed(sp);
        float bw = (spLbl.length() >= 5) ? 40.0f : (spLbl.length() >= 4 ? 36.0f : 30.0f);
        sx -= bw;
        float diff = speed - sp;
        if (diff < 0.0f) diff = -diff;
        bool isCur = (diff < 0.02f);
        if (UI::HudButtonColored("gpp_spd_" + si, vec2(sx, r3Y), vec2(bw, bh), spLbl, isCur ? activeBg : neutralBg, isCur ? activeBd : neutralBd, !preview)) {
            Game::SetGhostScrubSpeed(sp);
        }
        sx -= 4.0f;
    }
}

void Render() {
    bool editMode = UI::IsHudEditMode();
    RenderScrubberHud(editMode);

    if (!g_showHud && !editMode) return;
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    int count = inRace ? Game::GetGhostCount() : 0;
    bool preview = (!inRace && editMode);
    int rows = preview ? 2 : (count > 5 ? 5 : count);
    if (!preview && rows == 0) rows = 1;

    float hudW = 240.0f;
    float hudH = 34.0f + float(rows) * 19.0f;
    vec2 defaultPos = vec2(24.0f, 240.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    UI::DrawCard(pos, vec2(hudW, hudH), 0.78f, 8.0f);

    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 8.0f))), "Ghosts++", vec4(0.95f, 0.97f, 1.0f, 1.0f), 14.0f);
    string visLbl = Game::IsBestGhostVisible() ? "PB: ON" : "PB: OFF";
    vec2 vSz = UI::MeasureTextBold(visLbl, 12.5f);
    UI::DrawTextBold(vec2(float(int(pos.x + hudW - 12.0f - vSz.x)), float(int(pos.y + 9.0f))),
        visLbl, Game::IsBestGhostVisible() ? vec4(0.22f, 0.90f, 0.52f, 1.0f) : vec4(0.56f, 0.61f, 0.69f, 1.0f), 12.5f);
    UI::DrawLine(vec2(pos.x + 10.0f, pos.y + 26.0f), vec2(pos.x + hudW - 10.0f, pos.y + 26.0f), vec4(1.0f, 1.0f, 1.0f, 0.10f), 1.0f);

    float y = pos.y + 28.0f;
    if (preview) {
        UI::DrawText(vec2(float(int(pos.x + 10.0f)), float(int(y))), "PB Ghost", vec4(0.92f, 0.96f, 1.0f, 1.0f));
        UI::DrawText(vec2(float(int(pos.x + hudW - 60.0f)), float(int(y))), "0:24.12", vec4(0.32f, 0.84f, 1.0f, 1.0f));
        UI::DrawText(vec2(float(int(pos.x + 10.0f)), float(int(y + 19.0f))), "Author Ghost", vec4(0.82f, 0.88f, 0.96f, 1.0f));
        UI::DrawText(vec2(float(int(pos.x + hudW - 60.0f)), float(int(y + 19.0f))), "0:23.45", vec4(0.10f, 0.88f, 0.42f, 1.0f));
    } else if (count == 0) {
        UI::DrawText(vec2(float(int(pos.x + 10.0f)), float(int(y))), "No ghosts loaded", vec4(0.60f, 0.66f, 0.74f, 1.0f));
    } else {
        for (int i = 0; i < rows; i++) {
            string nick = Text::StripFormatCodes(Game::GetGhostName(i));
            if (nick == "") nick = Game::GetGhostLogin(i);
            if (nick == "") nick = "Ghost #" + (i + 1);
            if (nick.length() > 18) nick = nick.substr(0, 17) + "..";
            int tMs = Game::GetGhostTime(i);
            string tStr = (tMs > 0) ? Text::FormatTimeMs(tMs) : "--";
            float ry = float(int(y + float(i) * 19.0f));
            vec4 col = Game::GetGhostIsBest(i) ? vec4(0.32f, 0.86f, 1.0f, 1.0f) : vec4(0.88f, 0.92f, 0.96f, 1.0f);
            UI::DrawText(vec2(float(int(pos.x + 10.0f)), ry), nick, col);
            vec2 tSz = UI::MeasureText(tStr);
            UI::DrawText(vec2(float(int(pos.x + hudW - 10.0f - tSz.x)), ry), tStr, col);
        }
    }
}

void RenderInterface() {
    if (!g_windowOpen) return;

    UI::SetNextWindowSize(vec2(600, 520));
    if (UI::Begin("Ghosts++", g_windowOpen)) {
        bool changed = false;
        bool v;
        v = UI::Checkbox("Show Ghost Scrubber while spectating", g_enableScrubber); if (v != g_enableScrubber) { g_enableScrubber = v; changed = true; }
        UI::SameLine();
        v = UI::Checkbox("Scrubber hotkeys (Space / Arrows / , . / R)", g_enableHotkeys); if (v != g_enableHotkeys) { g_enableHotkeys = v; changed = true; }

        v = UI::Checkbox("Show Compact Ghost List HUD", g_showHud); if (v != g_showHud) { g_showHud = v; changed = true; }
        UI::SameLine();
        v = UI::Checkbox("Only show HUD in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }

        bool loopOn = Game::IsGhostScrubLoop();
        v = UI::Checkbox("Loop ghost playback", loopOn); if (v != loopOn) { Game::SetGhostScrubLoop(v); changed = true; }
        UI::SameLine();
        bool syncOn = Game::IsGhostScrubSyncAll();
        v = UI::Checkbox("Sync all ghosts to scrubber", syncOn); if (v != syncOn) { Game::SetGhostScrubSyncAll(v); changed = true; }
        if (changed) SaveSettings();

        bool bestVis = Game::IsBestGhostVisible();
        bool newVis = UI::Checkbox("Show Personal Best Ghost in Race", bestVis);
        if (newVis != bestVis && Game::IsInRace()) {
            Game::SetBestGhostVisible(newVis);
        }

        if (UI::Button(UI::IsHudEditMode() ? "Done Editing HUD" : "Move HUD / Scrubber (F4)")) {
            UI::SetHudEditMode(!UI::IsHudEditMode());
        }
        UI::SameLine();
        if (Game::IsSpectatingGhost()) {
            if (UI::Button("Stop Spectating")) {
                Game::StopSpectatingGhost(true);
            }
            UI::SameLine();
        }
        if (UI::Button("Unpin UME Ghost")) {
            PinGhostToUme(-1);
        }
        UI::SameLine();
        if (UI::Button("Open Replays Folder")) {
            IO::OpenFolder("replays");
        }

        if (Game::IsSpectatingGhost()) {
            UI::Separator();
            int curMs = Game::GetSpectatingGhostTimeMs();
            int durMs = Game::GetSpectatingGhostDurationMs();
            float spd = Game::GetGhostScrubSpeed();
            UI::TextColored(vec4(0.76f, 0.68f, 1.0f, 1.0f),
                "Spectating: " + Text::StripFormatCodes(Game::GetSpectatingGhostName()) +
                "  (" + Text::FormatTimeMs(curMs) + " / " + Text::FormatTimeMs(durMs) + ", " + FormatSpeed(spd) + ")");
            float newSpd = UI::SliderFloat("Playback Speed", spd, 0.05f, 4.0f);
            if (newSpd != spd) Game::SetGhostScrubSpeed(newSpd);
        }

        UI::Separator();
        int count = Game::GetGhostCount();
        int specIdx = Game::GetSpectatingGhostIndex();
        UI::Text("Loaded Race Ghosts (" + count + "):");
        UI::BeginChild("LoadedGhostsScroll", vec2(0.0f, 160.0f), true);
        if (count == 0) {
            UI::TextColored(vec4(0.62f, 0.68f, 0.78f, 1.0f), "Enter a race or load an opponent ghost to inspect and watch ghosts.");
        } else {
            for (int i = 0; i < count; i++) {
                string nick = Text::StripFormatCodes(Game::GetGhostName(i));
                string login = Game::GetGhostLogin(i);
                if (nick == "") nick = (login != "" ? login : ("Ghost #" + (i + 1)));
                int tMs = Game::GetGhostTime(i);
                int resp = Game::GetGhostRespawns(i);
                bool isBest = Game::GetGhostIsBest(i);
                bool isCur = Game::GetGhostIsCurrent(i);
                bool isSpec = (i == specIdx);

                string tags = "";
                if (isBest) tags += " [BEST]";
                if (isCur) tags += " [CUR]";
                if (isSpec) tags += " [WATCHING]";

                if (!isCur) {
                    if (UI::Button((isSpec ? "Watching##w" : "Watch##w") + i)) {
                        Game::SpectateGhost(i);
                    }
                    UI::SameLine();
                }
                string tStr = (tMs > 0) ? Text::FormatTimeMs(tMs) : "--";
                if (tMs > 0) {
                    if (UI::Button((g_pinnedGhostIdx == i ? "Pinned##p" : "Pin##p") + i)) {
                        PinGhostToUme(g_pinnedGhostIdx == i ? -1 : i);
                    }
                    UI::SameLine();
                }
                UI::Text(nick + tags + "  |  " + tStr + "  |  Respawns: " + resp);
            }
        }
        UI::EndChild();

        UI::Separator();
        if (UI::Button("Refresh Replays")) {
            RefreshReplays();
        }
        UI::SameLine();
        UI::Text("Local Saved Replays (" + g_replayFiles.length() + "):");
        UI::SetNextItemWidth(260.0f);
        g_replayFilter = UI::InputText("Filter", g_replayFilter);

        string replaysRoot = Game::GetTracksDir() + "\\Replays\\";
        UI::BeginChild("LocalReplaysScroll", vec2(0.0f, 130.0f), true);
        if (g_replayFiles.length() == 0) {
            UI::TextColored(vec4(0.62f, 0.68f, 0.78f, 1.0f), "No local replays found in Documents\\TrackMania\\Tracks\\Replays.");
        } else {
            string flt = ToLowerAscii(g_replayFilter);
            for (uint i = 0; i < g_replayFiles.length(); i++) {
                string f = g_replayFiles[i];
                if (flt != "" && ToLowerAscii(f).findFirst(flt) < 0) continue;
                string fullPath = replaysRoot + f;
                bool added = Game::HasAddedGhost(fullPath);

                if (UI::Button("Watch##lr" + i)) {
                    Game::AddReplayGhost(fullPath, true);
                }
                UI::SameLine();
                if (UI::Button((added ? "Remove##lra" : "Add##lra") + i)) {
                    if (added) Game::RemoveReplayGhost(fullPath);
                    else Game::AddReplayGhost(fullPath, false);
                }
                UI::SameLine();
                UI::Text(f);
            }
        }
        UI::EndChild();
    }
    UI::End();
}
