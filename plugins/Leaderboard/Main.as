// Leaderboard & Ghost Loader (tmnf.exchange) for TMNFPlanet
// Displays live leaderboard times, exact player position, neighbors (1 above / 1 below),
// and clickable eye icons to toggle ghosts to play against or watch replays.

const string HUD_ID = "Leaderboard";
const string SETTINGS_PATH = "Leaderboard/settings.ini";
const int MAX_PAGES = 25; // Up to 25,000 replays scanned (1,000 per request)

bool g_windowOpen = false;
bool g_showHud = true;
bool g_showOnlyInRace = true;
bool g_showPbSection = true;
bool g_pinWrToUme = true;
bool g_rememberGhosts = true;
bool g_autoUploadPb = false;
int g_hudRows = 5;
float g_bgOpacity = 0.84f;
int g_listTab = 0; // 0 = Top 100, 1 = Around Me
string g_tmxUsername = "";
bool g_tmxUsernameManual = false;
string g_lastBridgeUser = "";

class LeaderboardEntry {
    int replayId;
    int position; // 1-based rank on TMX
    string player;
    string playerNorm;
    int timeMs;
    string cacheFilename;
    string expectedPath;
}

class SavedGhostRef {
    int replayId;
    string cacheFilename;
    string player;
}

array<LeaderboardEntry@> g_entries;
array<SavedGhostRef@> g_savedGhosts;
array<SavedGhostRef@> g_autoRestoreQueue;
bool g_restoredGhostsForMap = false;
int g_autoDlReq = 0;
string g_autoDlPlayer = "";
bool g_hasMoreReplays = false;
int g_pagesLoaded = 0;
int g_lastReplayId = 0;
int g_lastEntryTimeMs = 0;

string g_lastMapKey = "";
string g_curMapName = "";
string g_curMapAuthor = "";
string g_curMapUid = "";
int g_curAuthorTime = 0;

int g_trackId = 0;
string g_trackTitle = "";
string g_manualTrackId = "";
string g_statusText = "Load a map to view its tmnf.exchange leaderboard.";

// Async HTTP request handles & watchdogs
const float REQ_TIMEOUT_SEC = 20.0f;
int g_uidSearchReq = 0;
float g_uidSearchAge = 0.0f;
int g_nameSearchReq = 0;
float g_nameSearchAge = 0.0f;
int g_replaysReq = 0;
float g_replaysAge = 0.0f;
int g_replayDlReq = 0;
float g_replayDlAge = 0.0f;
float g_autoDlAge = 0.0f;
int g_replayDlId = 0;
string g_replayDlPlayer = "";
string g_replayDlCacheFilename = "";
bool g_replayDlWatch = false;

// Incremental JSON parsing & polite pagination / retry state
int g_pendingJsonDoc = 0;
int g_pendingJsonCount = 0;
int g_pendingJsonIdx = 0;
int g_pendingJsonStartCount = 0;
bool g_pendingJsonMore = false;
float g_nextPageCooldown = 0.0f;
int g_replaysRetryCount = 0;
float g_replaysRetryTimer = 0.0f;
int g_lookupRetryCount = 0;
float g_lookupRetryTimer = 0.0f;

// Replay Bridge state (localhost browser-session auto-uploader)
int g_lastBridgeSeq = 0;
float g_postUploadRefreshTimer = 0.0f;
int g_prevPbForUpload = 0;
bool g_sawRunningForUpload = false;
bool g_finishAwaitPb = false;
float g_finishAwaitTimer = 0.0f;
int g_finishRaceTimeMs = 0;
bool g_pendingUploadActive = false;
int g_pendingUploadTrackId = 0;
string g_pendingUploadUid = "";
string g_pendingUploadMapName = "";
int g_pendingUploadPbMs = 0;
float g_pendingUploadElapsed = 0.0f;
bool g_pendingUploadLeftFinish = false;
float g_pendingUploadPostLeaveTimer = 0.0f;
float g_pendingUploadRetryTimer = 0.0f;
int g_lastUploadedPbMs = 0;

// One-shot TMX profile resolver when Replay Bridge reports fallback "TMX User #<id>"
int g_tmxUserResolveReq = 0;
float g_tmxUserResolveAge = 0.0f;
string g_lastResolvedTmxUid = "";

// Post-upload self-entry detection (learns exact TMX username when a newly uploaded PB appears)
bool g_uploadDetectPending = false;
int g_uploadDetectTrackId = 0;
int g_uploadDetectPbMs = 0;
array<int> g_uploadPreReplayIds;

// Cached index of the player's own entry in g_entries
int g_cachedSelfIdx = -1;
uint g_cachedSelfEntriesLen = 0;
string g_cachedSelfGameNorm = "";
string g_cachedSelfTmxNorm = "";

void InvalidateSelfCache() {
    g_cachedSelfIdx = -1;
    g_cachedSelfEntriesLen = 0;
    g_cachedSelfGameNorm = "";
    g_cachedSelfTmxNorm = "";
}

string GetLocalPlayerDisplayName() {
    string myName = Text::StripFormatCodes(Game::GetPlayerName());
    if (myName == "") return "Player";
    return myName;
}

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

string TrimSpaces(const string &in s) {
    uint len = s.length();
    uint start = 0;
    while (start < len) {
        uint8 c = s[start];
        if (c == 32 || c == 9 || c == 10 || c == 13) start++;
        else break;
    }
    uint end = len;
    while (end > start) {
        uint8 c = s[end - 1];
        if (c == 32 || c == 9 || c == 10 || c == 13) end--;
        else break;
    }
    if (start == 0 && end == len) return s;
    return s.substr(start, int(end - start));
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

string NormalizeName(const string &in s) {
    return ToLowerAscii(TrimSpaces(Text::StripFormatCodes(s)));
}

bool IsPlaceholderTmxName(const string &in s) {
    string low = NormalizeName(s);
    if (low == "") return true;
    if (low == "profile" || low == "my profile" || low == "account" ||
        low == "settings" || low == "sign in" || low == "login" ||
        low == "frontpage") return true;
    if (low.length() >= 10 && low.substr(0, 10) == "tmx user #") return true;
    return false;
}

string ExtractFallbackTmxUid(const string &in raw) {
    string low = ToLowerAscii(TrimSpaces(raw));
    if (low.length() <= 10 || low.substr(0, 10) != "tmx user #") return "";
    string uid = TrimSpaces(low.substr(10));
    if (uid == "") return "";
    for (uint i = 0; i < uid.length(); i++) {
        uint8 c = uid[i];
        if (c < 48 || c > 57) return "";
    }
    return uid;
}

string GetActiveTmxUsername() {
    string saved = TrimSpaces(g_tmxUsername);
    if (saved != "" && !IsPlaceholderTmxName(saved)) {
        return saved;
    }
    string bu = TrimSpaces(Net::BridgeGetTmxUser());
    if (bu != "" && !IsPlaceholderTmxName(bu)) {
        return bu;
    }
    return "";
}

int FindSelfEntryIndex() {
    string gameNorm = NormalizeName(Game::GetPlayerName());
    string tmxNorm = NormalizeName(GetActiveTmxUsername());
    uint curLen = g_entries.length();

    if (curLen == g_cachedSelfEntriesLen &&
        gameNorm == g_cachedSelfGameNorm &&
        tmxNorm == g_cachedSelfTmxNorm) {
        return g_cachedSelfIdx;
    }

    g_cachedSelfEntriesLen = curLen;
    g_cachedSelfGameNorm = gameNorm;
    g_cachedSelfTmxNorm = tmxNorm;
    g_cachedSelfIdx = -1;

    if (curLen == 0) return -1;

    if (tmxNorm != "") {
        for (uint i = 0; i < curLen; i++) {
            if (g_entries[i].playerNorm == tmxNorm) {
                g_cachedSelfIdx = int(i);
                return g_cachedSelfIdx;
            }
        }
        return -1;
    }

    if (gameNorm != "") {
        for (uint i = 0; i < curLen; i++) {
            if (g_entries[i].playerNorm == gameNorm) {
                g_cachedSelfIdx = int(i);
                return g_cachedSelfIdx;
            }
        }
    }
    return -1;
}

void SaveSettings() {
    string t = "";
    t += "show_hud=" + (g_showHud ? 1 : 0) + "\n";
    t += "only_in_race=" + (g_showOnlyInRace ? 1 : 0) + "\n";
    t += "show_pb_row=" + (g_showPbSection ? 1 : 0) + "\n";
    t += "pin_wr_ume=" + (g_pinWrToUme ? 1 : 0) + "\n";
    t += "remember_ghosts=" + (g_rememberGhosts ? 1 : 0) + "\n";
    t += "auto_upload_pb=" + (g_autoUploadPb ? 1 : 0) + "\n";
    t += "hud_rows=" + g_hudRows + "\n";
    t += "opacity=" + g_bgOpacity + "\n";
    t += "tmx_username=" + TrimSpaces(g_tmxUsername) + "\n";
    t += "tmx_username_manual=" + (g_tmxUsernameManual ? 1 : 0) + "\n";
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
        if (k == "show_hud") g_showHud = (parseInt(v) != 0);
        else if (k == "only_in_race") g_showOnlyInRace = (parseInt(v) != 0);
        else if (k == "show_pb_row") g_showPbSection = (parseInt(v) != 0);
        else if (k == "pin_wr_ume") g_pinWrToUme = (parseInt(v) != 0);
        else if (k == "remember_ghosts") g_rememberGhosts = (parseInt(v) != 0);
        else if (k == "auto_upload_pb") g_autoUploadPb = (parseInt(v) != 0);
        else if (k == "hud_rows") {
            int r = int(parseInt(v));
            if (r >= 3 && r <= 15) g_hudRows = r;
        } else if (k == "opacity") {
            float op = float(parseFloat(v));
            if (op >= 0.2f && op <= 1.0f) g_bgOpacity = op;
        } else if (k == "tmx_username") {
            string cleaned = TrimSpaces(v);
            if (!IsPlaceholderTmxName(cleaned)) {
                g_tmxUsername = cleaned;
            }
        } else if (k == "tmx_username_manual") {
            g_tmxUsernameManual = (parseInt(v) != 0);
        }
    }
    InvalidateSelfCache();
}

