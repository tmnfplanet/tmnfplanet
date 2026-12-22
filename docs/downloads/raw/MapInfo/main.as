// Map Info for TMNFPlanet
// Displays map name, author, checkpoints/laps, PB vs Author gap, and live tmnf.exchange metadata.

const string HUD_ID = "MapInfo";
const string SETTINGS_PATH = "MapInfo/settings.ini";
const float REQ_TIMEOUT_SEC = 20.0f;

bool g_enabled = true;
bool g_showSettings = false;
bool g_showOnlyInRace = true;
bool g_fetchTmx = true;
bool g_showWrRow = true;
bool g_showMetaRow = true;
float g_bgOpacity = 0.82f;

string g_mapKey = "";
string g_mapName = "";
string g_mapAuthor = "";
string g_mapUid = "";

// TMX metadata state
int g_tmxTrackId = 0;
int g_tmxAwards = 0;
int g_tmxDifficulty = -1;
int g_tmxWrTimeMs = 0;
string g_tmxWrPlayer = "";
string g_tmxStatus = "";

int g_uidReq = 0;
float g_uidReqAge = 0.0f;
int g_nameReq = 0;
float g_nameReqAge = 0.0f;
int g_wrReq = 0;
float g_wrReqAge = 0.0f;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string DifficultyName(int d) {
    if (d == 0) return "Beginner";
    if (d == 1) return "Intermediate";
    if (d == 2) return "Expert";
    if (d == 3) return "Lunatic";
    if (d == 4) return "Impossible";
    return "";
}

vec4 DifficultyColor(int d) {
    if (d == 0) return vec4(0.35f, 0.90f, 0.50f, 1.0f);
    if (d == 1) return vec4(0.95f, 0.82f, 0.30f, 1.0f);
    if (d == 2) return vec4(0.98f, 0.55f, 0.22f, 1.0f);
    if (d == 3) return vec4(0.95f, 0.30f, 0.32f, 1.0f);
    if (d == 4) return vec4(0.82f, 0.38f, 0.98f, 1.0f);
    return vec4(0.75f, 0.80f, 0.88f, 1.0f);
}

void SaveSettings() {
    string t = "";
    t += "enabled=" + (g_enabled ? 1 : 0) + "\n";
    t += "only_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "fetch_tmx=" + (g_fetchTmx ? 1 : 0) + "\n";
    t += "show_wr=" + (g_showWrRow ? 1 : 0) + "\n";
    t += "show_meta=" + (g_showMetaRow ? 1 : 0) + "\n";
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
        else if (k == "fetch_tmx") g_fetchTmx = (parseInt(v) != 0);
        else if (k == "show_wr") g_showWrRow = (parseInt(v) != 0);
        else if (k == "show_meta") g_showMetaRow = (parseInt(v) != 0);
        else if (k == "opacity") {
            float op = float(parseFloat(v));
            if (op >= 0.2f && op <= 1.0f) g_bgOpacity = op;
        }
    }
}

void CancelRequests() {
    if (g_uidReq != 0) { Net::Release(g_uidReq); g_uidReq = 0; g_uidReqAge = 0.0f; }
    if (g_nameReq != 0) { Net::Release(g_nameReq); g_nameReq = 0; g_nameReqAge = 0.0f; }
    if (g_wrReq != 0) { Net::Release(g_wrReq); g_wrReq = 0; g_wrReqAge = 0.0f; }
}

void ResetTmxData() {
    CancelRequests();
    g_tmxTrackId = 0;
    g_tmxAwards = 0;
    g_tmxDifficulty = -1;
    g_tmxWrTimeMs = 0;
    g_tmxWrPlayer = "";
    g_tmxStatus = "";
}

