// MX Random Map Picker (RMC, RMS, Free Random) for TMNFPlanet

bool g_windowOpen = false;
bool g_showHud = true;
int g_modeIdx = 0; // 0=RMC (60 min), 1=RMS (Survival), 2=Free Random
int g_maxAuthorSec = 180; // Exclude maps longer than 3 minutes by default

const string HUD_ID = "RandomMapPicker";
const string RECORD_PATH = "RandomMapPicker/records.ini";
const string SETTINGS_PATH = "RandomMapPicker/settings.ini";
const float REQ_TIMEOUT_SEC = 20.0f;

bool g_challengeActive = false;
bool g_challengePaused = false;
float g_timerSec = 3600.0f;
int g_authorCount = 0;
int g_goldCount = 0;
int g_skipCount = 0;

int g_bestRmcAuthors = 0;
int g_bestRmsAuthors = 0;

int g_currentTrackId = 0;
string g_currentTrackUid = "";
string g_currentTrackName = "";
string g_currentTrackAuthor = "";
int g_currentTrackAT = 0;

// Per-map challenge state (guards against false medals from previous maps or pre-existing PBs)
bool g_waitingForMapLoad = false;
bool g_mapLoadedForChallenge = false;
string g_prevMapKey = "";
bool g_sawRunningThisMap = false;
bool g_finishedCurrentRun = false;
bool g_hasGoldThisMap = false;
bool g_completedAuthorThisMap = false;
array<int> g_playedTrackIds;

int g_pickReq = 0;
float g_pickReqAge = 0.0f;
int g_downloadReq = 0;
float g_downloadReqAge = 0.0f;
int g_pickFailStreak = 0;
string g_statusText = "Click 'Pick Random Map' or 'Start Challenge' to begin.";
uint g_rngState = 13374201;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string GetCurrentMapKey() {
    string uid = Game::GetMapUid();
    string name = Game::GetMapName();
    if (uid == "" && name == "") return "";
    return uid + "|" + name;
}

uint NextRand() {
    g_rngState = g_rngState * 1664525 + 1013904223;
    return (g_rngState >> 8) & 0x00FFFFFF;
}

int RandRange(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + int(NextRand() % uint(hi - lo + 1));
}

bool HasPlayedTrack(int trackId) {
    for (uint i = 0; i < g_playedTrackIds.length(); i++) {
        if (g_playedTrackIds[i] == trackId) return true;
    }
    return false;
}

void LoadRecords() {
    if (!IO::FileExists(RECORD_PATH)) return;
    string c = IO::ReadText(RECORD_PATH);
    array<string>@ lines = c.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        int eq = line.findFirst("=");
        if (eq <= 0) continue;
        string k = line.substr(0, eq);
        int v = int(parseInt(line.substr(eq + 1)));
        if (k == "best_rmc") g_bestRmcAuthors = v;
        else if (k == "best_rms") g_bestRmsAuthors = v;
    }
}

void SaveRecords() {
    string t = "best_rmc=" + g_bestRmcAuthors + "\n";
    t += "best_rms=" + g_bestRmsAuthors + "\n";
    IO::WriteText(RECORD_PATH, t);
}

void CancelActiveRequests() {
    if (g_pickReq != 0) {
        Net::Release(g_pickReq);
        g_pickReq = 0;
    }
    if (g_downloadReq != 0) {
        Net::Release(g_downloadReq);
        g_downloadReq = 0;
    }
    g_pickReqAge = 0.0f;
    g_downloadReqAge = 0.0f;
}

void PickRandomMap() {
    CancelActiveRequests();

    // Snapshot current map key BEFORE picking/loading so we never evaluate medals on the old map
    g_prevMapKey = GetCurrentMapKey();
    g_waitingForMapLoad = true;
    g_mapLoadedForChallenge = false;
    g_sawRunningThisMap = false;
    g_finishedCurrentRun = false;
    g_hasGoldThisMap = false;
    g_completedAuthorThisMap = false;
    g_currentTrackId = 0;
    g_currentTrackUid = "";
    g_currentTrackName = "";
    g_currentTrackAuthor = "";
    g_currentTrackAT = 0;

    // Uniformly sample across TMNF Exchange's upload history (2009..2026)
    int year = RandRange(2009, 2026);
    int month = RandRange(1, 12);
    int day = RandRange(1, 28);
    string mStr = (month < 10 ? "0" : "") + month;
    string dStr = (day < 10 ? "0" : "") + day;
    string dateStr = year + "-" + mStr + "-" + dStr;

    string url = "https://tmnf.exchange/api/tracks?count=25&uploadedbefore=" + dateStr +
                 "&fields=TrackId,TrackUID,TrackName,Uploader.Name,Awards,AuthorTime";
    g_pickReq = Net::GetAsync(url);
    g_pickReqAge = 0.0f;
    g_statusText = "Fetching random map from tmnf.exchange...";
}