string SavedGhostsPathForCurrentMap() {
    string rawKey = (g_curMapUid != "") ? g_curMapUid : g_curMapName;
    if (rawKey == "") return "";
    return "Leaderboard/ghosts_" + IO::SanitizeFilename(rawKey) + ".txt";
}

void SaveRememberedGhosts() {
    if (!g_rememberGhosts) return;
    string path = SavedGhostsPathForCurrentMap();
    if (path == "") return;
    if (g_savedGhosts.length() == 0) {
        if (IO::FileExists(path)) {
            IO::DeleteFile(path);
        }
        return;
    }
    string outText = "";
    for (uint i = 0; i < g_savedGhosts.length(); i++) {
        SavedGhostRef@ g = g_savedGhosts[i];
        outText += g.replayId + "|" + g.cacheFilename + "|" + g.player + "\n";
    }
    IO::WriteText(path, outText);
}

void RememberGhostEntry(int replayId, const string &in cacheFilename, const string &in player) {
    if (cacheFilename == "") return;
    for (uint i = 0; i < g_savedGhosts.length(); i++) {
        if (g_savedGhosts[i].cacheFilename == cacheFilename) {
            if (g_rememberGhosts) SaveRememberedGhosts();
            return;
        }
    }
    SavedGhostRef@ ref = SavedGhostRef();
    ref.replayId = replayId;
    ref.cacheFilename = cacheFilename;
    ref.player = player;
    g_savedGhosts.insertLast(ref);
    if (g_rememberGhosts) SaveRememberedGhosts();
}

void ForgetGhostEntry(const string &in cacheFilename) {
    for (uint i = 0; i < g_savedGhosts.length(); i++) {
        if (g_savedGhosts[i].cacheFilename == cacheFilename) {
            g_savedGhosts.removeAt(i);
            break;
        }
    }
    if (g_rememberGhosts) SaveRememberedGhosts();
}

void ClearRememberedGhostsForCurrentMap() {
    g_savedGhosts.resize(0);
    g_autoRestoreQueue.resize(0);
    if (g_autoDlReq != 0) {
        Net::Release(g_autoDlReq);
        g_autoDlReq = 0;
    }
    string path = SavedGhostsPathForCurrentMap();
    if (path != "" && IO::FileExists(path)) {
        IO::DeleteFile(path);
    }
}

void RestoreRememberedGhostsForCurrentMap() {
    g_savedGhosts.resize(0);
    g_autoRestoreQueue.resize(0);
    if (!g_rememberGhosts) return;
    string path = SavedGhostsPathForCurrentMap();
    if (path == "" || !IO::FileExists(path)) return;

    string content = IO::ReadText(path);
    array<string>@ lines = content.split("\n");
    int immediateCount = 0;
    for (uint i = 0; i < lines.length(); i++) {
        string line = TrimCR(lines[i]);
        if (line == "") continue;
        array<string>@ parts = line.split("|");
        if (parts.length() < 2) continue;
        SavedGhostRef@ ref = SavedGhostRef();
        ref.replayId = int(parseInt(parts[0]));
        ref.cacheFilename = parts[1];
        ref.player = (parts.length() >= 3) ? parts[2] : "Ghost";
        if (ref.cacheFilename == "") continue;
        g_savedGhosts.insertLast(ref);

        string cached = Net::GetReplayCachePath(ref.cacheFilename);
        if (cached != "") {
            if (Game::AddReplayGhost(cached, false)) {
                immediateCount++;
            }
        } else if (ref.replayId > 0) {
            g_autoRestoreQueue.insertLast(ref);
        }
    }
    if (immediateCount > 0) {
        g_statusText = "Restored " + immediateCount + " remembered ghost(s) for this map.";
    }
}

void CancelPendingRequests() {
    if (g_uidSearchReq != 0) { Net::Release(g_uidSearchReq); g_uidSearchReq = 0; }
    if (g_nameSearchReq != 0) { Net::Release(g_nameSearchReq); g_nameSearchReq = 0; }
    if (g_replaysReq != 0) { Net::Release(g_replaysReq); g_replaysReq = 0; }
    if (g_replayDlReq != 0) { Net::Release(g_replayDlReq); g_replayDlReq = 0; }
    if (g_autoDlReq != 0) { Net::Release(g_autoDlReq); g_autoDlReq = 0; }
    if (g_pendingJsonDoc != 0) { Json::Release(g_pendingJsonDoc); g_pendingJsonDoc = 0; }
    g_pendingJsonCount = 0;
    g_pendingJsonIdx = 0;
    g_pendingJsonStartCount = 0;
    g_pendingJsonMore = false;
    g_uidSearchAge = 0.0f;
    g_nameSearchAge = 0.0f;
    g_replaysAge = 0.0f;
    g_replayDlAge = 0.0f;
    g_autoDlAge = 0.0f;
    g_nextPageCooldown = 0.0f;
    g_replaysRetryCount = 0;
    g_replaysRetryTimer = 0.0f;
    g_lookupRetryCount = 0;
    g_lookupRetryTimer = 0.0f;
    g_replayDlId = 0;
    g_replayDlCacheFilename = "";
    g_autoRestoreQueue.resize(0);
}

void PublishWrMedal() {
    if (g_pinWrToUme && g_entries.length() > 0 && g_entries[0].timeMs > 0) {
        Shared::Set("ume.medal.tmx_wr", "WR|" + g_entries[0].timeMs + "|#00E5FF");
    } else {
        Shared::Remove("ume.medal.tmx_wr");
    }
}

void RequestNextReplaysPage() {
    if (g_trackId <= 0 || g_replaysReq != 0 || g_pendingJsonDoc != 0) return;
    if (g_pagesLoaded >= MAX_PAGES) {
        g_hasMoreReplays = false;
        return;
    }

    string url = "https://tmnf.exchange/api/replays?trackId=" + g_trackId +
                 "&best=1&count=1000&fields=ReplayId,User.Name,ReplayTime,Position";
    if (g_lastReplayId > 0) {
        url += "&after=" + g_lastReplayId;
    }
    g_replaysReq = Net::GetAsync(url);
    g_replaysAge = 0.0f;
    if (g_pagesLoaded == 0) {
        g_statusText = "Fetching leaderboard for TMX #" + g_trackId + "...";
    } else {
        g_statusText = "Loading more ranks (" + g_entries.length() + " loaded)...";
    }
}

void FetchReplaysForTrack(int trackId, const string &in title) {
    g_trackId = trackId;
    g_trackTitle = title;
    g_entries.resize(0);
    InvalidateSelfCache();
    g_hasMoreReplays = true;
    g_pagesLoaded = 0;
    g_lastReplayId = 0;
    g_lastEntryTimeMs = 0;
    g_nextPageCooldown = 0.0f;
    g_replaysRetryCount = 0;
    g_replaysRetryTimer = 0.0f;
    Shared::Remove("ume.medal.tmx_wr");

    if (g_replaysReq != 0) {
        Net::Release(g_replaysReq);
        g_replaysReq = 0;
    }
    if (g_pendingJsonDoc != 0) {
        Json::Release(g_pendingJsonDoc);
        g_pendingJsonDoc = 0;
    }
    RequestNextReplaysPage();
}

void StartNameFallbackSearch() {
    if (g_curMapName == "") {
        g_statusText = "Map not found on tmnf.exchange.";
        return;
    }
    string url = "https://tmnf.exchange/api/tracks?count=15&order1=6&name=" +
                 Net::UrlEncode(g_curMapName) +
                 "&fields=TrackId,TrackName,Uploader.Name,AuthorTime,Awards";
    g_nameSearchReq = Net::GetAsync(url);
    g_nameSearchAge = 0.0f;
    g_statusText = "Searching tmnf.exchange for '" + g_curMapName + "'...";
}

void StartMapLookup() {
    CancelPendingRequests();
    g_entries.resize(0);
    InvalidateSelfCache();
    g_uploadDetectPending = false;
    g_uploadPreReplayIds.resize(0);
    g_hasMoreReplays = false;
    g_pagesLoaded = 0;
    g_lastReplayId = 0;
    g_lastEntryTimeMs = 0;
    g_trackId = 0;
    g_trackTitle = "";
    Shared::Remove("ume.medal.tmx_wr");

    if (g_curMapUid != "") {
        string url = "https://tmnf.exchange/api/tracks?count=5&uid=" +
                     Net::UrlEncode(g_curMapUid) +
                     "&fields=TrackId,TrackName,Uploader.Name,AuthorTime";
        g_uidSearchReq = Net::GetAsync(url);
        g_uidSearchAge = 0.0f;
        g_statusText = "Looking up map UID on tmnf.exchange...";
    } else if (g_curMapName != "") {
        StartNameFallbackSearch();
    } else {
        g_statusText = "Load a map to view its tmnf.exchange leaderboard.";
    }
}

bool IsEntryGhostActive(LeaderboardEntry@ e) {
    if (e is null || e.expectedPath == "") return false;
    return Game::HasAddedGhost(e.expectedPath);
}