void StartWrLookup(int trackId) {
    if (trackId <= 0) return;
    if (g_wrReq != 0) { Net::Release(g_wrReq); g_wrReq = 0; }
    string url = "https://tmnf.exchange/api/replays?trackId=" + trackId +
                 "&best=1&count=1&fields=ReplayTime,User.Name";
    g_wrReq = Net::GetAsync(url);
    g_wrReqAge = 0.0f;
}

void StartTmxLookup() {
    ResetTmxData();
    if (!g_fetchTmx) return;
    if (g_mapUid != "") {
        string url = "https://tmnf.exchange/api/tracks?uid=" + Net::UrlEncode(g_mapUid) +
                     "&count=1&fields=TrackId,TrackName,Awards,Difficulty,AuthorTime";
        g_uidReq = Net::GetAsync(url);
        g_uidReqAge = 0.0f;
        g_tmxStatus = "TMX...";
    } else if (g_mapName != "") {
        string clean = Text::StripFormatCodes(g_mapName);
        if (clean != "") {
            string url = "https://tmnf.exchange/api/tracks?name=" + Net::UrlEncode(clean) +
                         "&count=1&fields=TrackId,TrackName,Awards,Difficulty,AuthorTime";
            g_nameReq = Net::GetAsync(url);
            g_nameReqAge = 0.0f;
            g_tmxStatus = "TMX...";
        }
    }
}

void ParseTrackResponse(const string &in body, bool allowNameFallback) {
    int doc = Json::Parse(body);
    if (doc != 0) {
        int count = Json::GetArrayCount(doc, "Results");
        if (count > 0) {
            g_tmxTrackId = Json::GetInt(doc, "Results.0.TrackId");
            g_tmxAwards = Json::GetInt(doc, "Results.0.Awards");
            g_tmxDifficulty = Json::GetInt(doc, "Results.0.Difficulty");
            g_tmxStatus = "";
            Json::Release(doc);
            if (g_tmxTrackId > 0) {
                StartWrLookup(g_tmxTrackId);
            }
            return;
        }
        Json::Release(doc);
    }

    if (allowNameFallback && g_mapName != "") {
        string clean = Text::StripFormatCodes(g_mapName);
        if (clean != "") {
            string url = "https://tmnf.exchange/api/tracks?name=" + Net::UrlEncode(clean) +
                         "&count=1&fields=TrackId,TrackName,Awards,Difficulty,AuthorTime";
            g_nameReq = Net::GetAsync(url);
            g_nameReqAge = 0.0f;
            return;
        }
    }
    g_tmxStatus = "Not on TMX";
}

void Main() {
    LoadSettings();
    print("Map Info initialized.");
}

void OnDestroyed() {
    CancelRequests();
}

void RenderMenu() {
    if (UI::MenuItem("Map Info Settings", "", g_showSettings)) {
        g_showSettings = !g_showSettings;
    }
}

