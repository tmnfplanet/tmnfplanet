// Airtime & Wheel Contact Counter for TMNFPlanet
// Displays live airtime, last jump airtime, total run airtime, and a 4-wheel contact/slip diagram.

const string HUD_ID = "AirtimeCounter";
const string SETTINGS_PATH = "AirtimeCounter/settings.ini";

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_showWheelDiagram = true;
bool g_showRunTotal = true;
bool g_showLastJump = true;
float g_bgOpacity = 0.82f;

float g_curAirSec = 0.0f;
float g_lastAirSec = 0.0f;
float g_totalAirSec = 0.0f;
bool g_wasAirborne = false;
int g_prevRaceState = 0;
int g_prevRaceTime = 0;
string g_mapKey = "";

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string Format2Dec(float v) {
    if (v < 0.0f) v = 0.0f;
    int scaled = int(v * 100.0f + 0.5f);
    int whole = scaled / 100;
    int frac = scaled % 100;
    string fStr = (frac < 10) ? ("0" + frac) : ("" + frac);
    return whole + "." + fStr + "s";
}

void ResetRunTimers() {
    g_curAirSec = 0.0f;
    g_lastAirSec = 0.0f;
    g_totalAirSec = 0.0f;
    g_wasAirborne = false;
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "wheels=" + (g_showWheelDiagram ? 1 : 0) + "\n";
    t += "run_total=" + (g_showRunTotal ? 1 : 0) + "\n";
    t += "last_jump=" + (g_showLastJump ? 1 : 0) + "\n";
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
        else if (k == "wheels") g_showWheelDiagram = (parseInt(v) != 0);
        else if (k == "run_total") g_showRunTotal = (parseInt(v) != 0);
        else if (k == "last_jump") g_showLastJump = (parseInt(v) != 0);
        else if (k == "opacity") {
            float op = float(parseFloat(v));
            if (op >= 0.2f && op <= 1.0f) g_bgOpacity = op;
        }
    }
}