void TriggerEntryAction(LeaderboardEntry@ e, bool watchMode) {
    if (e is null || e.replayId <= 0) return;

    // Fast in-memory check to disable an already-enabled ghost without hitting disk
    if (!watchMode && e.expectedPath != "" && Game::HasAddedGhost(e.expectedPath)) {
        Game::RemoveReplayGhost(e.expectedPath);
        ForgetGhostEntry(e.cacheFilename);
        g_statusText = "Turned off ghost for " + e.player + ".";
        return;
    }

    // Avoid restarting an already in-flight download for the exact same entry
    if (g_replayDlReq != 0 && g_replayDlId == e.replayId && g_replayDlWatch == watchMode) {
        return;
    }

    string cached = Net::GetReplayCachePath(e.cacheFilename);
    if (cached != "") {
        if (watchMode) {
            if (Game::WatchReplay(cached)) {
                g_statusText = "Opening replay for " + e.player + "...";
            } else {
                g_statusText = "Watch failed: " + Game::GetLastLoaderStatus();
            }
        } else {
            if (Game::AddReplayGhost(cached, true)) {
                RememberGhostEntry(e.replayId, e.cacheFilename, e.player);
                g_statusText = "Spectating " + e.player + " (press Give Up or Respawn to race).";
            } else {
                g_statusText = "Ghost load failed: " + Game::GetLastLoaderStatus();
            }
        }
        return;
    }

    if (g_replayDlReq != 0) {
        Net::Release(g_replayDlReq);
        g_replayDlReq = 0;
    }
    string url = "https://tmnf.exchange/recordgbx/" + e.replayId;
    g_replayDlId = e.replayId;
    g_replayDlPlayer = e.player;
    g_replayDlCacheFilename = e.cacheFilename;
    g_replayDlWatch = watchMode;
    g_replayDlReq = Net::DownloadReplayAsync(url, e.cacheFilename);
    g_replayDlAge = 0.0f;
    g_statusText = "Downloading replay #" + e.position + " (" + e.player + ")...";
}

string FormatDelta(int deltaMs) {
    string sign = (deltaMs >= 0) ? "+" : "-";
    int absMs = (deltaMs < 0) ? -deltaMs : deltaMs;
    int sec = absMs / 1000;
    int cs = (absMs % 1000) / 10;
    string csStr = (cs < 10 ? "0" : "") + cs;
    return sign + sec + "." + csStr;
}

// Compute the player's exact position plus the entry 1 place above and 1 place below.
class PlayerStanding {
    bool valid = false;
    bool searching = false;
    int rank = 0;          // 1-based actual position
    int displayTimeMs = 0; // PB time to display on self row
    int aboveIdx = -1;     // index in g_entries of player 1 place above you
    int belowIdx = -1;     // index in g_entries of player 1 place below you
    int aboveRank = 0;
    int belowRank = 0;
    bool matchedExisting = false;
    int matchedIdx = -1;
}

PlayerStanding ComputeStanding(int pbMs) {
    PlayerStanding st;
    int n = int(g_entries.length());
    if (pbMs <= 0 || n == 0) return st;

    int selfIdx = FindSelfEntryIndex();

    // If PB is slower than the slowest record loaded so far (or tied at the page edge
    // before finding our own entry) and TMX has more pages, keep scanning.
    if (g_hasMoreReplays && (pbMs > g_lastEntryTimeMs || (pbMs == g_lastEntryTimeMs && selfIdx < 0))) {
        st.searching = true;
        return st;
    }

    // Binary search for first entry with timeMs >= pbMs
    int lo = 0;
    int hi = n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (g_entries[uint(mid)].timeMs < pbMs) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    st.valid = true;
    st.displayTimeMs = pbMs;

    if (selfIdx >= 0) {
        int selfTimeMs = g_entries[uint(selfIdx)].timeMs;
        if (selfTimeMs <= pbMs) {
            // Player's PB is already on TMX (exact match, or TMX already holds a faster PB)
            st.matchedExisting = true;
            st.matchedIdx = selfIdx;
            st.rank = g_entries[uint(selfIdx)].position;
            st.displayTimeMs = selfTimeMs;
            if (selfIdx > 0) {
                st.aboveIdx = selfIdx - 1;
                st.aboveRank = g_entries[uint(st.aboveIdx)].position;
            }
            if (selfIdx + 1 < n) {
                st.belowIdx = selfIdx + 1;
                st.belowRank = g_entries[uint(st.belowIdx)].position;
            }
            return st;
        }

        // Player drove a faster local PB than their existing TMX record (not yet uploaded)
        if (lo >= selfIdx) {
            // Improved PB without passing anyone above: replace own slot in place
            st.matchedExisting = true;
            st.matchedIdx = selfIdx;
            st.rank = g_entries[uint(selfIdx)].position;
            st.displayTimeMs = pbMs;
            if (selfIdx > 0) {
                st.aboveIdx = selfIdx - 1;
                st.aboveRank = g_entries[uint(st.aboveIdx)].position;
            }
            if (selfIdx + 1 < n) {
                st.belowIdx = selfIdx + 1;
                st.belowRank = g_entries[uint(st.belowIdx)].position;
            }
            return st;
        }

        // Passed one or more players above their old TMX record (lo < selfIdx)
        st.rank = g_entries[uint(lo)].position;
        if (lo > 0) {
            st.aboveIdx = lo - 1;
            st.aboveRank = g_entries[uint(st.aboveIdx)].position;
        }
        st.belowIdx = lo;
        st.belowRank = st.rank + 1;
        return st;
    }

    if (lo < n) {
        // Player's local PB is not yet uploaded on TMX:
        // inserting the player at index `lo` puts them at rank `g_entries[lo].position`,
        // with `lo - 1` directly above and `lo` directly below (at rank + 1).
        st.rank = g_entries[uint(lo)].position;
        if (lo > 0) {
            st.aboveIdx = lo - 1;
            st.aboveRank = g_entries[uint(st.aboveIdx)].position;
        }
        st.belowIdx = lo;
        st.belowRank = st.rank + 1;
    } else {
        // Slower than all records on TMX (no more pages left)
        st.rank = g_entries[uint(n - 1)].position + 1;
        st.aboveIdx = n - 1;
        st.aboveRank = g_entries[uint(n - 1)].position;
        st.belowIdx = -1;
        st.belowRank = 0;
    }

    return st;
}

void Main() {
    LoadSettings();
    g_lastBridgeSeq = Net::BridgeGetResultSeq();
    print("Leaderboard plugin initialized.");
}

void TriggerReplayUpload() {
    if (g_trackId <= 0) {
        g_statusText = "No TMX Track ID loaded for this map.";
        return;
    }
    if (Net::BridgeHasActiveJob()) {
        g_statusText = "Replay upload already in progress...";
        return;
    }
    if (Net::BridgeIsConnected()) {
        Net::BridgeQueueUpload(g_trackId, g_curMapUid, g_curMapName);
        g_statusText = Net::BridgeGetLastMessage();
    } else {
        // Queue the replay first so when the browser launches and the extension wakes up,
        // it immediately picks up the job and attaches/uploads the replay into the opened tab.
        int jobId = Net::BridgeQueueUpload(g_trackId, g_curMapUid, g_curMapName);
        IO::OpenUrl("https://tmnf.exchange/replayupload/" + g_trackId);
        if (jobId > 0) {
            g_statusText = "Launching browser for TMX upload (waiting for Replay Bridge extension)...";
        } else {
            IO::OpenFolder("autosaves");
            g_statusText = Net::BridgeGetLastMessage();
        }
    }
}

void OnDisabled() {
    CancelPendingRequests();
    if (g_tmxUserResolveReq != 0) { Net::Release(g_tmxUserResolveReq); g_tmxUserResolveReq = 0; }
    Shared::Remove("ume.medal.tmx_wr");
}

void OnDestroyed() {
    CancelPendingRequests();
    if (g_tmxUserResolveReq != 0) { Net::Release(g_tmxUserResolveReq); g_tmxUserResolveReq = 0; }
    Shared::Remove("ume.medal.tmx_wr");
}

void RenderMenu() {
    if (UI::MenuItem("Leaderboard (tmnf.exchange)", "", g_windowOpen)) {
        g_windowOpen = !g_windowOpen;
    }
}