void Update(float dt) {
    if (!g_enabled) return;

    string rawName = Game::GetMapName();
    string uid = Game::GetMapUid();
    string key = (uid != "") ? uid : rawName;

    if (key != "" && key != g_mapKey) {
        g_mapKey = key;
        g_mapName = rawName;
        g_mapAuthor = Game::GetMapAuthor();
        g_mapUid = uid;
        StartTmxLookup();
    } else if (key == "" && g_mapKey != "") {
        g_mapKey = "";
        g_mapName = "";
        g_mapAuthor = "";
        g_mapUid = "";
        ResetTmxData();
    } else if (key != "") {
        if (g_mapAuthor == "") g_mapAuthor = Game::GetMapAuthor();
    }

    // Poll UID lookup
    if (g_uidReq != 0) {
        g_uidReqAge += dt;
        if (Net::IsDone(g_uidReq)) {
            int st = Net::GetStatus(g_uidReq);
            string body = Net::GetBody(g_uidReq);
            Net::Release(g_uidReq);
            g_uidReq = 0;
            g_uidReqAge = 0.0f;
            if (st == 200 && body != "") {
                ParseTrackResponse(body, true);
            } else {
                g_tmxStatus = "TMX offline";
            }
        } else if (g_uidReqAge >= REQ_TIMEOUT_SEC) {
            Net::Release(g_uidReq);
            g_uidReq = 0;
            g_uidReqAge = 0.0f;
            g_tmxStatus = "TMX timeout";
        }
    }

    // Poll name fallback lookup
    if (g_nameReq != 0) {
        g_nameReqAge += dt;
        if (Net::IsDone(g_nameReq)) {
            int st = Net::GetStatus(g_nameReq);
            string body = Net::GetBody(g_nameReq);
            Net::Release(g_nameReq);
            g_nameReq = 0;
            g_nameReqAge = 0.0f;
            if (st == 200 && body != "") {
                ParseTrackResponse(body, false);
            } else {
                g_tmxStatus = "Not on TMX";
            }
        } else if (g_nameReqAge >= REQ_TIMEOUT_SEC) {
            Net::Release(g_nameReq);
            g_nameReq = 0;
            g_nameReqAge = 0.0f;
            g_tmxStatus = "TMX timeout";
        }
    }

    // Poll WR lookup
    if (g_wrReq != 0) {
        g_wrReqAge += dt;
        if (Net::IsDone(g_wrReq)) {
            int st = Net::GetStatus(g_wrReq);
            string body = Net::GetBody(g_wrReq);
            Net::Release(g_wrReq);
            g_wrReq = 0;
            g_wrReqAge = 0.0f;
            if (st == 200 && body != "") {
                int doc = Json::Parse(body);
                if (doc != 0) {
                    if (Json::GetArrayCount(doc, "Results") > 0) {
                        g_tmxWrTimeMs = Json::GetInt(doc, "Results.0.ReplayTime");
                        g_tmxWrPlayer = Json::GetString(doc, "Results.0.User.Name");
                    }
                    Json::Release(doc);
                }
            }
        } else if (g_wrReqAge >= REQ_TIMEOUT_SEC) {
            Net::Release(g_wrReq);
            g_wrReq = 0;
            g_wrReqAge = 0.0f;
        }
    }
}

string TruncateText(const string &in s, uint maxLen) {
    if (s.length() <= maxLen) return s;
    if (maxLen <= 3) return s.substr(0, maxLen);
    return s.substr(0, maxLen - 3) + "...";
}