void StartChallenge() {
    g_challengeActive = true;
    g_challengePaused = false;
    g_authorCount = 0;
    g_goldCount = 0;
    g_skipCount = 0;
    g_pickFailStreak = 0;
    g_hasGoldThisMap = false;
    g_completedAuthorThisMap = false;
    g_playedTrackIds.resize(0);
    if (g_modeIdx == 0) {
        g_timerSec = 3600.0f; // 60 min RMC
    } else if (g_modeIdx == 1) {
        g_timerSec = 180.0f;  // 3 min RMS
    } else {
        g_timerSec = 0.0f;    // Free random stopwatch
    }
    PickRandomMap();
}

void StopChallenge() {
    if (g_modeIdx == 0 && g_authorCount > g_bestRmcAuthors) {
        g_bestRmcAuthors = g_authorCount;
        SaveRecords();
    } else if (g_modeIdx == 1 && g_authorCount > g_bestRmsAuthors) {
        g_bestRmsAuthors = g_authorCount;
        SaveRecords();
    }
    CancelActiveRequests();
    g_challengeActive = false;
    g_challengePaused = false;
    g_waitingForMapLoad = false;
    g_mapLoadedForChallenge = false;
}

void TriggerGoldSkip() {
    if (!g_challengeActive || !g_hasGoldThisMap || g_waitingForMapLoad || g_pickReq != 0 || g_downloadReq != 0) {
        return;
    }
    g_goldCount++;
    if (g_modeIdx == 1) {
        g_timerSec += 60.0f; // +1 min RMS Gold Skip bonus
    }
    g_challengePaused = false;
    g_statusText = "Gold Skip! Loading next random map...";
    PickRandomMap();
}

void TriggerFreeSkip() {
    if (!g_challengeActive || g_pickReq != 0 || g_downloadReq != 0) {
        return;
    }
    g_skipCount++;
    g_challengePaused = false;
    g_statusText = "Free Skip! Loading next random map...";
    PickRandomMap();
}

void TogglePause() {
    if (!g_challengeActive) return;
    g_challengePaused = !g_challengePaused;
    g_statusText = g_challengePaused ? "Challenge paused." : "Challenge resumed.";
}

void SaveSettings() {
    string t = "";
    t += "show_hud=" + (g_showHud ? 1 : 0) + "\n";
    t += "mode=" + g_modeIdx + "\n";
    t += "max_at=" + g_maxAuthorSec + "\n";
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
        int v = int(parseInt(line.substr(eq + 1)));
        if (k == "show_hud") g_showHud = (v != 0);
        else if (k == "mode" && v >= 0 && v <= 2) g_modeIdx = v;
        else if (k == "max_at" && v >= 30 && v <= 300) g_maxAuthorSec = v;
    }
}

void Main() {
    g_rngState = uint(Time::Stamp ^ 0x5A3C9E17);
    LoadSettings();
    LoadRecords();
    print("MX Random Map Picker initialized.");
}

void OnDisabled() {
    CancelActiveRequests();
}

void OnDestroyed() {
    CancelActiveRequests();
}

void RenderMenu() {
    if (UI::MenuItem("MX Random Map Picker", "", g_windowOpen)) {
        g_windowOpen = !g_windowOpen;
    }
}

bool IsBusyLoadingMap() {
    return g_pickReq != 0 || g_downloadReq != 0 || g_waitingForMapLoad;
}

void RetryPickIfInChallenge(const string &in reason) {
    g_pickFailStreak++;
    if (g_challengeActive && g_pickFailStreak < 4) {
        g_statusText = reason + " Retrying (" + g_pickFailStreak + "/3)...";
        PickRandomMap();
    } else {
        g_waitingForMapLoad = false;
        g_statusText = reason + " Click Free Skip to try another map.";
    }
}