void Update(float dt) {
    // Sync TMX username automatically from Replay Bridge when connected
    string bridgeUser = TrimSpaces(Net::BridgeGetTmxUser());
    if (bridgeUser != "" && bridgeUser != g_lastBridgeUser) {
        g_lastBridgeUser = bridgeUser;
        string fallbackUid = ExtractFallbackTmxUid(bridgeUser);
        if (fallbackUid != "") {
            if (TrimSpaces(g_tmxUsername) == "" && fallbackUid != g_lastResolvedTmxUid && g_tmxUserResolveReq == 0) {
                g_lastResolvedTmxUid = fallbackUid;
                g_tmxUserResolveReq = Net::GetAsync("https://tmnf.exchange/api/users?id=" + fallbackUid + "&fields=UserId,Name");
                g_tmxUserResolveAge = 0.0f;
            }
        } else if (!IsPlaceholderTmxName(bridgeUser)) {
            if (!g_tmxUsernameManual || TrimSpaces(g_tmxUsername) == "") {
                if (g_tmxUsername != bridgeUser) {
                    g_tmxUsername = bridgeUser;
                    SaveSettings();
                    InvalidateSelfCache();
                }
            }
        }
    }

    if (g_tmxUserResolveReq != 0) {
        g_tmxUserResolveAge += dt;
        if (Net::IsDone(g_tmxUserResolveReq)) {
            int status = Net::GetStatus(g_tmxUserResolveReq);
            string body = Net::GetBody(g_tmxUserResolveReq);
            Net::Release(g_tmxUserResolveReq);
            g_tmxUserResolveReq = 0;
            g_tmxUserResolveAge = 0.0f;
            if (status >= 200 && status < 300 && body != "") {
                int doc = Json::Parse(body);
                if (doc != 0) {
                    string resolved = "";
                    if (Json::GetArrayCount(doc, "Results") > 0) {
                        resolved = TrimSpaces(Text::StripFormatCodes(Json::GetString(doc, "Results.0.Name")));
                    }
                    Json::Release(doc);
                    if (!IsPlaceholderTmxName(resolved) && (!g_tmxUsernameManual || TrimSpaces(g_tmxUsername) == "")) {
                        g_tmxUsername = resolved;
                        SaveSettings();
                        InvalidateSelfCache();
                        print("Resolved TMX username from API for #" + g_lastResolvedTmxUid + ": " + g_tmxUsername);
                    }
                }
            }
        } else if (g_tmxUserResolveAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_tmxUserResolveReq);
            g_tmxUserResolveReq = 0;
            g_tmxUserResolveAge = 0.0f;
        }
    }

    string rawMap = Game::GetMapName();
    string uid = Game::GetMapUid();
    string mapKey = uid + "|" + rawMap;

    if (rawMap != "" && mapKey != g_lastMapKey) {
        g_lastMapKey = mapKey;
        g_curMapName = Text::StripFormatCodes(rawMap);
        g_curMapAuthor = Text::StripFormatCodes(Game::GetMapAuthor());
        g_curMapUid = uid;
        g_curAuthorTime = Game::GetAuthorTime();
        g_restoredGhostsForMap = false;
        g_savedGhosts.resize(0);
        g_prevPbForUpload = Game::GetBestTime();
        g_sawRunningForUpload = false;
        g_finishAwaitPb = false;
        g_finishAwaitTimer = 0.0f;
        g_finishRaceTimeMs = 0;
        g_lastUploadedPbMs = 0;
        StartMapLookup();
    } else if (rawMap == "" && g_lastMapKey != "") {
        g_lastMapKey = "";
        g_curMapName = "";
        g_curMapAuthor = "";
        g_curMapUid = "";
        g_curAuthorTime = 0;
        g_trackId = 0;
        g_trackTitle = "";
        g_entries.resize(0);
        InvalidateSelfCache();
        g_uploadDetectPending = false;
        g_uploadPreReplayIds.resize(0);
        g_savedGhosts.resize(0);
        g_restoredGhostsForMap = false;
        g_hasMoreReplays = false;
        g_pagesLoaded = 0;
        g_lastReplayId = 0;
        g_lastEntryTimeMs = 0;
        CancelPendingRequests();
        Shared::Remove("ume.medal.tmx_wr");
        g_statusText = "Load a map to view its tmnf.exchange leaderboard.";
    }

    // Auto-restore remembered ghosts once the race playground is active on the current map
    if (g_rememberGhosts && !g_restoredGhostsForMap && g_curMapName != "" && Game::IsInRace()) {
        g_restoredGhostsForMap = true;
        RestoreRememberedGhostsForCurrentMap();
    }

    // Download any remembered ghosts missing from disk cache one at a time
    if (g_autoDlReq != 0) {
        g_autoDlAge += dt;
        if (Net::IsDone(g_autoDlReq)) {
            int status = Net::GetStatus(g_autoDlReq);
            string savedPath = Net::GetBody(g_autoDlReq);
            string err = Net::GetError(g_autoDlReq);
            Net::Release(g_autoDlReq);
            g_autoDlReq = 0;
            g_autoDlAge = 0.0f;
            if (status >= 200 && status < 300 && err == "" && savedPath != "" && Game::IsInRace()) {
                Game::AddReplayGhost(savedPath, false);
            }
        } else if (g_autoDlAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_autoDlReq);
            g_autoDlReq = 0;
            g_autoDlAge = 0.0f;
        }
    }
    if (g_autoDlReq == 0 && g_autoRestoreQueue.length() > 0 && Game::IsInRace()) {
        SavedGhostRef@ nextRef = g_autoRestoreQueue[0];
        g_autoRestoreQueue.removeAt(0);
        if (nextRef !is null && nextRef.replayId > 0 && nextRef.cacheFilename != "") {
            string url = "https://tmnf.exchange/recordgbx/" + nextRef.replayId;
            g_autoDlPlayer = nextRef.player;
            g_autoDlReq = Net::DownloadReplayAsync(url, nextRef.cacheFilename);
            g_autoDlAge = 0.0f;
        }
    }

    // Retry timer for transient lookup failures
    if (g_lookupRetryTimer > 0.0f) {
        g_lookupRetryTimer -= dt;
        if (g_lookupRetryTimer <= 0.0f && g_trackId == 0 && g_uidSearchReq == 0 && g_nameSearchReq == 0 && g_curMapName != "") {
            StartNameFallbackSearch();
        }
    }

    // 1. UID lookup response
    if (g_uidSearchReq != 0) {
        g_uidSearchAge += dt;
        if (Net::IsDone(g_uidSearchReq)) {
            int status = Net::GetStatus(g_uidSearchReq);
            string body = Net::GetBody(g_uidSearchReq);
            Net::Release(g_uidSearchReq);
            g_uidSearchReq = 0;
            g_uidSearchAge = 0.0f;

            int foundId = 0;
            string foundName = "";
            if (status >= 200 && status < 300 && body != "") {
                int doc = Json::Parse(body);
                if (doc != 0) {
                    int count = Json::GetArrayCount(doc, "Results");
                    if (count > 0) {
                        foundId = Json::GetInt(doc, "Results.0.TrackId");
                        foundName = Text::StripFormatCodes(Json::GetString(doc, "Results.0.TrackName"));
                    }
                    Json::Release(doc);
                }
            }

            if (foundId > 0) {
                FetchReplaysForTrack(foundId, foundName);
            } else {
                StartNameFallbackSearch();
            }
        } else if (g_uidSearchAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_uidSearchReq);
            g_uidSearchReq = 0;
            g_uidSearchAge = 0.0f;
            StartNameFallbackSearch();
        }
    }

    // 2. Name fallback lookup response
    if (g_nameSearchReq != 0) {
        g_nameSearchAge += dt;
        if (Net::IsDone(g_nameSearchReq)) {
            int status = Net::GetStatus(g_nameSearchReq);
            string body = Net::GetBody(g_nameSearchReq);
            string err = Net::GetError(g_nameSearchReq);
            Net::Release(g_nameSearchReq);
            g_nameSearchReq = 0;
            g_nameSearchAge = 0.0f;

            int bestId = 0;
            string bestName = "";
            int bestScore = -1;

            if (status >= 200 && status < 300 && body != "") {
                int doc = Json::Parse(body);
                if (doc != 0) {
                    int count = Json::GetArrayCount(doc, "Results");
                    for (int i = 0; i < count; i++) {
                        string bp = "Results." + i;
                        int tid = Json::GetInt(doc, bp + ".TrackId");
                        if (tid <= 0) continue;
                        string tname = Text::StripFormatCodes(Json::GetString(doc, bp + ".TrackName"));
                        string tauth = Text::StripFormatCodes(Json::GetString(doc, bp + ".Uploader.Name"));
                        int tat = Json::GetInt(doc, bp + ".AuthorTime");

                        int score = 0;
                        if (g_curAuthorTime > 0 && tat == g_curAuthorTime) score += 100;
                        if (tname == g_curMapName) score += 50;
                        if (g_curMapAuthor != "" && tauth == g_curMapAuthor) score += 30;
                        if (score > bestScore) {
                            bestScore = score;
                            bestId = tid;
                            bestName = tname;
                        }
                    }
                    Json::Release(doc);
                }
            }

            if (bestId > 0) {
                g_lookupRetryCount = 0;
                FetchReplaysForTrack(bestId, bestName);
            } else if ((err != "" || status == 429 || status >= 500) && g_lookupRetryCount < 2) {
                g_lookupRetryCount++;
                g_lookupRetryTimer = 1.5f;
                g_statusText = "TMX lookup busy, retrying (" + g_lookupRetryCount + "/2)...";
            } else if (err != "") {
                g_statusText = "TMX lookup error: " + err;
            } else {
                g_statusText = "Map '" + g_curMapName + "' not found on tmnf.exchange. Enter a Track ID manually.";
            }
        } else if (g_nameSearchAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_nameSearchReq);
            g_nameSearchReq = 0;
            g_nameSearchAge = 0.0f;
            if (g_lookupRetryCount < 2) {
                g_lookupRetryCount++;
                g_lookupRetryTimer = 1.5f;
                g_statusText = "TMX lookup timed out, retrying (" + g_lookupRetryCount + "/2)...";
            } else {
                g_statusText = "TMX lookup timed out. Click Refresh to try again.";
            }
        }
    }

    // 3. Replays page response (parsed incrementally across frames so UI never stalls)
    if (g_replaysReq != 0) {
        g_replaysAge += dt;
        if (Net::IsDone(g_replaysReq)) {
            int status = Net::GetStatus(g_replaysReq);
            string body = Net::GetBody(g_replaysReq);
            string err = Net::GetError(g_replaysReq);
            Net::Release(g_replaysReq);
            g_replaysReq = 0;
            g_replaysAge = 0.0f;

            if (status >= 200 && status < 300 && body != "") {
                int doc = Json::Parse(body);
                if (doc != 0) {
                    if (g_pendingJsonDoc != 0) Json::Release(g_pendingJsonDoc);
                    g_pendingJsonDoc = doc;
                    g_pendingJsonMore = Json::GetBool(doc, "More");
                    g_pendingJsonCount = Json::GetArrayCount(doc, "Results");
                    g_pendingJsonIdx = 0;
                    g_pendingJsonStartCount = int(g_entries.length());
                    g_replaysRetryCount = 0;
                } else {
                    g_hasMoreReplays = false;
                    g_statusText = "Failed to parse TMX leaderboard JSON.";
                }
            } else if ((err != "" || status == 429 || status >= 500) && g_replaysRetryCount < 2) {
                g_replaysRetryCount++;
                g_replaysRetryTimer = 1.5f;
                g_statusText = "TMX rate-limited/busy, retrying (" + g_replaysRetryCount + "/2)...";
            } else {
                g_hasMoreReplays = false;
                g_statusText = "Failed to load replays (HTTP " + status + "): " + err;
            }
        } else if (g_replaysAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_replaysReq);
            g_replaysReq = 0;
            g_replaysAge = 0.0f;
            if (g_replaysRetryCount < 2) {
                g_replaysRetryCount++;
                g_replaysRetryTimer = 1.5f;
                g_statusText = "Leaderboard request timed out, retrying (" + g_replaysRetryCount + "/2)...";
            } else {
                g_hasMoreReplays = false;
                g_statusText = "Leaderboard request timed out. Click Refresh to retry.";
            }
        }
    }

    // Incrementally ingest up to 150 parsed JSON rows per frame so 1,000-row pages never freeze the game
    if (g_pendingJsonDoc != 0) {
        int endIdx = g_pendingJsonIdx + 150;
        if (endIdx > g_pendingJsonCount) endIdx = g_pendingJsonCount;
        for (int i = g_pendingJsonIdx; i < endIdx; i++) {
            string bp = "Results." + i;
            LeaderboardEntry@ e = LeaderboardEntry();
            e.replayId = Json::GetInt(g_pendingJsonDoc, bp + ".ReplayId");
            e.position = Json::GetInt(g_pendingJsonDoc, bp + ".Position") + 1;
            if (e.position <= 0) e.position = g_pendingJsonStartCount + i + 1;
            e.player = Text::StripFormatCodes(Json::GetString(g_pendingJsonDoc, bp + ".User.Name"));
            if (e.player == "") e.player = "Unknown";
            e.playerNorm = NormalizeName(e.player);
            e.timeMs = Json::GetInt(g_pendingJsonDoc, bp + ".ReplayTime");
            e.cacheFilename = "TMX_" + g_trackId + "_R" + e.replayId + "_" + IO::SanitizeFilename(e.player) + ".Replay.Gbx";
            e.expectedPath = Net::GetReplayPath(e.cacheFilename);
            if (e.replayId > 0 && e.timeMs > 0) {
                g_entries.insertLast(e);
                g_lastReplayId = e.replayId;
                g_lastEntryTimeMs = e.timeMs;
            }
        }
        g_pendingJsonIdx = endIdx;
        if (g_pendingJsonIdx >= g_pendingJsonCount) {
            Json::Release(g_pendingJsonDoc);
            g_pendingJsonDoc = 0;
            g_pagesLoaded++;
            g_hasMoreReplays = g_pendingJsonMore && g_pendingJsonCount > 0 && g_pagesLoaded < MAX_PAGES;
            g_nextPageCooldown = 0.25f;

            if (g_pagesLoaded == 1) {
                PublishWrMedal();
            }

            // If we refreshed right after an auto/manual Replay Bridge upload, detect the newly
            // appearing replay at the uploaded PB time so we learn the user's exact TMX username
            // even if the browser extension could not scrape it from the navbar.
            if (g_uploadDetectPending && g_uploadDetectTrackId == g_trackId && g_uploadDetectPbMs > 0) {
                if (!g_hasMoreReplays || g_lastEntryTimeMs > g_uploadDetectPbMs) {
                    int newCount = 0;
                    LeaderboardEntry@ newEntry = null;
                    for (uint ei = 0; ei < g_entries.length(); ei++) {
                        LeaderboardEntry@ cand = g_entries[ei];
                        if (cand.timeMs < g_uploadDetectPbMs) continue;
                        if (cand.timeMs > g_uploadDetectPbMs) break;
                        bool existedBefore = false;
                        for (uint pi = 0; pi < g_uploadPreReplayIds.length(); pi++) {
                            if (g_uploadPreReplayIds[pi] == cand.replayId) {
                                existedBefore = true;
                                break;
                            }
                        }
                        if (!existedBefore) {
                            newCount++;
                            @newEntry = cand;
                        }
                    }
                    if (newCount == 1 && newEntry !is null && !IsPlaceholderTmxName(newEntry.player)) {
                        if (!g_tmxUsernameManual || TrimSpaces(g_tmxUsername) == "") {
                            if (NormalizeName(g_tmxUsername) != newEntry.playerNorm) {
                                g_tmxUsername = newEntry.player;
                                SaveSettings();
                                InvalidateSelfCache();
                                print("Detected TMX username from uploaded replay: " + g_tmxUsername);
                            }
                        }
                    }
                    g_uploadDetectPending = false;
                    g_uploadPreReplayIds.resize(0);
                }
            }

            if (g_entries.length() > 0) {
                g_statusText = "Loaded " + g_entries.length() + (g_hasMoreReplays ? "+" : "") +
                               " records for " + g_trackTitle + " (TMX #" + g_trackId + ").";
            } else {
                g_statusText = "No replays uploaded yet for TMX #" + g_trackId + ".";
            }
        }
    }

    // Retry timer for replays page
    if (g_replaysRetryTimer > 0.0f) {
        g_replaysRetryTimer -= dt;
        if (g_replaysRetryTimer <= 0.0f && g_trackId > 0 && g_replaysReq == 0 && g_pendingJsonDoc == 0) {
            RequestNextReplaysPage();
        }
    }

    // Automatically fetch next page of 1,000 (with polite 250ms throttle) if player's PB is slower than loaded records
    if (g_nextPageCooldown > 0.0f) {
        g_nextPageCooldown -= dt;
    }
    if (g_trackId > 0 && g_replaysReq == 0 && g_pendingJsonDoc == 0 && g_replaysRetryTimer <= 0.0f &&
        g_nextPageCooldown <= 0.0f && g_hasMoreReplays && g_pagesLoaded > 0) {
        int pbMs = Game::GetBestTime();
        if (pbMs > 0 && (pbMs > g_lastEntryTimeMs || (pbMs == g_lastEntryTimeMs && FindSelfEntryIndex() < 0))) {
            RequestNextReplaysPage();
        }
    }

    // 4. Replay .Replay.Gbx download completion (with timeout guard)
    if (g_replayDlReq != 0) {
        g_replayDlAge += dt;
        if (Net::IsDone(g_replayDlReq)) {
            int status = Net::GetStatus(g_replayDlReq);
            string savedPath = Net::GetBody(g_replayDlReq);
            string err = Net::GetError(g_replayDlReq);
            int dlId = g_replayDlId;
            string dlCache = g_replayDlCacheFilename;
            Net::Release(g_replayDlReq);
            g_replayDlReq = 0;
            g_replayDlAge = 0.0f;
            g_replayDlId = 0;
            g_replayDlCacheFilename = "";

            if (status >= 200 && status < 300 && err == "" && savedPath != "") {
                if (g_replayDlWatch) {
                    if (Game::WatchReplay(savedPath)) {
                        g_statusText = "Opening replay for " + g_replayDlPlayer + "...";
                    } else {
                        g_statusText = "Watch failed: " + Game::GetLastLoaderStatus();
                    }
                } else {
                    if (Game::AddReplayGhost(savedPath, true)) {
                        RememberGhostEntry(dlId, dlCache, g_replayDlPlayer);
                        g_statusText = "Spectating " + g_replayDlPlayer + " (press Give Up or Respawn to race).";
                    } else {
                        g_statusText = "Ghost load failed: " + Game::GetLastLoaderStatus();
                    }
                }
            } else {
                g_statusText = "Replay download failed (HTTP " + status + "): " + err;
            }
        } else if (g_replayDlAge > REQ_TIMEOUT_SEC) {
            Net::Release(g_replayDlReq);
            g_replayDlReq = 0;
            g_replayDlAge = 0.0f;
            g_replayDlId = 0;
            g_replayDlCacheFilename = "";
            g_statusText = "Replay download timed out. Click the eye icon to try again.";
        }
    }

    // 5. Replay Bridge completion results & optional auto-upload on new PB
    int curBridgeSeq = Net::BridgeGetResultSeq();
    if (curBridgeSeq != g_lastBridgeSeq) {
        g_lastBridgeSeq = curBridgeSeq;
        g_statusText = Net::BridgeGetLastMessage();
        if (Net::BridgeGetLastResultOk() && Net::BridgeGetLastResultTrackId() == g_trackId && g_trackId > 0) {
            g_postUploadRefreshTimer = 1.5f;
        }
    }
    if (g_postUploadRefreshTimer > 0.0f) {
        g_postUploadRefreshTimer -= dt;
        if (g_postUploadRefreshTimer <= 0.0f && g_trackId > 0 && g_replaysReq == 0 && g_pendingJsonDoc == 0) {
            int targetPb = (g_lastUploadedPbMs > 0) ? g_lastUploadedPbMs : Game::GetBestTime();
            g_uploadPreReplayIds.resize(0);
            if (targetPb > 0) {
                g_uploadDetectPending = true;
                g_uploadDetectTrackId = g_trackId;
                g_uploadDetectPbMs = targetPb;
                for (uint ei = 0; ei < g_entries.length(); ei++) {
                    if (g_entries[ei].timeMs == targetPb) {
                        g_uploadPreReplayIds.insertLast(g_entries[ei].replayId);
                    }
                }
            } else {
                g_uploadDetectPending = false;
            }
            FetchReplaysForTrack(g_trackId, g_trackTitle);
        }
    }

    if (Game::IsInRace() && g_curMapUid != "") {
        int rs = Game::GetRaceState();
        int curPb = Game::GetBestTime();
        if (rs == 1) {
            g_sawRunningForUpload = true;
            g_finishAwaitPb = false;
            g_finishAwaitTimer = 0.0f;
            // Always sync baseline PB while driving so a stale PB from the previous map
            // on map-load never blocks a first finish on a new map.
            g_prevPbForUpload = curPb;
        } else if (rs == 2 && g_sawRunningForUpload) {
            g_sawRunningForUpload = false;
            g_finishAwaitPb = true;
            g_finishAwaitTimer = 0.0f;
            g_finishRaceTimeMs = Game::GetRaceTime();
        }

        if (rs == 2 && g_finishAwaitPb) {
            g_finishAwaitTimer += dt;
            // On a first finish, TMNF may commit Game::GetBestTime() a few frames after
            // raceState switches to 2; wait briefly for curPb > 0, or fall back to finish time.
            int effectivePb = curPb;
            if (effectivePb <= 0 && g_finishAwaitTimer >= 0.35f && g_finishRaceTimeMs > 0) {
                effectivePb = g_finishRaceTimeMs;
            }
            if (effectivePb > 0) {
                g_finishAwaitPb = false;
                bool isInvalid = Game::IsRunInvalidForFinish();
                bool isNewPb = (g_prevPbForUpload <= 0 || effectivePb < g_prevPbForUpload);
                if (!isInvalid && isNewPb) {
                    g_prevPbForUpload = effectivePb;
                    bool bridgeUp = Net::BridgeIsConnected();
                    if (g_autoUploadPb && g_trackId > 0 && bridgeUp && effectivePb != g_lastUploadedPbMs) {
                        // Snapshot job details so auto-upload still succeeds if the player exits the map
                        // right after finishing, and retry until TMNF flushes Autosaves/.Replay.gbx to disk.
                        g_pendingUploadActive = true;
                        g_pendingUploadTrackId = g_trackId;
                        g_pendingUploadUid = g_curMapUid;
                        g_pendingUploadMapName = g_curMapName;
                        g_pendingUploadPbMs = effectivePb;
                        g_pendingUploadElapsed = 0.0f;
                        g_pendingUploadLeftFinish = false;
                        g_pendingUploadPostLeaveTimer = 0.0f;
                        g_pendingUploadRetryTimer = 0.0f;
                        print("New PB (" + effectivePb + "ms) on TMX #" + g_trackId + "; waiting for autosave to flush...");
                    } else if (g_autoUploadPb) {
                        print("Skipped auto-upload for PB " + effectivePb + "ms (trackId=" + g_trackId + ", bridgeConnected=" + (bridgeUp ? 1 : 0) + ", lastUploaded=" + g_lastUploadedPbMs + ")");
                    }
                }
            } else if (g_finishAwaitTimer >= 1.5f) {
                g_finishAwaitPb = false;
            }
        }
    }
    if (g_pendingUploadActive) {
        g_pendingUploadElapsed += dt;
        bool leftFinish = (!Game::IsInRace() || Game::GetRaceState() != 2 || g_curMapUid != g_pendingUploadUid);
        if (leftFinish) {
            g_pendingUploadLeftFinish = true;
            g_pendingUploadPostLeaveTimer += dt;
        }
        bool readyToTry = (g_pendingUploadLeftFinish && g_pendingUploadPostLeaveTimer >= 0.8f) ||
                          (g_pendingUploadElapsed >= 4.0f);
        if (readyToTry) {
            g_pendingUploadRetryTimer -= dt;
            if (g_pendingUploadRetryTimer <= 0.0f) {
                g_pendingUploadRetryTimer = 1.5f;
                if (g_autoUploadPb && g_pendingUploadTrackId > 0 && g_pendingUploadUid != "" &&
                    Net::BridgeIsConnected() && !Net::BridgeHasActiveJob()) {
                    string replayPath = Net::BridgeFindReplayPath(g_pendingUploadUid);
                    if (replayPath != "") {
                        int jobId = Net::BridgeQueueUpload(g_pendingUploadTrackId, g_pendingUploadUid, g_pendingUploadMapName);
                        if (jobId > 0) {
                            if (g_pendingUploadUid == g_curMapUid) {
                                g_lastUploadedPbMs = g_pendingUploadPbMs;
                            }
                            g_statusText = Net::BridgeGetLastMessage();
                            g_pendingUploadActive = false;
                        }
                    }
                }
            }
        }
        if (g_pendingUploadActive && g_pendingUploadElapsed >= 25.0f) {
            print("Auto-upload timed out waiting for .Replay.gbx for " + g_pendingUploadMapName + " (TMX #" + g_pendingUploadTrackId + ").");
            g_pendingUploadActive = false;
        }
    }
}