void Render() {
    if (!g_enabled) return;
    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    string title = Text::StripFormatCodes(g_mapName);
    string author = Text::StripFormatCodes(g_mapAuthor);
    if (title == "") title = editMode ? "A01-Race" : "No Map";
    if (author == "") author = editMode ? "Nadeo" : "Unknown";

    int cpCount = inRace ? Game::GetCheckpointCount() : (editMode ? 7 : 0);
    int lapCount = inRace ? Game::GetLapCount() : (editMode ? 1 : 0);
    int pbMs = inRace ? Game::GetBestTime() : (editMode ? 24820 : 0);
    int atMs = inRace ? Game::GetAuthorTime() : (editMode ? 24990 : 0);

    bool showTmxMeta = g_showMetaRow && g_fetchTmx && (g_tmxTrackId > 0 || g_tmxStatus != "" || editMode);
    bool showWr = g_showWrRow && g_fetchTmx && ((g_tmxWrTimeMs > 0) || editMode);

    float w = 264.0f;
    float h = 64.0f;
    if (showTmxMeta) h += 19.0f;
    if (showWr) h += 19.0f;

    vec2 win = Game::GetWindowSize();
    vec2 pos = UI::HudWidget(HUD_ID, vec2(16.0f, 16.0f), vec2(w, h));

    UI::DrawCard(pos, vec2(w, h), g_bgOpacity, 8.0f);

    float y = float(int(pos.y + 9.0f));
    float x = float(int(pos.x + 12.0f));

    // Row 1: Map Name + optional TMX link button
    string dispTitle = TruncateText(title, (g_tmxTrackId > 0) ? 24 : 30);
    UI::DrawTextBold(vec2(x, y), dispTitle, vec4(0.97f, 0.98f, 1.0f, 1.0f), 15.0f);

    if (g_tmxTrackId > 0 && !editMode) {
        vec2 btnPos = vec2(pos.x + w - 48.0f, pos.y + 7.0f);
        vec2 btnSize = vec2(38.0f, 18.0f);
        UI::HudCaptureMouseRect(btnPos, btnSize);
        if (UI::HudButtonColored("mapinfo_tmx", btnPos, btnSize, "TMX",
                vec4(0.18f, 0.40f, 0.76f, 0.90f), vec4(0.42f, 0.66f, 1.00f, 0.55f), true)) {
            IO::OpenUrl("https://tmnf.exchange/trackshow/" + g_tmxTrackId);
        }
    }

    // Row 2: Author + CP/Lap summary
    y += 19.0f;
    string byTxt = "by " + TruncateText(author, 18);
    UI::DrawTextEx(vec2(x, y), byTxt, vec4(0.60f, 0.64f, 0.71f, 1.0f), 13.0f);
    string structTxt = cpCount + " CP";
    if (lapCount > 1) structTxt += " | " + lapCount + " Laps";
    vec2 structSz = UI::MeasureTextEx(structTxt, 13.0f);
    UI::DrawTextEx(vec2(float(int(pos.x + w - 12.0f - structSz.x)), y), structTxt, vec4(0.60f, 0.66f, 0.76f, 0.95f), 13.0f);

    // Row 3: PB vs AT
    y += 18.0f;
    string pbLbl = "PB  ";
    string pbVal = (pbMs > 0) ? Text::FormatTimeMs(pbMs) : "--:--.--";
    UI::DrawTextEx(vec2(x, y), pbLbl, vec4(0.56f, 0.60f, 0.68f, 1.0f), 13.5f);
    float cx = float(int(x + UI::MeasureTextEx(pbLbl, 13.5f).x));
    UI::DrawTextBold(vec2(cx, y), pbVal, vec4(0.95f, 0.97f, 1.0f, 1.0f), 13.5f);

    if (atMs > 0) {
        string gapTxt = "";
        vec4 gapCol = vec4(0.32f, 0.62f, 1.00f, 1.0f);
        if (pbMs > 0) {
            int diff = pbMs - atMs;
            gapTxt = (diff <= 0 ? "" : "+") + Text::FormatTimeMs(diff) + " vs AT";
            if (diff > 0) gapCol = vec4(0.92f, 0.38f, 0.34f, 1.0f);
        } else {
            gapTxt = "AT " + Text::FormatTimeMs(atMs);
            gapCol = vec4(0.18f, 0.86f, 0.48f, 1.0f);
        }
        vec2 gSz = UI::MeasureTextEx(gapTxt, 13.5f);
        UI::DrawTextEx(vec2(float(int(pos.x + w - 12.0f - gSz.x)), y), gapTxt, gapCol, 13.5f);
    }

    // Row 4: TMX Meta (Difficulty + Awards + ID)
    if (showTmxMeta) {
        y += 19.0f;
        if (g_tmxTrackId > 0) {
            string diffStr = DifficultyName(g_tmxDifficulty);
            if (diffStr == "") diffStr = "TMX #" + g_tmxTrackId;
            UI::DrawTextBold(vec2(x, y), diffStr, DifficultyColor(g_tmxDifficulty), 13.0f);
            string awStr = "Awards: " + g_tmxAwards + "  #" + g_tmxTrackId;
            vec2 awSz = UI::MeasureTextEx(awStr, 13.0f);
            UI::DrawTextEx(vec2(float(int(pos.x + w - 12.0f - awSz.x)), y), awStr, vec4(0.92f, 0.78f, 0.32f, 1.0f), 13.0f);
        } else if (editMode) {
            UI::DrawTextBold(vec2(x, y), "Intermediate", DifficultyColor(1), 13.0f);
            string awStr = "Awards: 42  #12345";
            vec2 awSz = UI::MeasureTextEx(awStr, 13.0f);
            UI::DrawTextEx(vec2(float(int(pos.x + w - 12.0f - awSz.x)), y), awStr, vec4(0.92f, 0.78f, 0.32f, 1.0f), 13.0f);
        } else {
            UI::DrawTextEx(vec2(x, y), g_tmxStatus, vec4(0.55f, 0.60f, 0.68f, 1.0f), 13.0f);
        }
    }

    // Row 5: TMX WR
    if (showWr) {
        y += 19.0f;
        int wrMs = (g_tmxWrTimeMs > 0) ? g_tmxWrTimeMs : 23140;
        string wrHolder = (g_tmxWrPlayer != "") ? Text::StripFormatCodes(g_tmxWrPlayer) : "WR Holder";
        string wrPrefix = "WR  ";
        UI::DrawTextEx(vec2(x, y), wrPrefix, vec4(0.56f, 0.64f, 0.76f, 1.0f), 13.5f);
        float wx = float(int(x + UI::MeasureTextEx(wrPrefix, 13.5f).x));
        string wrVal = Text::FormatTimeMs(wrMs);
        UI::DrawTextBold(vec2(wx, y), wrVal, vec4(0.32f, 0.84f, 0.98f, 1.0f), 13.5f);
        string holderTrim = TruncateText(wrHolder, 16);
        vec2 hSz = UI::MeasureTextEx(holderTrim, 13.0f);
        UI::DrawTextEx(vec2(float(int(pos.x + w - 12.0f - hSz.x)), y), holderTrim, vec4(0.76f, 0.81f, 0.88f, 1.0f), 13.0f);
    }
}