void Update(float dt) {
    // 1. Handle random map query completion
    if (g_pickReq != 0) {
        g_pickReqAge += dt;
        if (Net::IsDone(g_pickReq)) {
            int status = Net::GetStatus(g_pickReq);
            string body = Net::GetBody(g_pickReq);
            string err = Net::GetError(g_pickReq);
            Net::Release(g_pickReq);
            g_pickReq = 0;
            g_pickReqAge = 0.0f;

            if (status >= 200 && status < 300 && body != "") {
                int doc = Json::Parse(body);
                array<int> eligible;
                int count = 0;
                if (doc != 0) {
                    count = Json::GetArrayCount(doc, "Results");
                    int maxMs = g_maxAuthorSec * 1000;
                    for (int i = 0; i < count; i++) {
                        string bp = "Results." + i;
                        int tid = Json::GetInt(doc, bp + ".TrackId");
                        int at = Json::GetInt(doc, bp + ".AuthorTime");
                        if (tid > 0 && !HasPlayedTrack(tid) && at > 0 && (maxMs <= 0 || at <= maxMs)) {
                            eligible.insertLast(i);
                        }
                    }
                    if (eligible.length() == 0 && count > 0) {
                        for (int i = 0; i < count; i++) {
                            int tid = Json::GetInt(doc, "Results." + i + ".TrackId");
                            if (tid > 0 && !HasPlayedTrack(tid)) eligible.insertLast(i);
                        }
                    }
                    if (eligible.length() > 0) {
                        int pick = eligible[uint(RandRange(0, int(eligible.length()) - 1))];
                        string bp = "Results." + pick;
                        g_currentTrackId = Json::GetInt(doc, bp + ".TrackId");
                        g_currentTrackUid = Json::GetString(doc, bp + ".TrackUID");
                        g_currentTrackName = Text::StripFormatCodes(Json::GetString(doc, bp + ".TrackName"));
                        g_currentTrackAuthor = Text::StripFormatCodes(Json::GetString(doc, bp + ".Uploader.Name"));
                        g_currentTrackAT = Json::GetInt(doc, bp + ".AuthorTime");
                        g_playedTrackIds.insertLast(g_currentTrackId);

                        string fname = "RMC_" + g_currentTrackId + "_" + IO::SanitizeFilename(g_currentTrackName) + ".Challenge.Gbx";
                        string cached = Net::GetTrackCachePath(fname);
                        if (cached != "") {
                            g_pickFailStreak = 0;
                            if (Game::LoadMapNow(cached)) {
                                g_statusText = "Loading: " + g_currentTrackName;
                            } else {
                                RetryPickIfInChallenge("Auto-load failed for " + g_currentTrackName + ".");
                            }
                        } else {
                            g_downloadReq = Net::DownloadTrackAsync("https://tmnf.exchange/trackgbx/" + g_currentTrackId, fname);
                            g_downloadReqAge = 0.0f;
                            g_statusText = "Downloading: " + g_currentTrackName + " (#" + g_currentTrackId + ")...";
                        }
                    } else {
                        RetryPickIfInChallenge("No matching tracks found.");
                    }
                    Json::Release(doc);
                } else {
                    RetryPickIfInChallenge("Failed to parse TMX response.");
                }
            } else {
                RetryPickIfInChallenge("TMX query failed (HTTP " + status + ").");
            }
        } else if (g_pickReqAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_pickReq);
            g_pickReq = 0;
            g_pickReqAge = 0.0f;
            RetryPickIfInChallenge("TMX query timed out.");
        }
    }

    // 2. Handle track download completion
    if (g_downloadReq != 0) {
        g_downloadReqAge += dt;
        if (Net::IsDone(g_downloadReq)) {
            int status = Net::GetStatus(g_downloadReq);
            string savedPath = Net::GetBody(g_downloadReq);
            string err = Net::GetError(g_downloadReq);
            Net::Release(g_downloadReq);
            g_downloadReq = 0;
            g_downloadReqAge = 0.0f;

            if (status >= 200 && status < 300 && err == "" && savedPath != "") {
                g_pickFailStreak = 0;
                if (Game::LoadMapNow(savedPath)) {
                    g_statusText = "Loading: " + g_currentTrackName;
                } else {
                    RetryPickIfInChallenge("Auto-load failed for " + g_currentTrackName + ".");
                }
            } else {
                RetryPickIfInChallenge("Download failed (HTTP " + status + ").");
            }
        } else if (g_downloadReqAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_downloadReq);
            g_downloadReq = 0;
            g_downloadReqAge = 0.0f;
            RetryPickIfInChallenge("Track download timed out.");
        }
    }

    // 3. Detect when TMNF finishes loading into the newly picked random map
    string curMapKey = GetCurrentMapKey();
    string curUid = Game::GetMapUid();
    int curRaceState = Game::GetRaceState();

    if (g_waitingForMapLoad && g_pickReq == 0 && g_downloadReq == 0 && g_currentTrackId > 0) {
        bool uidMatches = (g_currentTrackUid != "" && curUid != "" && curUid == g_currentTrackUid);
        bool keyChanged = (curMapKey != "" && curMapKey != g_prevMapKey);
        if (Game::IsInRace() && (uidMatches || keyChanged)) {
            g_waitingForMapLoad = false;
            g_mapLoadedForChallenge = true;
            g_sawRunningThisMap = false;
            g_finishedCurrentRun = false;
            g_hasGoldThisMap = false;
            g_completedAuthorThisMap = false;
            g_statusText = "Playing: " + g_currentTrackName;
        }
    }

    // 4. Update challenge timer & detect live Gold / Author finishes on the loaded challenge map
    if (g_challengeActive && g_mapLoadedForChallenge && !IsBusyLoadingMap()) {
        if (!g_challengePaused && dt > 0.0f && dt < 0.5f) {
            if (g_modeIdx == 2) {
                g_timerSec += dt;
            } else if (Game::IsInRace() && !Game::IsInDialogs()) {
                g_timerSec -= dt;
                if (g_timerSec <= 0.0f) {
                    g_timerSec = 0.0f;
                    StopChallenge();
                    g_statusText = "Time is up! Final: " + g_authorCount + " AT, " + g_goldCount + " Gold.";
                    return;
                }
            }
        }

        if (!g_challengePaused && Game::IsInRace()) {
            if (curRaceState == 0) {
                g_finishedCurrentRun = false;
            } else if (curRaceState == 1) {
                g_sawRunningThisMap = true;
                g_finishedCurrentRun = false;
            } else if (curRaceState == 2 && g_sawRunningThisMap && !g_finishedCurrentRun) {
                // Only award medals from an actual completed run on THIS loaded map (not stale PBs from previous maps)
                if (Game::IsRunInvalidForFinish()) {
                    g_finishedCurrentRun = true;
                } else {
                    int finTime = Game::GetRaceTime();
                    if (finTime > 0) {
                        g_finishedCurrentRun = true;
                        int at = Game::GetAuthorTime();
                        if (at <= 0) at = g_currentTrackAT;
                        int gt = Game::GetGoldTime();

                        if (!g_completedAuthorThisMap && at > 0 && finTime <= at) {
                            g_completedAuthorThisMap = true;
                            g_hasGoldThisMap = true;
                            g_authorCount++;
                            if (g_modeIdx == 1) {
                                g_timerSec += 180.0f; // +3 min RMS Author bonus
                            }
                            if (g_modeIdx == 0 && g_authorCount > g_bestRmcAuthors) {
                                g_bestRmcAuthors = g_authorCount;
                                SaveRecords();
                            }
                            if (g_modeIdx == 1 && g_authorCount > g_bestRmsAuthors) {
                                g_bestRmsAuthors = g_authorCount;
                                SaveRecords();
                            }
                            g_challengePaused = false;
                            g_statusText = "Author Medal (" + Text::FormatTimeMs(finTime) + ")! Loading next map...";
                            PickRandomMap();
                        } else if (!g_hasGoldThisMap && gt > 0 && finTime <= gt) {
                            g_hasGoldThisMap = true;
                            g_statusText = "Gold Medal (" + Text::FormatTimeMs(finTime) + ")! Go for AT or use Gold Skip.";
                        }
                    }
                }
            }
        }
    }
}