vec4 RankColor(int pos) {
    if (pos == 1) return vec4(1.00f, 0.84f, 0.18f, 1.0f);
    if (pos == 2) return vec4(0.82f, 0.86f, 0.92f, 1.0f);
    if (pos == 3) return vec4(0.86f, 0.56f, 0.30f, 1.0f);
    return vec4(0.68f, 0.78f, 0.88f, 1.0f);
}

void DrawHudEntryRow(const vec2 &in pos, float hudW, float ry, int displayRank, LeaderboardEntry@ e, const string &in tag) {
    bool ghostOn = IsEntryGhostActive(e);
    bool isDownloading = (g_replayDlReq != 0 && g_replayDlId == e.replayId);
    string rankStr = "#" + displayRank;
    UI::DrawText(vec2(float(int(pos.x + 10.0f)), ry), rankStr, RankColor(displayRank));

    // Eye icon directly next to the player's name (clickable while F3 overlay is open, in menus, or spectating)
    float eyeX = pos.x + 64.0f;
    float eyeY = ry + 7.0f;
    if (UI::HudEyeButton("hudeye_" + tag + "_" + e.replayId, vec2(eyeX, eyeY), 13.0f, ghostOn)) {
        TriggerEntryAction(e, false);
    }

    string nameLbl = e.player;
    if (isDownloading) {
        if (nameLbl.length() > 11) nameLbl = nameLbl.substr(0, 10) + "..";
        nameLbl += " ...";
    } else if (nameLbl.length() > 14) {
        nameLbl = nameLbl.substr(0, 13) + "..";
    }
    vec4 nameCol = ghostOn
        ? vec4(0.30f, 0.96f, 0.55f, 1.0f)
        : (isDownloading ? vec4(1.00f, 0.80f, 0.30f, 1.0f) : vec4(0.92f, 0.95f, 1.0f, 1.0f));
    UI::DrawText(vec2(float(int(pos.x + 78.0f)), ry), nameLbl, nameCol);

    string ts = Text::FormatTimeMs(e.timeMs);
    vec2 tsz = UI::MeasureText(ts);
    UI::DrawText(vec2(float(int(pos.x + hudW - 10.0f - tsz.x)), ry), ts, vec4(0.86f, 0.92f, 1.0f, 1.0f));
}