void RenderInterface() {
    if (!g_showSettings) return;
    UI::SetNextWindowSize(vec2(340.0f, 290.0f));
    if (UI::Begin("Map Info Settings", g_showSettings)) {
        bool changed = false;
        bool b = UI::Checkbox("Enable Map Info HUD", g_enabled);
        if (b != g_enabled) { g_enabled = b; changed = true; }
        b = UI::Checkbox("Show only while in race", g_showOnlyInRace);
        if (b != g_showOnlyInRace) { g_showOnlyInRace = b; changed = true; }
        b = UI::Checkbox("Fetch live tmnf.exchange metadata", g_fetchTmx);
        if (b != g_fetchTmx) {
            g_fetchTmx = b;
            changed = true;
            if (g_fetchTmx && g_mapKey != "") StartTmxLookup();
            else if (!g_fetchTmx) ResetTmxData();
        }
        b = UI::Checkbox("Show Difficulty & Awards row", g_showMetaRow);
        if (b != g_showMetaRow) { g_showMetaRow = b; changed = true; }
        b = UI::Checkbox("Show World Record row", g_showWrRow);
        if (b != g_showWrRow) { g_showWrRow = b; changed = true; }
        float op = UI::SliderFloat("Background Opacity", g_bgOpacity, 0.2f, 1.0f);
        if (op != g_bgOpacity) { g_bgOpacity = op; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (g_mapUid != "") {
            UI::Text("Map UID: " + g_mapUid);
            if (UI::Button("Copy Map UID")) {
                IO::SetClipboardText(g_mapUid);
            }
            if (g_tmxTrackId > 0) {
                UI::SameLine();
                if (UI::Button("Open on TMX")) {
                    IO::OpenUrl("https://tmnf.exchange/trackshow/" + g_tmxTrackId);
                }
            }
            UI::SameLine();
            if (UI::Button("Refresh TMX")) {
                StartTmxLookup();
            }
        }
        if (UI::Button("Reset HUD Position")) {
            UI::ResetHudPos(HUD_ID);
        }
    }
    UI::End();
}