void Main() {
    LoadSettings();
    print("Airtime & Wheel Contact initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("Airtime & Wheels Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    string mapKey = Game::GetMapUid();
    if (mapKey == "") mapKey = Game::GetMapName();
    if (mapKey != g_mapKey) {
        g_mapKey = mapKey;
        ResetRunTimers();
    }

    if (!Game::IsInRace()) {
        ResetRunTimers();
        g_prevRaceState = 0;
        g_prevRaceTime = 0;
        return;
    }

    int rs = Game::GetRaceState();
    int rt = Game::GetRaceTime();

    bool restarted = (rs == 0) || (rs == 1 && rt < g_prevRaceTime && rt < 1500);
    if (restarted) {
        ResetRunTimers();
    }

    if (rs == 1 && !Game::IsInDialogs() && dt > 0.0f && dt < 0.25f) {
        int groundCnt = Game::GetWheelsOnGroundCount();
        bool airborne = (groundCnt == 0);
        if (airborne) {
            g_curAirSec += dt;
            g_totalAirSec += dt;
            g_wasAirborne = true;
        } else {
            if (g_wasAirborne && g_curAirSec >= 0.05f) {
                g_lastAirSec = g_curAirSec;
            }
            g_curAirSec = 0.0f;
            g_wasAirborne = false;
        }
    }

    g_prevRaceState = rs;
    g_prevRaceTime = rt;
}

void DrawWheelBox(vec2 p, vec2 sz, bool onGround, bool slipping) {
    vec4 fill = vec4(0.08f, 0.09f, 0.12f, 0.85f);
    vec4 border = vec4(1.00f, 1.00f, 1.00f, 0.22f);
    if (onGround) {
        if (slipping) {
            fill = vec4(0.94f, 0.56f, 0.14f, 0.96f);
            border = vec4(1.00f, 0.82f, 0.44f, 1.0f);
        } else {
            fill = vec4(0.18f, 0.84f, 0.46f, 0.96f);
            border = vec4(0.56f, 1.00f, 0.72f, 1.0f);
        }
    }
    UI::DrawRectFilled(p, sz, fill, 3.0f);
    UI::DrawRect(p, sz, border, 3.0f, 1.0f);
}

void Render() {
    if (!g_enabled) return;
    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    int groundCnt = inRace ? Game::GetWheelsOnGroundCount() : 2;
    bool freeWheel = inRace ? Game::IsFreeWheeling() : false;
    bool w0 = inRace ? Game::IsWheelOnGround(0) : true;
    bool w1 = inRace ? Game::IsWheelOnGround(1) : true;
    bool w2 = inRace ? Game::IsWheelOnGround(2) : false;
    bool w3 = inRace ? Game::IsWheelOnGround(3) : false;
    bool s0 = inRace ? Game::IsWheelSlipping(0) : false;
    bool s1 = inRace ? Game::IsWheelSlipping(1) : true;
    bool s2 = inRace ? Game::IsWheelSlipping(2) : false;
    bool s3 = inRace ? Game::IsWheelSlipping(3) : false;

    float curAir = inRace ? g_curAirSec : 0.42f;
    float lastAir = inRace ? g_lastAirSec : 1.18f;
    float totalAir = inRace ? g_totalAirSec : 3.64f;

    float textBlockW = 148.0f;
    float diagramW = g_showWheelDiagram ? 56.0f : 0.0f;
    float w = textBlockW + diagramW + 16.0f;
    float h = 34.0f;
    if (g_showLastJump) h += 17.0f;
    if (g_showRunTotal) h += 17.0f;
    if (g_showWheelDiagram && h < 66.0f) h = 66.0f;

    vec2 win = Game::GetWindowSize();
    vec2 pos = UI::HudWidget(HUD_ID, vec2(win.x - w - 16.0f, win.y - 350.0f), vec2(w, h));

    bool airborne = (groundCnt == 0);
    vec4 accentCol = airborne ? vec4(0.26f, 0.76f, 1.0f, 0.95f)
                              : (freeWheel ? vec4(0.96f, 0.56f, 0.20f, 0.90f)
                                           : vec4(0.0f, 0.0f, 0.0f, 0.0f));
    UI::DrawCard(pos, vec2(w, h), g_bgOpacity, 8.0f, accentCol);

    float x = float(int(pos.x + 12.0f));
    float y = float(int(pos.y + 8.0f));

    // Row 1: Current Airtime
    string airLbl = airborne ? "AIR  " : "Air  ";
    vec4 airCol = airborne ? vec4(0.32f, 0.86f, 1.0f, 1.0f) : vec4(0.96f, 0.98f, 1.0f, 1.0f);
    UI::DrawTextBold(vec2(x, y), airLbl, vec4(0.60f, 0.65f, 0.73f, 1.0f), 14.0f);
    float vx = float(int(x + UI::MeasureTextBold(airLbl, 14.0f).x));
    UI::DrawTextBold(vec2(vx, y), Format2Dec(curAir), airCol, 15.0f);

    if (g_showLastJump) {
        y += 18.0f;
        UI::DrawTextEx(vec2(x, y), "Last   " + Format2Dec(lastAir), vec4(0.74f, 0.79f, 0.86f, 1.0f), 13.5f);
    }

    if (g_showRunTotal) {
        y += 17.0f;
        string totTxt = "Total  " + Format2Dec(totalAir);
        UI::DrawTextEx(vec2(x, y), totTxt, vec4(0.64f, 0.70f, 0.80f, 1.0f), 13.5f);
    }

    // 4-wheel contact & slip diagram on the right
    if (g_showWheelDiagram) {
        float dx = float(int(pos.x + w - 54.0f));
        float dy = float(int(pos.y + (h - 46.0f) * 0.5f));

        // Chassis outline
        UI::DrawRectFilled(vec2(dx + 10.0f, dy + 4.0f), vec2(22.0f, 38.0f), vec4(0.11f, 0.13f, 0.18f, 0.88f), 5.0f);
        UI::DrawRect(vec2(dx + 10.0f, dy + 4.0f), vec2(22.0f, 38.0f), vec4(1.00f, 1.00f, 1.00f, 0.22f), 5.0f, 1.0f);

        // TMNF StadiumCar wheel indices: 0=FL, 1=FR, 2=RL, 3=RR
        vec2 wsz = vec2(8.0f, 14.0f);
        DrawWheelBox(vec2(dx + 0.0f,  dy + 4.0f),  wsz, w0, s0);
        DrawWheelBox(vec2(dx + 34.0f, dy + 4.0f),  wsz, w1, s1);
        DrawWheelBox(vec2(dx + 0.0f,  dy + 28.0f), wsz, w2, s2);
        DrawWheelBox(vec2(dx + 34.0f, dy + 28.0f), wsz, w3, s3);

        // Ground count label centered in chassis
        string cntStr = "" + groundCnt;
        vec2 cSz = UI::MeasureTextBold(cntStr, 14.0f);
        UI::DrawTextBold(vec2(float(int(dx + 21.0f - cSz.x * 0.5f)), float(int(dy + 23.0f - cSz.y * 0.5f))),
            cntStr, vec4(0.95f, 0.97f, 1.0f, 1.0f), 14.0f);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;
    UI::SetNextWindowSize(vec2(320.0f, 240.0f));
    if (UI::Begin("Airtime & Wheels Settings", g_showSettings)) {
        bool changed = false;
        bool b = UI::Checkbox("Enable Airtime & Wheels HUD", g_enabled);
        if (b != g_enabled) { g_enabled = b; changed = true; }
        b = UI::Checkbox("Show only while in race", g_showOnlyInRace);
        if (b != g_showOnlyInRace) { g_showOnlyInRace = b; changed = true; }
        b = UI::Checkbox("Show 4-wheel contact diagram", g_showWheelDiagram);
        if (b != g_showWheelDiagram) { g_showWheelDiagram = b; changed = true; }
        b = UI::Checkbox("Show last jump airtime", g_showLastJump);
        if (b != g_showLastJump) { g_showLastJump = b; changed = true; }
        b = UI::Checkbox("Show total run airtime", g_showRunTotal);
        if (b != g_showRunTotal) { g_showRunTotal = b; changed = true; }
        float op = UI::SliderFloat("Background Opacity", g_bgOpacity, 0.2f, 1.0f);
        if (op != g_bgOpacity) { g_bgOpacity = op; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        UI::TextColored(vec4(0.50f, 0.92f, 0.62f, 1.0f), "Green = Grip | Orange = Slip | Dark = Air");
        if (UI::Button("Reset HUD Position")) {
            UI::ResetHudPos(HUD_ID);
        }
    }
    UI::End();
}
