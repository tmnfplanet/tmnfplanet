// Dashboard (with integrated Speedometer, Gear, RPM, Turbo, and Input Display)

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showInputs = true;
bool g_showSpeed = true;
bool g_showGear = true;
bool g_showRpm = true;
bool g_useFrontSpeed = false;

const string HUD_ID = "Dashboard";
const string SETTINGS_PATH = "Dashboard/settings.ini";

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
    t += "inputs=" + (g_showInputs ? 1 : 0) + "\n";
    t += "speed=" + (g_showSpeed ? 1 : 0) + "\n";
    t += "gear=" + (g_showGear ? 1 : 0) + "\n";
    t += "rpm=" + (g_showRpm ? 1 : 0) + "\n";
    t += "front_speed=" + (g_useFrontSpeed ? 1 : 0) + "\n";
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
        else if (k == "inputs") g_showInputs = b;
        else if (k == "speedo") {
            g_showSpeed = b;
            g_showGear = b;
            g_showRpm = b;
        }
        else if (k == "speed") g_showSpeed = b;
        else if (k == "gear") g_showGear = b;
        else if (k == "rpm") g_showRpm = b;
        else if (k == "front_speed") g_useFrontSpeed = b;
    }
}

void Main() {
    LoadSettings();
    print("Dashboard plugin initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Dashboard Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

string FormatGear(int gear) {
    if (gear < 0) return "R";
    if (gear == 0) return "N";
    return "" + gear;
}

float AbsF(float v) {
    return v < 0.0f ? -v : v;
}

float ClampF(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void DrawInputPad(const vec2 &in origin, float gas, float brake, float steer) {
    float btnW = 36.0f;
    float btnH = 26.0f;
    float gap = 5.0f;

    // TM2020 Dashboard crisp dark translucent cells with clean white/light borders
    vec4 offBg = vec4(0.03f, 0.04f, 0.06f, 0.72f);
    vec4 offBorder = vec4(0.92f, 0.95f, 1.00f, 0.36f);
    vec4 gasOn = vec4(0.14f, 0.84f, 0.46f, 0.96f);
    vec4 brakeOn = vec4(0.94f, 0.24f, 0.32f, 0.96f);
    vec4 steerOn = vec4(0.20f, 0.66f, 1.00f, 0.96f);

    // Top row: UP (Gas) centered
    vec2 upPos = vec2(origin.x + btnW + gap, origin.y);
    float gasAmt = ClampF(gas, 0.0f, 1.0f);
    UI::DrawRectFilled(upPos, vec2(btnW, btnH), offBg, 4.5f);
    if (gasAmt > 0.02f) {
        float fillH = btnH * gasAmt;
        UI::DrawRectFilled(vec2(upPos.x, upPos.y + btnH - fillH), vec2(btnW, fillH), gasOn, 4.5f);
    }
    UI::DrawRect(upPos, vec2(btnW, btnH), gasAmt > 0.05f ? vec4(0.55f, 1.00f, 0.72f, 0.95f) : offBorder, 4.5f, 1.4f);
    vec2 uc = vec2(upPos.x + btnW * 0.5f, upPos.y + btnH * 0.5f);
    UI::DrawTriangleFilled(vec2(uc.x, uc.y - 5.5f), vec2(uc.x - 5.5f, uc.y + 4.5f), vec2(uc.x + 5.5f, uc.y + 4.5f),
        vec4(0.98f, 0.99f, 1.0f, gasAmt > 0.05f ? 1.0f : 0.45f));

    // Bottom row: LEFT, DOWN (Brake), RIGHT
    float row2Y = origin.y + btnH + gap;

    // LEFT steer (steer < 0)
    vec2 leftPos = vec2(origin.x, row2Y);
    float leftAmt = ClampF(-steer, 0.0f, 1.0f);
    UI::DrawRectFilled(leftPos, vec2(btnW, btnH), offBg, 4.5f);
    if (leftAmt > 0.02f) {
        float fillW = btnW * leftAmt;
        UI::DrawRectFilled(vec2(leftPos.x + btnW - fillW, leftPos.y), vec2(fillW, btnH), steerOn, 4.5f);
    }
    UI::DrawRect(leftPos, vec2(btnW, btnH), leftAmt > 0.05f ? vec4(0.62f, 0.88f, 1.00f, 0.95f) : offBorder, 4.5f, 1.4f);
    vec2 lc = vec2(leftPos.x + btnW * 0.5f, leftPos.y + btnH * 0.5f);
    UI::DrawTriangleFilled(vec2(lc.x - 5.5f, lc.y), vec2(lc.x + 4.5f, lc.y - 5.5f), vec2(lc.x + 4.5f, lc.y + 5.5f),
        vec4(0.98f, 0.99f, 1.0f, leftAmt > 0.05f ? 1.0f : 0.45f));

    // DOWN brake
    vec2 downPos = vec2(origin.x + btnW + gap, row2Y);
    float brakeAmt = ClampF(brake, 0.0f, 1.0f);
    UI::DrawRectFilled(downPos, vec2(btnW, btnH), offBg, 4.5f);
    if (brakeAmt > 0.02f) {
        float fillH = btnH * brakeAmt;
        UI::DrawRectFilled(downPos, vec2(btnW, fillH), brakeOn, 4.5f);
    }
    UI::DrawRect(downPos, vec2(btnW, btnH), brakeAmt > 0.05f ? vec4(1.00f, 0.62f, 0.66f, 0.95f) : offBorder, 4.5f, 1.4f);
    vec2 dc = vec2(downPos.x + btnW * 0.5f, downPos.y + btnH * 0.5f);
    UI::DrawTriangleFilled(vec2(dc.x, dc.y + 5.5f), vec2(dc.x - 5.5f, dc.y - 4.5f), vec2(dc.x + 5.5f, dc.y - 4.5f),
        vec4(0.98f, 0.99f, 1.0f, brakeAmt > 0.05f ? 1.0f : 0.45f));

    // RIGHT steer (steer > 0)
    vec2 rightPos = vec2(origin.x + (btnW + gap) * 2.0f, row2Y);
    float rightAmt = ClampF(steer, 0.0f, 1.0f);
    UI::DrawRectFilled(rightPos, vec2(btnW, btnH), offBg, 4.5f);
    if (rightAmt > 0.02f) {
        float fillW = btnW * rightAmt;
        UI::DrawRectFilled(rightPos, vec2(fillW, btnH), steerOn, 4.5f);
    }
    UI::DrawRect(rightPos, vec2(btnW, btnH), rightAmt > 0.05f ? vec4(0.62f, 0.88f, 1.00f, 0.95f) : offBorder, 4.5f, 1.4f);
    vec2 rc = vec2(rightPos.x + btnW * 0.5f, rightPos.y + btnH * 0.5f);
    UI::DrawTriangleFilled(vec2(rc.x + 5.5f, rc.y), vec2(rc.x - 4.5f, rc.y - 5.5f), vec2(rc.x - 4.5f, rc.y + 5.5f),
        vec4(0.98f, 0.99f, 1.0f, rightAmt > 0.05f ? 1.0f : 0.45f));
}

void DrawRpmBar(const vec2 &in origin, float width, int rpm) {
    // TM2020 Dashboard segmented pill RPM strip (amber -> emerald/lime -> redline)
    float barH = 10.0f;
    float rpmFrac = ClampF(float(rpm) / 11000.0f, 0.0f, 1.0f);
    int segments = 22;
    float gap = 2.0f;
    float segW = (width - gap * float(segments - 1)) / float(segments);
    if (segW < 2.0f) segW = 2.0f;

    int activeCount = int(rpmFrac * float(segments) + 0.5f);
    for (int i = 0; i < segments; i++) {
        float sx = origin.x + float(i) * (segW + gap);
        float t = float(i) / float(segments - 1);
        vec4 segCol = vec4(1.00f, 1.00f, 1.00f, 0.10f);
        if (i < activeCount) {
            if (t > 0.82f) {
                segCol = vec4(0.96f, 0.24f, 0.30f, 0.98f); // Redline
            } else if (t > 0.32f) {
                segCol = vec4(0.24f, 0.88f, 0.48f, 0.96f); // Optimal band
            } else {
                segCol = vec4(0.96f, 0.68f, 0.20f, 0.94f); // Low-RPM amber
            }
        }
        UI::DrawRectFilled(vec2(sx, origin.y), vec2(segW, barH), segCol, 2.0f);
    }
}

void DrawSpeedometerBlock(const vec2 &in origin, float width, int speed, int gear, int rpm, bool isTurbo) {
    // RPM-only compact layout
    if (!g_showGear && !g_showSpeed && g_showRpm) {
        string rpmStr = rpm + " RPM";
        UI::DrawTextBold(vec2(float(int(origin.x)), float(int(origin.y))),
            rpmStr, vec4(0.84f, 0.88f, 0.94f, 1.0f), 14.0f);
        if (isTurbo) {
            string tb = "TURBO";
            vec2 tbSz = UI::MeasureTextBold(tb, 13.0f);
            UI::DrawTextBold(vec2(float(int(origin.x + width - tbSz.x)), float(int(origin.y))),
                tb, vec4(1.00f, 0.62f, 0.16f, 1.0f), 13.0f);
        }
        DrawRpmBar(vec2(origin.x, origin.y + 22.0f), width, rpm);
        return;
    }

    float curX = origin.x;

    // TM2020 Gearbox square pill on the left
    if (g_showGear) {
        float gearW = 36.0f;
        float gearH = 38.0f;
        vec4 gearBg = (gear < 0) ? vec4(0.55f, 0.14f, 0.18f, 0.90f) : vec4(0.03f, 0.04f, 0.06f, 0.78f);
        vec4 gearBorder = isTurbo ? vec4(1.00f, 0.62f, 0.16f, 0.95f) : vec4(0.92f, 0.95f, 1.00f, 0.45f);
        UI::DrawRectFilled(vec2(curX, origin.y), vec2(gearW, gearH), gearBg, 6.0f);
        UI::DrawRect(vec2(curX, origin.y), vec2(gearW, gearH), gearBorder, 6.0f, 1.4f);

        string gStr = FormatGear(gear);
        vec2 gSz = UI::MeasureTextBold(gStr, 23.0f);
        UI::DrawTextShadow(vec2(float(int(curX + (gearW - gSz.x) * 0.5f)), float(int(origin.y + (gearH - gSz.y) * 0.5f))),
            gStr, isTurbo ? vec4(1.00f, 0.74f, 0.28f, 1.0f) : vec4(0.98f, 0.99f, 1.0f, 1.0f), 23.0f, true);
        curX += gearW + 12.0f;
    }

    // Crisp large vector Speed readout
    if (g_showSpeed) {
        string spdStr = "" + speed;
        float spdX = float(int(curX));
        float spdY = float(int(origin.y + 3.0f));
        vec4 spdCol = isTurbo ? vec4(1.00f, 0.72f, 0.24f, 1.0f) : vec4(0.98f, 0.99f, 1.00f, 1.0f);
        UI::DrawTextShadow(vec2(spdX, spdY), spdStr, spdCol, 28.0f, true);

        float unitY = g_showRpm ? 2.0f : (g_showGear ? 11.0f : 9.0f);
        if (isTurbo) {
            string tb = "TURBO";
            vec2 tbSz = UI::MeasureTextBold(tb, 13.0f);
            UI::DrawTextBold(vec2(float(int(origin.x + width - tbSz.x)), float(int(origin.y + unitY))),
                tb, vec4(1.00f, 0.62f, 0.16f, 1.0f), 13.0f);
        } else {
            string unit = "km/h";
            vec2 uSz = UI::MeasureTextEx(unit, 13.0f);
            UI::DrawTextEx(vec2(float(int(origin.x + width - uSz.x)), float(int(origin.y + unitY))),
                unit, vec4(0.60f, 0.65f, 0.74f, 0.95f), 13.0f);
        }
    }

    // RPM label + segmented pill bar
    if (g_showRpm) {
        string rpmStr = rpm + " RPM";
        vec2 rSz = UI::MeasureTextEx(rpmStr, 13.0f);
        if (!g_showSpeed && isTurbo) {
            string tb = "TURBO";
            vec2 tbSz = UI::MeasureTextBold(tb, 13.0f);
            UI::DrawTextBold(vec2(float(int(origin.x + width - tbSz.x)), float(int(origin.y + 2.0f))),
                tb, vec4(1.00f, 0.62f, 0.16f, 1.0f), 13.0f);
        }
        float rpmY = (g_showSpeed || isTurbo) ? 19.0f : 11.0f;
        UI::DrawTextEx(vec2(float(int(origin.x + width - rSz.x)), float(int(origin.y + rpmY))),
            rpmStr, vec4(0.76f, 0.81f, 0.89f, 0.95f), 13.0f);

        DrawRpmBar(vec2(origin.x, origin.y + 45.0f), width, rpm);
    }
}

void Render() {
    bool showTelemetry = g_showSpeed || g_showGear || g_showRpm;
    if (!g_enabled || (!g_showInputs && !showTelemetry)) return;

    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    bool preview = (!inRace && editMode);
    float gas = preview ? 1.0f : Game::GetInputGas();
    float brake = preview ? 0.0f : Game::GetInputBrake();
    float steer = preview ? 0.65f : Game::GetInputSteer();
    float rawSpd = preview ? 384.0f : (g_useFrontSpeed ? AbsF(Game::GetFrontSpeedKmh()) : Game::GetSpeedKmh());
    int speed = int(rawSpd + 0.5f);
    int gear = preview ? 4 : Game::GetGear();
    int rpm = preview ? 8450 : int(Game::GetRPM());
    bool isTurbo = preview ? false : Game::IsTurbo();

    float padW = 118.0f;
    float padH = 57.0f;
    float teleW = 0.0f;
    float teleH = 0.0f;
    if (showTelemetry) {
        if (g_showRpm) {
            if (g_showGear && g_showSpeed) { teleW = 188.0f; teleH = 55.0f; }
            else if (g_showSpeed) { teleW = 156.0f; teleH = 55.0f; }
            else if (g_showGear) { teleW = 132.0f; teleH = 55.0f; }
            else { teleW = 136.0f; teleH = 34.0f; }
        } else {
            if (g_showGear && g_showSpeed) { teleW = 152.0f; teleH = 38.0f; }
            else if (g_showSpeed) { teleW = 112.0f; teleH = 34.0f; }
            else { teleW = 34.0f; teleH = 38.0f; }
        }
    }

    float padX = 12.0f;
    float padY = 12.0f;
    float sepGap = (g_showInputs && showTelemetry) ? 16.0f : 0.0f;
    float contentH = 0.0f;
    if (g_showInputs && padH > contentH) contentH = padH;
    if (showTelemetry && teleH > contentH) contentH = teleH;

    float hudW = padX * 2.0f + (g_showInputs ? padW : 0.0f) + sepGap + (showTelemetry ? teleW : 0.0f);
    float hudH = padY * 2.0f + contentH;

    vec2 winSz = Game::GetWindowSize();
    vec2 defaultPos = vec2(winSz.x - hudW - 24.0f, winSz.y - hudH - 24.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    UI::DrawCard(pos, vec2(hudW, hudH), 0.78f, 9.0f);

    float curX = pos.x + padX;
    if (g_showInputs) {
        float inY = float(int(pos.y + padY + (contentH - padH) * 0.5f));
        DrawInputPad(vec2(curX, inY), gas, brake, steer);
        curX += padW;
        if (showTelemetry) {
            UI::DrawLine(vec2(curX + 8.0f, pos.y + 12.0f), vec2(curX + 8.0f, pos.y + hudH - 12.0f),
                vec4(1.00f, 1.00f, 1.00f, 0.12f), 1.0f);
            curX += sepGap;
        }
    }
    if (showTelemetry) {
        float teleY = float(int(pos.y + padY + (contentH - teleH) * 0.5f));
        DrawSpeedometerBlock(vec2(curX, teleY), teleW, speed, gear, rpm, isTurbo);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;

    UI::SetNextWindowSize(vec2(350, 280));
    if (UI::Begin("Dashboard Settings", g_showSettings)) {
        bool changed = false;
        bool v;
        v = UI::Checkbox("Enable Dashboard", g_enabled); if (v != g_enabled) { g_enabled = v; changed = true; }
        v = UI::Checkbox("Only show in race", g_showOnlyInRace); if (v != g_showOnlyInRace) { g_showOnlyInRace = v; changed = true; }
        v = UI::Checkbox("Show Input Display (Gas / Brake / Steer)", g_showInputs); if (v != g_showInputs) { g_showInputs = v; changed = true; }
        v = UI::Checkbox("Show Speed", g_showSpeed); if (v != g_showSpeed) { g_showSpeed = v; changed = true; }
        v = UI::Checkbox("Show Gear", g_showGear); if (v != g_showGear) { g_showGear = v; changed = true; }
        v = UI::Checkbox("Show RPM", g_showRpm); if (v != g_showRpm) { g_showRpm = v; changed = true; }
        v = UI::Checkbox("Use Front Speed instead of 3D Speed", g_useFrontSpeed); if (v != g_useFrontSpeed) { g_useFrontSpeed = v; changed = true; }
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