void DrawHudPbRow(const vec2 &in pos, float hudW, float ry, const string &in rankLabel, int pbMs) {
    UI::DrawRectFilled(vec2(pos.x + 6.0f, ry - 1.0f), vec2(hudW - 12.0f, 18.0f), vec4(0.18f, 0.72f, 0.88f, 0.16f), 4.0f);
    UI::DrawRectFilled(vec2(pos.x + 6.0f, ry + 1.0f), vec2(2.5f, 14.0f), vec4(0.28f, 0.86f, 0.98f, 0.95f), 1.0f);
    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), ry), rankLabel, vec4(0.32f, 0.88f, 1.0f, 1.0f), 14.0f);
    string myName = GetLocalPlayerDisplayName();
    if (myName.length() > 14) myName = myName.substr(0, 13) + "..";
    UI::DrawTextBold(vec2(float(int(pos.x + 78.0f)), ry), myName, vec4(0.34f, 0.94f, 0.64f, 1.0f), 14.0f);
    string pbStr = Text::FormatTimeMs(pbMs);
    vec2 pbSz = UI::MeasureTextBold(pbStr, 14.0f);
    UI::DrawTextBold(vec2(float(int(pos.x + hudW - 12.0f - pbSz.x)), ry), pbStr, vec4(0.34f, 0.94f, 0.64f, 1.0f), 14.0f);
}

void DrawSpectateBanner() {
    if (!Game::IsSpectatingGhost()) return;
    if (Shared::Get("ghostpp.scrubber_active") == "1") return;
    vec2 win = Game::GetWindowSize();
    string ghostName = Text::StripFormatCodes(Game::GetSpectatingGhostName());
    if (ghostName == "") ghostName = "Ghost";
    string line1 = "SPECTATING  " + ghostName;
    string line2 = "Press Give Up or Respawn to start your run";
    vec2 sz1 = UI::MeasureTextBold(line1, 14.5f);
    vec2 sz2 = UI::MeasureTextEx(line2, 13.0f);
    float bw = (sz1.x > sz2.x ? sz1.x : sz2.x) + 38.0f;
    if (bw < 296.0f) bw = 296.0f;
    float bh = 46.0f;
    float bx = float(int((win.x - bw) * 0.5f));
    float by = 22.0f;
    UI::DrawCard(vec2(bx, by), vec2(bw, bh), 0.86f, 8.0f, vec4(0.20f, 0.88f, 0.50f, 0.95f));
    UI::DrawTextBold(vec2(float(int(bx + (bw - sz1.x) * 0.5f)), float(int(by + 7.0f))), line1, vec4(0.28f, 0.94f, 0.58f, 1.0f), 14.5f);
    UI::DrawTextEx(vec2(float(int(bx + (bw - sz2.x) * 0.5f)), float(int(by + 25.0f))), line2, vec4(0.76f, 0.81f, 0.89f, 1.0f), 13.0f);
}