void Render() {
    if (!g_showHud) return;
    bool editMode = UI::IsHudEditMode();
    if (!g_challengeActive && !editMode) return;

    float hudW = 264.0f;
    float hudH = 104.0f;
    vec2 defaultPos = vec2(24.0f, 152.0f);
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    bool preview = (!g_challengeActive && editMode);
    string modeName = (g_modeIdx == 0) ? "RMC" : ((g_modeIdx == 1) ? "RMS" : "RANDOM");
    if (!preview && g_challengePaused) {
        modeName += " [PAUSED]";
    } else if (!preview && IsBusyLoadingMap()) {
        modeName += " [LOADING]";
    }

    int tSec = preview ? 3542 : int(g_timerSec);
    int atCnt = preview ? 7 : g_authorCount;
    int gtCnt = preview ? 2 : g_goldCount;
    int skCnt = preview ? 1 : g_skipCount;
    string mapLbl = preview ? "Random Track Preview" : (g_currentTrackName != "" ? g_currentTrackName : "Picking map...");
    if (mapLbl.length() > 31) mapLbl = mapLbl.substr(0, 30) + "...";

    vec4 accentCol = g_challengePaused
        ? vec4(0.98f, 0.72f, 0.22f, 0.95f)
        : (g_hasGoldThisMap ? vec4(0.96f, 0.80f, 0.20f, 0.95f) : vec4(0.18f, 0.86f, 0.48f, 0.92f));

    UI::DrawCard(pos, vec2(hudW, hudH), 0.82f, 8.0f, accentCol);
    if (!editMode) {
        UI::HudCaptureMouseRect(pos, vec2(hudW, hudH));
    }

    // Row 1: Mode badge + large bold tabular Timer (TM2020 MXRandom style)
    vec4 modeCol = g_challengePaused ? vec4(0.98f, 0.76f, 0.26f, 1.0f) : vec4(0.32f, 0.84f, 0.98f, 1.0f);
    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 9.0f))), modeName, modeCol, 14.0f);
    string tStr = Text::FormatDurationSec(tSec);
    vec2 tSz = UI::MeasureTextBold(tStr, 20.0f);
    UI::DrawTextShadow(vec2(float(int(pos.x + hudW - 12.0f - tSz.x)), float(int(pos.y + 5.0f))), tStr, vec4(0.98f, 0.99f, 1.0f, 1.0f), 20.0f, true);

    // Row 2: Colored circular medal counters (Author green, Gold yellow, Skip muted)
    float r2Y = float(int(pos.y + 30.0f));
    float cx = float(int(pos.x + 16.0f));
    UI::DrawCircleFilled(vec2(cx, r2Y + 7.0f), 4.5f, vec4(0.14f, 0.84f, 0.44f, 1.0f));
    string atStr = "" + atCnt;
    UI::DrawTextBold(vec2(cx + 9.0f, r2Y), atStr, vec4(0.94f, 0.97f, 1.0f, 1.0f), 14.0f);
    cx += 9.0f + UI::MeasureTextBold(atStr, 14.0f).x + 18.0f;

    UI::DrawCircleFilled(vec2(cx, r2Y + 7.0f), 4.5f, vec4(0.94f, 0.78f, 0.20f, 1.0f));
    string gtStr = "" + gtCnt;
    UI::DrawTextBold(vec2(cx + 9.0f, r2Y), gtStr, vec4(0.94f, 0.97f, 1.0f, 1.0f), 14.0f);
    cx += 9.0f + UI::MeasureTextBold(gtStr, 14.0f).x + 18.0f;

    UI::DrawCircleFilled(vec2(cx, r2Y + 7.0f), 4.0f, vec4(0.56f, 0.62f, 0.72f, 1.0f));
    UI::DrawTextEx(vec2(cx + 9.0f, r2Y), "Skip " + skCnt, vec4(0.70f, 0.75f, 0.83f, 1.0f), 13.5f);

    // Row 3: Current map name
    UI::DrawTextEx(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 50.0f))), mapLbl, vec4(0.74f, 0.79f, 0.87f, 1.0f), 13.0f);

    // Row 4: Gold Skip, Free Skip, and Pause/Resume HUD buttons
    float btnY = float(int(pos.y + 72.0f));
    float btnH = 22.0f;
    float gap = 6.0f;
    float innerW = hudW - 24.0f;
    float btnW = float(int((innerW - gap * 2.0f) / 3.0f));
    float x0 = float(int(pos.x + 12.0f));
    float x1 = x0 + btnW + gap;
    float x2 = x1 + btnW + gap;

    bool canGoldSkip = preview || (g_challengeActive && g_hasGoldThisMap && !IsBusyLoadingMap());
    bool canFreeSkip = preview || (g_challengeActive && g_pickReq == 0 && g_downloadReq == 0);
    bool canPause = preview || g_challengeActive;

    if (UI::HudButtonColored(
        "rmc_gold_skip",
        vec2(x0, btnY), vec2(btnW, btnH),
        "Gold Skip",
        vec4(0.66f, 0.50f, 0.10f, 0.90f),
        vec4(0.98f, 0.82f, 0.24f, 0.70f),
        canGoldSkip && !editMode
    )) {
        if (!preview) TriggerGoldSkip();
    }

    if (UI::HudButtonColored(
        "rmc_free_skip",
        vec2(x1, btnY), vec2(btnW, btnH),
        "Free Skip",
        vec4(0.18f, 0.40f, 0.74f, 0.90f),
        vec4(0.42f, 0.66f, 1.00f, 0.55f),
        canFreeSkip && !editMode
    )) {
        if (!preview) TriggerFreeSkip();
    }

    string pauseLbl = (!preview && g_challengePaused) ? "Resume" : "Pause";
    vec4 pauseBg = (!preview && g_challengePaused) ? vec4(0.16f, 0.58f, 0.34f, 0.92f) : vec4(0.56f, 0.36f, 0.12f, 0.90f);
    vec4 pauseBd = (!preview && g_challengePaused) ? vec4(0.32f, 0.90f, 0.54f, 0.65f) : vec4(0.96f, 0.72f, 0.26f, 0.65f);
    if (UI::HudButtonColored(
        "rmc_pause",
        vec2(x2, btnY), vec2(btnW, btnH),
        pauseLbl,
        pauseBg,
        pauseBd,
        canPause && !editMode
    )) {
        if (!preview) TogglePause();
    }
}

