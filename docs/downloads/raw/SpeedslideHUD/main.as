// Speedslide & Slip Angle Telemetry HUD for TMNFPlanet
// Displays live slip angle (deg), lateral speed (km/h), sliding/freewheel flags, and optimal SD overlap bar.

const string HUD_ID = "SpeedslideHUD";
const string SETTINGS_PATH = "SpeedslideHUD/settings.ini";
const float RAD_TO_DEG = 57.2957795f;

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showSideSpeed = true;
bool g_showGauge = true;
float g_minSdSpeedKmh = 260.0f;
float g_bgOpacity = 0.82f;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "show_side=" + (g_showSideSpeed ? 1 : 0) + "\n";
    t += "show_gauge=" + (g_showGauge ? 1 : 0) + "\n";
    t += "min_sd_spd=" + g_minSdSpeedKmh + "\n";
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
        else if (k == "only_race") g_showOnlyInRace = (parseInt(v) != 0);
        else if (k == "show_side") g_showSideSpeed = (parseInt(v) != 0);
        else if (k == "show_gauge") g_showGauge = (parseInt(v) != 0);
        else if (k == "min_sd_spd") {
            float s = float(parseFloat(v));
            if (s >= 100.0f && s <= 600.0f) g_minSdSpeedKmh = s;
        } else if (k == "opacity") {
            float op = float(parseFloat(v));
            if (op >= 0.2f && op <= 1.0f) g_bgOpacity = op;
        }
    }
}

string Format1Dec(float v) {
    bool neg = v < 0.0f;
    float av = neg ? -v : v;
    int scaled = int(av * 10.0f + 0.5f);
    int whole = scaled / 10;
    int frac = scaled % 10;
    return (neg ? "-" : "") + whole + "." + frac;
}

// Approximate optimal Stadium road/grass speedslide lateral speed target (km/h) as a function of forward speed.
float OptimalSdSideKmh(float fwdKmh) {
    if (fwdKmh < 200.0f) return 22.0f;
    // Stadium SD sweet spot scales roughly linearly from ~35 km/h @ 350 km/h up to ~90 km/h @ 700 km/h
    float t = (fwdKmh - 200.0f) / 500.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.2f) t = 1.2f;
    return 22.0f + t * 72.0f;
}