void Render() {
    DrawSpectateBanner();
    if (!g_showHud) return;
    bool editMode = UI::IsHudEditMode();
    bool inRace = Game::IsInRace();
    if (g_showOnlyInRace && !inRace && !editMode) return;

    int maxRows = g_hudRows;
    int actualRows = int(g_entries.length());
    bool preview = (actualRows == 0 && editMode);
    if (actualRows == 0 && !editMode) return;

    int shownTop = preview ? 3 : (actualRows < maxRows ? actualRows : maxRows);
    int pbMs = Game::GetBestTime();
    PlayerStanding st;
    if (!preview && g_showPbSection && pbMs > 0) {
        st = ComputeStanding(pbMs);
    }

    // Decide which surrounding rows (above, you, below) to display below the Top N section
    bool showSurroundingSection = false;
    bool drawAbove = false;
    bool drawSelf = false;
    bool drawBelow = false;
    int extraRows = 0;

    if (preview && g_showPbSection) {
        showSurroundingSection = true;
        extraRows = 3; // preview: above, you, below
    } else if (!preview && g_showPbSection && pbMs > 0) {
        if (st.searching) {
            showSurroundingSection = true;
            drawSelf = true;
            extraRows = 1;
        } else if (st.valid) {
            // Check if player is already inside Top N (or needs surrounding block below separator)
            bool aboveInTop = (st.aboveIdx >= 0 && st.aboveIdx < shownTop);
            bool belowInTop = (st.belowIdx >= 0 && st.belowIdx < shownTop && st.matchedExisting);
            bool selfInTop = (st.matchedExisting && st.matchedIdx >= 0 && st.matchedIdx < shownTop);

            if (!selfInTop || !belowInTop) {
                showSurroundingSection = true;
                if (!selfInTop) {
                    if (st.aboveIdx >= 0 && !aboveInTop) { drawAbove = true; extraRows++; }
                    drawSelf = true; extraRows++;
                    if (st.belowIdx >= 0) { drawBelow = true; extraRows++; }
                } else {
                    // Player is at the bottom edge of Top N (e.g. #5 of Top 5): show #6 right below
                    if (st.belowIdx >= 0 && st.belowIdx >= shownTop) {
                        drawBelow = true;
                        extraRows++;
                    } else {
                        showSurroundingSection = false;
                    }
                }
            }
        }
    }

    float hudW = 296.0f;
    float rowH = 19.0f;
    float headerH = 26.0f;
    float sepBlockH = showSurroundingSection ? 7.0f : 0.0f;
    float hudH = headerH + float(shownTop) * rowH + sepBlockH + float(extraRows) * rowH + 6.0f;

    vec2 win = Game::GetWindowSize();
    vec2 defaultPos = vec2(win.x - hudW - 24.0f, 240.0f);
    if (defaultPos.x < 24.0f) defaultPos.x = 24.0f;
    vec2 pos = UI::HudWidget(HUD_ID, defaultPos, vec2(hudW, hudH));

    UI::DrawCard(pos, vec2(hudW, hudH), g_bgOpacity, 8.0f);
    if (!editMode) {
        UI::HudCaptureMouseRect(pos, vec2(hudW, hudH));
    }

    string titleStr = "LEADERBOARD";
    int activeGhosts = Game::GetAddedGhostCount();
    if (activeGhosts > 0) {
        titleStr += " (" + activeGhosts + "G)";
    }
    UI::DrawTextBold(vec2(float(int(pos.x + 12.0f)), float(int(pos.y + 6.0f))), titleStr, vec4(0.95f, 0.97f, 1.0f, 1.0f), 13.5f);

    bool canClickHud = !editMode;
    if (activeGhosts > 0 && canClickHud) {
        vec2 titleSz = UI::MeasureTextBold(titleStr, 13.5f);
        float clrX = float(int(pos.x + 18.0f + titleSz.x));
        if (UI::HudButtonColored("hud_clear_ghosts", vec2(clrX, float(int(pos.y + 5.0f))), vec2(38.0f, 16.0f), "Clear",
                vec4(0.70f, 0.20f, 0.24f, 0.88f), vec4(1.00f, 0.45f, 0.48f, 0.55f), true)) {
            Game::ClearAddedGhosts();
            ClearRememberedGhostsForCurrentMap();
            g_statusText = "Cleared all added leaderboard ghosts.";
        }
    }

    if (g_trackId > 0) {
        string idTag = "TMX #" + g_trackId;
        vec2 idSz = UI::MeasureTextEx(idTag, 12.5f);
        UI::DrawTextEx(vec2(float(int(pos.x + hudW - 12.0f - idSz.x)), float(int(pos.y + 6.0f))), idTag, vec4(0.56f, 0.61f, 0.69f, 1.0f), 12.5f);
    }

    UI::DrawLine(vec2(pos.x + 10.0f, pos.y + 24.0f), vec2(pos.x + hudW - 10.0f, pos.y + 24.0f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);

    float curY = pos.y + headerH;

    if (preview) {
        array<string> pNames = { "WR_Player", "Runner_Up", "Third_Place" };
        array<int> pTimes = { 23410, 23580, 23790 };
        for (int i = 0; i < 3; i++) {
            float ry = float(int(curY));
            UI::DrawText(vec2(float(int(pos.x + 10.0f)), ry), "#" + (i + 1), RankColor(i + 1));
            UI::HudEyeButton("prev_eye_" + i, vec2(pos.x + 64.0f, ry + 7.0f), 13.0f, i == 0);
            UI::DrawText(vec2(float(int(pos.x + 78.0f)), ry), pNames[i], i == 0 ? vec4(0.30f, 0.96f, 0.55f, 1.0f) : vec4(0.92f, 0.95f, 1.0f, 1.0f));
            string ts = Text::FormatTimeMs(pTimes[i]);
            vec2 tsz = UI::MeasureText(ts);
            UI::DrawText(vec2(float(int(pos.x + hudW - 10.0f - tsz.x)), ry), ts, vec4(0.85f, 0.92f, 1.0f, 1.0f));
            curY += rowH;
        }
        if (showSurroundingSection) {
            UI::DrawLine(vec2(pos.x + 8.0f, curY + 2.0f), vec2(pos.x + hudW - 8.0f, curY + 2.0f), vec4(0.28f, 0.36f, 0.48f, 0.55f), 1.0f);
            curY += sepBlockH;
            UI::DrawText(vec2(float(int(pos.x + 10.0f)), float(int(curY))), "#141", RankColor(141));
            UI::HudEyeButton("prev_above", vec2(pos.x + 64.0f, curY + 7.0f), 13.0f, false);
            UI::DrawText(vec2(float(int(pos.x + 78.0f)), float(int(curY))), "Rival_Above", vec4(0.92f, 0.95f, 1.0f, 1.0f));
            string tA = Text::FormatTimeMs(24480);
            vec2 szA = UI::MeasureText(tA);
            UI::DrawText(vec2(float(int(pos.x + hudW - 10.0f - szA.x)), float(int(curY))), tA, vec4(0.86f, 0.92f, 1.0f, 1.0f));
            curY += rowH;

            DrawHudPbRow(pos, hudW, float(int(curY)), "#142", 24540);
            curY += rowH;

            UI::DrawText(vec2(float(int(pos.x + 10.0f)), float(int(curY))), "#143", RankColor(143));
            UI::HudEyeButton("prev_below", vec2(pos.x + 64.0f, curY + 7.0f), 13.0f, false);
            UI::DrawText(vec2(float(int(pos.x + 78.0f)), float(int(curY))), "Rival_Below", vec4(0.92f, 0.95f, 1.0f, 1.0f));
            string tB = Text::FormatTimeMs(24610);
            vec2 szB = UI::MeasureText(tB);
            UI::DrawText(vec2(float(int(pos.x + hudW - 10.0f - szB.x)), float(int(curY))), tB, vec4(0.86f, 0.92f, 1.0f, 1.0f));
        }
        return;
    }

    // Draw Top N rows
    for (int i = 0; i < shownTop; i++) {
        LeaderboardEntry@ e = g_entries[uint(i)];
        float ry = float(int(curY));
        if (st.valid && st.matchedExisting && st.matchedIdx == i) {
            if (st.displayTimeMs > 0 && st.displayTimeMs < e.timeMs) {
                DrawHudPbRow(pos, hudW, ry, "#" + e.position, st.displayTimeMs);
            } else {
                UI::DrawRectFilled(vec2(pos.x + 6.0f, ry - 1.0f), vec2(hudW - 12.0f, 18.0f), vec4(0.18f, 0.72f, 0.88f, 0.16f), 4.0f);
                DrawHudEntryRow(pos, hudW, ry, e.position, e, "top");
            }
        } else {
            DrawHudEntryRow(pos, hudW, ry, e.position, e, "top");
        }
        curY += rowH;
    }

    // Draw surrounding section (1 above, actual PB rank, 1 below)
    if (showSurroundingSection) {
        UI::DrawLine(vec2(pos.x + 10.0f, curY + 2.0f), vec2(pos.x + hudW - 10.0f, curY + 2.0f), vec4(1.0f, 1.0f, 1.0f, 0.12f), 1.0f);
        curY += sepBlockH;

        if (drawAbove && st.aboveIdx >= 0) {
            DrawHudEntryRow(pos, hudW, float(int(curY)), st.aboveRank, g_entries[uint(st.aboveIdx)], "abv");
            curY += rowH;
        }
        if (drawSelf) {
            string rankLbl = st.searching ? "..." : ("#" + st.rank);
            int shownPbMs = (st.valid && st.displayTimeMs > 0) ? st.displayTimeMs : pbMs;
            DrawHudPbRow(pos, hudW, float(int(curY)), rankLbl, shownPbMs);
            curY += rowH;
        }
        if (drawBelow && st.belowIdx >= 0) {
            DrawHudEntryRow(pos, hudW, float(int(curY)), st.belowRank, g_entries[uint(st.belowIdx)], "blw");
            curY += rowH;
        }
    }
}

void DrawWindowEntryRow(int displayRank, LeaderboardEntry@ e, int pbMs, const string &in scopeTag) {
    bool ghostOn = IsEntryGhostActive(e);
    bool isDownloading = (g_replayDlReq != 0 && g_replayDlId == e.replayId);

    if (UI::EyeToggleButton("##eye_" + scopeTag + "_" + e.replayId, ghostOn)) {
        TriggerEntryAction(e, false);
    }
    UI::SameLine();

    string watchBtn = (isDownloading && g_replayDlWatch) ? "...##w" + scopeTag + e.replayId
                    : ("Watch##w" + scopeTag + e.replayId);
    if (UI::Button(watchBtn)) {
        TriggerEntryAction(e, true);
    }
    UI::SameLine();

    string line = "#" + displayRank + "  " + Text::FormatTimeMs(e.timeMs) + "  " + e.player;
    if (pbMs > 0) {
        line += "  (" + FormatDelta(e.timeMs - pbMs) + " vs PB)";
    }
    if (isDownloading && !g_replayDlWatch) {
        line += "  [loading ghost...]";
    }
    vec4 rowCol = ghostOn ? vec4(0.32f, 0.96f, 0.56f, 1.0f) : RankColor(displayRank);
    UI::TextColored(rowCol, line);
}

void RenderInterface() {
    if (!g_windowOpen) return;

    UI::SetNextWindowSize(vec2(680, 560));
    if (UI::Begin("Leaderboard (tmnf.exchange)", g_windowOpen)) {
        string mapDisplay = (g_curMapName != "") ? g_curMapName : "None";
        if (g_curMapAuthor != "") mapDisplay += " by " + g_curMapAuthor;
        UI::Text("Current Map: " + mapDisplay);

        UI::SetNextItemWidth(110.0f);
        g_manualTrackId = UI::InputText("TMX ID", g_manualTrackId);
        UI::SameLine();
        if (UI::Button("Load ID")) {
            int mid = int(parseInt(g_manualTrackId));
            if (mid > 0) {
                g_uploadDetectPending = false;
                g_uploadPreReplayIds.resize(0);
                FetchReplaysForTrack(mid, g_curMapName != "" ? g_curMapName : ("Track #" + mid));
            }
        }
        UI::SameLine();
        if (UI::Button("Refresh")) {
            if (g_trackId > 0) {
                FetchReplaysForTrack(g_trackId, g_trackTitle);
            } else {
                StartMapLookup();
            }
        }
        if (g_trackId > 0) {
            UI::SameLine();
            if (UI::Button("Open on TMX")) {
                IO::OpenUrl("https://tmnf.exchange/trackshow/" + g_trackId);
            }
        }
        UI::SameLine();
        if (UI::Button("Autosaves Folder")) {
            IO::OpenFolder("autosaves");
        }
        int activeGhosts = Game::GetAddedGhostCount();
        if (activeGhosts > 0) {
            UI::SameLine();
            if (UI::Button("Clear All Ghosts (" + activeGhosts + ")")) {
                Game::ClearAddedGhosts();
                ClearRememberedGhostsForCurrentMap();
                g_statusText = "Cleared all added leaderboard ghosts.";
            }
        }
        if (Game::IsSpectatingGhost()) {
            UI::SameLine();
            if (UI::Button("Start Run Now")) {
                Game::StopSpectatingGhost(true);
            }
        }

        UI::TextColored(vec4(0.62f, 0.86f, 1.0f, 1.0f), g_statusText);
        UI::Separator();

        int pbMs = Game::GetBestTime();
        PlayerStanding st = ComputeStanding(pbMs);

        // Quick "Around Player Position" card (1 above, player, 1 below)
        if (pbMs > 0 && g_entries.length() > 0) {
            string myName = GetLocalPlayerDisplayName();
            if (st.searching) {
                UI::TextColored(vec4(0.45f, 0.86f, 1.0f, 1.0f), "Finding exact rank on tmnf.exchange (" + g_entries.length() + " records scanned)...");
            } else if (st.valid) {
                int shownPbMs = (st.displayTimeMs > 0) ? st.displayTimeMs : pbMs;
                UI::TextColored(vec4(0.42f, 0.90f, 1.0f, 1.0f), myName + ": #" + st.rank + "  (PB: " + Text::FormatTimeMs(shownPbMs) + ")");
                if (g_trackId > 0) {
                    UI::SameLine();
                    string upLbl = Net::BridgeHasActiveJob()
                        ? "Uploading..."
                        : (Net::BridgeIsConnected() ? "Upload PB to TMX" : "Upload Replay on TMX");
                    if (UI::Button(upLbl) && !Net::BridgeHasActiveJob()) {
                        TriggerReplayUpload();
                    }
                }
                if (st.aboveIdx >= 0) {
                    DrawWindowEntryRow(st.aboveRank, g_entries[uint(st.aboveIdx)], shownPbMs, "near_abv");
                }
                UI::TextColored(vec4(0.32f, 0.98f, 0.65f, 1.0f), "       #" + st.rank + "  " + Text::FormatTimeMs(shownPbMs) + "  " + myName + "  (PB)");
                if (st.belowIdx >= 0) {
                    DrawWindowEntryRow(st.belowRank, g_entries[uint(st.belowIdx)], shownPbMs, "near_blw");
                }
            }
            UI::Separator();
        }

        // View toggle: Top 100 vs Around Me
        if (UI::Button(g_listTab == 0 ? "[Top 100]" : "Top 100")) g_listTab = 0;
        UI::SameLine();
        if (UI::Button(g_listTab == 1 ? "[Around Me]" : "Around Me")) g_listTab = 1;
        UI::SameLine();
        UI::TextColored(vec4(0.58f, 0.66f, 0.76f, 1.0f), "Click the eye icon next to any name to toggle their ghost.");

        UI::BeginChild("LeaderboardScroll", vec2(0.0f, 235.0f), true);
        if (g_entries.length() == 0) {
            UI::TextColored(vec4(0.60f, 0.66f, 0.75f, 1.0f), "No leaderboard records loaded.");
        } else if (g_listTab == 1 && st.valid) {
            int centerIdx = st.matchedExisting ? st.matchedIdx : (st.belowIdx >= 0 ? st.belowIdx : int(g_entries.length()) - 1);
            int startIdx = centerIdx - 15;
            if (startIdx < 0) startIdx = 0;
            int endIdx = centerIdx + 15;
            if (endIdx >= int(g_entries.length())) endIdx = int(g_entries.length()) - 1;
            for (int i = startIdx; i <= endIdx; i++) {
                LeaderboardEntry@ e = g_entries[uint(i)];
                DrawWindowEntryRow(e.position, e, pbMs, "around");
            }
        } else {
            int limit = int(g_entries.length());
            if (limit > 100) limit = 100;
            for (int i = 0; i < limit; i++) {
                LeaderboardEntry@ e = g_entries[uint(i)];
                DrawWindowEntryRow(e.position, e, pbMs, "list");
            }
        }
        UI::EndChild();

        if (UI::CollapsingHeader("Replay Bridge (Browser-Session Auto-Upload)")) {
            bool connected = Net::BridgeIsConnected();
            string tmxUser = Net::BridgeGetTmxUser();
            if (connected) {
                string connMsg = "Status: Connected to browser extension";
                if (tmxUser != "") connMsg += "  (TMX: " + tmxUser + ")";
                UI::TextColored(vec4(0.30f, 0.96f, 0.56f, 1.0f), connMsg);
            } else {
                UI::TextColored(vec4(1.00f, 0.78f, 0.30f, 1.0f), "Status: Waiting for browser extension on 127.0.0.1:" + Net::BridgeGetPort());
            }

            bool au = UI::Checkbox("Auto-upload new PBs automatically when connected", g_autoUploadPb);
            if (au != g_autoUploadPb) {
                g_autoUploadPb = au;
                SaveSettings();
            }

            if (UI::Button("Copy Pairing Token")) {
                string tok = Net::BridgeGetToken();
                if (IO::SetClipboardText(tok)) {
                    g_statusText = "Copied Replay Bridge pairing token to clipboard.";
                } else {
                    g_statusText = "Pairing token: " + tok;
                }
            }
            UI::SameLine();
            if (UI::Button("Open Extension Folder")) {
                IO::OpenFolder("extension");
            }
            UI::SameLine();
            if (UI::Button("Sign in on TMNF-X")) {
                IO::OpenUrl("https://tmnf.exchange/");
            }

            if (g_trackId > 0 && pbMs > 0) {
                UI::SameLine();
                if (UI::Button("Upload Now") && !Net::BridgeHasActiveJob()) {
                    TriggerReplayUpload();
                }
            }

            UI::TextColored(vec4(0.60f, 0.68f, 0.78f, 1.0f), "Setup: Load unpacked extension in chrome://extensions (or edge://extensions),");
            UI::TextColored(vec4(0.60f, 0.68f, 0.78f, 1.0f), "sign into tmnf.exchange in your browser, paste the pairing token into the extension.");
        }

        if (UI::CollapsingHeader("HUD & Settings")) {
            bool changed = false;
            bool b = UI::Checkbox("Show Leaderboard HUD", g_showHud);
            if (b != g_showHud) { g_showHud = b; changed = true; }
            b = UI::Checkbox("Only show HUD while driving", g_showOnlyInRace);
            if (b != g_showOnlyInRace) { g_showOnlyInRace = b; changed = true; }
            b = UI::Checkbox("Show my position & neighbors (+/-1) on HUD", g_showPbSection);
            if (b != g_showPbSection) { g_showPbSection = b; changed = true; }
            b = UI::Checkbox("Pin #1 WR to Ultimate Medals Extended", g_pinWrToUme);
            if (b != g_pinWrToUme) { g_pinWrToUme = b; changed = true; PublishWrMedal(); }
            b = UI::Checkbox("Remember enabled ghosts per map", g_rememberGhosts);
            if (b != g_rememberGhosts) {
                g_rememberGhosts = b;
                changed = true;
                if (g_rememberGhosts) {
                    SaveRememberedGhosts();
                }
            }
            int r = UI::SliderInt("Top rows on HUD", g_hudRows, 3, 15);
            if (r != g_hudRows) { g_hudRows = r; changed = true; }
            float op = UI::SliderFloat("HUD opacity", g_bgOpacity, 0.25f, 1.0f);
            if (op != g_bgOpacity) { g_bgOpacity = op; changed = true; }
            UI::SetNextItemWidth(180.0f);
            string editedTmx = UI::InputText("TMX Username", g_tmxUsername);
            if (editedTmx != g_tmxUsername) {
                g_tmxUsername = editedTmx;
                g_tmxUsernameManual = (TrimSpaces(g_tmxUsername) != "");
                InvalidateSelfCache();
                changed = true;
            }
            if (changed) SaveSettings();
            UI::TextColored(vec4(0.60f, 0.68f, 0.78f, 1.0f), "TMX Username matches your tmnf.exchange profile to your local PB (auto-detected via Replay Bridge).");
            UI::TextColored(vec4(0.60f, 0.68f, 0.78f, 1.0f), "Tip: Click eye icons directly on the HUD anytime, or press F4 to drag the HUD.");
        }
    }
    UI::End();
}