void RenderInterface() {
    if (!g_windowOpen) return;

    UI::SetNextWindowSize(vec2(470, 340));
    if (UI::Begin("MX Random Map Picker", g_windowOpen)) {
        bool changed = false;
        bool bv = UI::Checkbox("Show Challenge Timer HUD", g_showHud);
        if (bv != g_showHud) { g_showHud = bv; changed = true; }
        UI::SetNextItemWidth(220.0f);
        int mv = UI::Combo("Challenge Mode", g_modeIdx, "Random Map Challenge (60m)|Random Map Survival (3m+)|Free Random");
        if (mv != g_modeIdx) { g_modeIdx = mv; changed = true; }
        int av = UI::SliderInt("Max Author Time (sec)", g_maxAuthorSec, 30, 300);
        if (av != g_maxAuthorSec) { g_maxAuthorSec = av; changed = true; }
        if (changed) SaveSettings();

        UI::Separator();
        if (!g_challengeActive) {
            if (UI::Button("Start Challenge")) {
                StartChallenge();
            }
            UI::SameLine();
            if (UI::Button("Pick 1 Random Map")) {
                PickRandomMap();
            }
        } else {
            if (g_hasGoldThisMap && !IsBusyLoadingMap()) {
                if (UI::Button("Gold Skip (+1 Gold)")) {
                    TriggerGoldSkip();
                }
                UI::SameLine();
            }
            if (UI::Button("Free Skip")) {
                TriggerFreeSkip();
            }
            UI::SameLine();
            if (UI::Button(g_challengePaused ? "Resume" : "Pause")) {
                TogglePause();
            }
            UI::SameLine();
            if (UI::Button("Stop")) {
                StopChallenge();
            }
        }

        UI::Separator();
        UI::TextColored(vec4(0.65f, 0.85f, 1.0f, 1.0f), g_statusText);
        if (g_currentTrackId > 0) {
            string atStr = (g_currentTrackAT > 0) ? Text::FormatTimeMs(g_currentTrackAT) : "--";
            UI::Text("Current Map: " + g_currentTrackName + " by " + g_currentTrackAuthor);
            UI::Text("Track ID: " + g_currentTrackId + "  |  Author Time: " + atStr);
            if (UI::Button("Open on TMX")) {
                IO::OpenUrl("https://tmnf.exchange/trackshow/" + g_currentTrackId);
            }
            UI::SameLine();
            if (UI::Button("Open Downloads Folder")) {
                IO::OpenFolder("tmx");
            }
        }

        UI::Separator();
        UI::Text("Records:  Best RMC = " + g_bestRmcAuthors + " AT   |   Best RMS = " + g_bestRmsAuthors + " AT");
        if (UI::Button(UI::IsHudEditMode() ? "Done Editing HUD" : "Move Timer HUD (F4)")) {
            UI::SetHudEditMode(!UI::IsHudEditMode());
        }
        UI::SameLine();
        if (UI::Button("Reset Position")) {
            UI::ResetHudPos(HUD_ID);
        }
    }
    UI::End();
}