void Main() {
    LoadSettings();
    print("Speedslide & Slip Telemetry initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Speedslide HUD Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Render() {
    if (!g_enabled) return;
    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    float fwdKmh = inRace ? Game::GetFrontSpeedKmh() : 460.0f;
    float sideKmh = inRace ? Game::GetSideSpeedKmh() : 58.0f;
    bool isSliding = inRace ? Game::IsSliding() : true;
    bool isFreeWheel = inRace ? Game::IsFreeWheeling() : false;
    int groundCnt = inRace ? Game::GetWheelsOnGroundCount() : 4;

    float absFwd = (fwdKmh < 0.0f) ? -fwdKmh : fwdKmh;
    float absSide = (sideKmh < 0.0f) ? -sideKmh : sideKmh;
    float slipDeg = 0.0f;
    if (absFwd > 5.0f || absSide > 2.0f) {
        slipDeg = atan2(absSide, (absFwd > 1.0f) ? absFwd : 1.0f) * RAD_TO_DEG;
    }

    float optSide = OptimalSdSideKmh(absFwd);
    float sdRatio = (optSide > 1.0f) ? (absSide / optSide) : 0.0f; // 1.0 = sweet spot

    // Determine state label & color
    string stateLabel = "GRIP";
    vec4 stateCol = vec4(0.45f, 0.72f, 0.98f, 1.0f);
    if (groundCnt == 0) {
        stateLabel = "AIR";
        stateCol = vec4(0.62f, 0.68f, 0.78f, 1.0f);
    } else if (isFreeWheel) {
        stateLabel = "FREEWHEEL";
        stateCol = vec4(0.96f, 0.54f, 0.25f, 1.0f);
    } else if (isSliding && absFwd >= g_minSdSpeedKmh) {
        if (sdRatio >= 0.78f && sdRatio <= 1.22f) {
            stateLabel = "OPTIMAL SD";
            stateCol = vec4(0.26f, 0.95f, 0.52f, 1.0f);
        } else if (sdRatio < 0.78f) {
            stateLabel = "LOW ANGLE";
            stateCol = vec4(0.96f, 0.84f, 0.28f, 1.0f);
        } else {
            stateLabel = "OVER-SLIDE";
            stateCol = vec4(0.96f, 0.34f, 0.30f, 1.0f);
        }
    } else if (isSliding) {
        stateLabel = "SLIDING";
        stateCol = vec4(0.96f, 0.82f, 0.32f, 1.0f);
    }

    float w = 228.0f;
    float h = 38.0f;
    if (g_showSideSpeed) h += 18.0f;
    if (g_showGauge) h += 24.0f;

    vec2 win = Game::GetWindowSize();
    vec2 pos = UI::HudWidget(HUD_ID, vec2(win.x - w - 16.0f, win.y - 260.0f), vec2(w, h));

    UI::DrawCard(pos, vec2(w, h), g_bgOpacity, 8.0f, stateCol);

    float x = float(int(pos.x + 12.0f));
    float y = float(int(pos.y + 8.0f));

    // Row 1: Slip Angle + Status pill badge
    string slipTxt = "Slip  " + Format1Dec(slipDeg) + " deg";
    UI::DrawTextBold(vec2(x, y), slipTxt, vec4(0.96f, 0.98f, 1.0f, 1.0f), 14.5f);

    vec2 stSz = UI::MeasureTextBold(stateLabel, 12.0f);
    float pillW = stSz.x + 10.0f;
    float pillH = 18.0f;
    float pillX = float(int(pos.x + w - 10.0f - pillW));
    float pillY = float(int(y - 1.0f));
    UI::DrawRectFilled(vec2(pillX, pillY), vec2(pillW, pillH), vec4(stateCol.x, stateCol.y, stateCol.z, 0.18f), 4.0f);
    UI::DrawTextBold(vec2(float(int(pillX + 5.0f)), float(int(pillY + (pillH - stSz.y) * 0.5f))), stateLabel, stateCol, 12.0f);

    // Row 2: Side Speed vs Target
    if (g_showSideSpeed) {
        y += 19.0f;
        string sideTxt = "Side  " + Format1Dec(sideKmh) + " km/h";
        UI::DrawTextEx(vec2(x, y), sideTxt, vec4(0.76f, 0.81f, 0.89f, 1.0f), 13.5f);
        string tgtTxt = "Opt " + int(optSide + 0.5f);
        vec2 tSz = UI::MeasureTextEx(tgtTxt, 13.0f);
        UI::DrawTextEx(vec2(float(int(pos.x + w - 10.0f - tSz.x)), y), tgtTxt, vec4(0.58f, 0.64f, 0.74f, 1.0f), 13.0f);
    }

    // Row 3: SD Overlap Gauge (0.0 .. 1.8x optimal)
    if (g_showGauge) {
        y += 20.0f;
        float barW = w - 24.0f;
        float barH = 10.0f;
        UI::DrawRectFilled(vec2(x, y), vec2(barW, barH), vec4(0.10f, 0.12f, 0.16f, 0.95f), 5.0f);

        // Sweet spot zone (0.78..1.22 mapped across 0..1.8)
        float z0 = (0.78f / 1.8f) * barW;
        float z1 = (1.22f / 1.8f) * barW;
        UI::DrawRectFilled(vec2(x + z0, y), vec2(z1 - z0, barH), vec4(0.18f, 0.72f, 0.40f, 0.36f), 2.0f);

        // Fill bar
        float fillFrac = sdRatio / 1.8f;
        if (fillFrac < 0.0f) fillFrac = 0.0f;
        if (fillFrac > 1.0f) fillFrac = 1.0f;
        if (fillFrac > 0.005f) {
            UI::DrawRectFilled(vec2(x, y), vec2(barW * fillFrac, barH), stateCol, 5.0f);
        }

        // Center optimal tick at 1.0 / 1.8
        float optX = x + (1.0f / 1.8f) * barW;
        UI::DrawLine(vec2(optX, y - 2.0f), vec2(optX, y + barH + 2.0f), vec4(0.98f, 0.99f, 1.0f, 0.90f), 1.5f);
        UI::DrawRect(vec2(x, y), vec2(barW, barH), vec4(1.00f, 1.00f, 1.00f, 0.16f), 5.0f, 1.0f);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;
    UI::SetNextWindowSize(vec2(330.0f, 250.0f));
    if (UI::Begin("Speedslide HUD Settings", g_showSettings)) {
        bool changed = false;
        bool b = UI::Checkbox("Enable Speedslide HUD", g_enabled);
        if (b != g_enabled) { g_enabled = b; changed = true; }
        b = UI::Checkbox("Show only while in race", g_showOnlyInRace);
        if (b != g_showOnlyInRace) { g_showOnlyInRace = b; changed = true; }
        b = UI::Checkbox("Show side speed & target", g_showSideSpeed);
        if (b != g_showSideSpeed) { g_showSideSpeed = b; changed = true; }
        b = UI::Checkbox("Show SD overlap gauge", g_showGauge);
        if (b != g_showGauge) { g_showGauge = b; changed = true; }
        float spd = UI::SliderFloat("Min SD Speed (km/h)", g_minSdSpeedKmh, 150.0f, 450.0f);
        if (spd != g_minSdSpeedKmh) { g_minSdSpeedKmh = spd; changed = true; }
        float op = UI::SliderFloat("Background Opacity", g_bgOpacity, 0.2f, 1.0f);
        if (op != g_bgOpacity) { g_bgOpacity = op; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (UI::Button("Reset HUD Position")) {
            UI::ResetHudPos(HUD_ID);
        }
    }
    UI::End();
}
