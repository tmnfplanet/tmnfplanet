// ManiaExchange (TMNF Exchange / tmnf.exchange) Browser for TMNFPlanet

bool g_windowOpen = false;
string g_searchName = "";
string g_searchAuthor = "";
string g_searchId = "";
int g_sortIdx = 0; // 0=Latest, 1=Most Awarded, 2=Track Name
const string SETTINGS_PATH = "ManiaExchange/settings.ini";

class TmxTrack {
    int id;
    string name;
    string author;
    int awards;
    int authorTimeMs;
}

array<TmxTrack@> g_results;
int g_activeSearchReq = 0;
int g_activePlayReq = 0;
int g_loadingTrackId = 0;
string g_loadingName = "";
string g_statusText = "Ready. Click Search to browse tmnf.exchange.";
array<string> g_localDownloads;

string TrimCR(const string &in s) {
    if (s.length() > 0 && s.substr(s.length() - 1) == "\r") {
        return s.substr(0, s.length() - 1);
    }
    return s;
}

void SaveSettings() {
    string t = "sort_idx=" + g_sortIdx + "\n";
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
        if (k == "sort_idx" && v >= 0 && v <= 2) g_sortIdx = v;
    }
}

void RefreshLocalDownloads() {
    g_localDownloads.resize(0);
    string listing = IO::ListFiles("tmx");
    if (listing == "") return;
    array<string>@ lines = listing.split("\n");
    for (uint i = 0; i < lines.length(); i++) {
        string f = TrimCR(lines[i]);
        if (f != "") g_localDownloads.insertLast(f);
    }
}

void StartSearch() {
    if (g_activeSearchReq != 0) {
        Net::Release(g_activeSearchReq);
        g_activeSearchReq = 0;
    }

    string fields = "TrackId,TrackName,Uploader.Name,Awards,AuthorTime";
    string url = "https://tmnf.exchange/api/tracks?count=25&fields=" + fields;

    if (g_searchId != "") {
        url += "&id=" + Net::UrlEncode(g_searchId);
    } else {
        if (g_searchName != "") {
            url += "&name=" + Net::UrlEncode(g_searchName);
        }
        if (g_searchAuthor != "") {
            url += "&author=" + Net::UrlEncode(g_searchAuthor);
        }
        if (g_sortIdx == 1) {
            url += "&order1=6"; // Most awarded
        } else if (g_sortIdx == 2) {
            url += "&order1=1"; // Alphabetical
        }
    }

    g_activeSearchReq = Net::GetAsync(url);
    g_statusText = "Searching tmnf.exchange...";
}

void PlayTrack(TmxTrack@ trk) {
    string cleanName = Text::StripFormatCodes(trk.name);
    string filename = trk.id + "_" + cleanName + ".Challenge.Gbx";

    // If already downloaded locally, load straight into TMNF without re-downloading
    string cachedPath = Net::GetTrackCachePath(filename);
    if (cachedPath != "") {
        if (Game::LoadMapNow(cachedPath)) {
            g_statusText = "Loading '" + cleanName + "'...";
        } else {
            g_statusText = "Failed to load '" + cleanName + "': " + Game::GetLastLoaderStatus();
        }
        return;
    }

    if (g_activePlayReq != 0) {
        Net::Release(g_activePlayReq);
        g_activePlayReq = 0;
    }
    string url = "https://tmnf.exchange/trackgbx/" + trk.id;
    g_loadingTrackId = trk.id;
    g_loadingName = cleanName;
    g_activePlayReq = Net::DownloadTrackAsync(url, filename);
    g_statusText = "Downloading & loading '" + cleanName + "' (ID " + trk.id + ")...";
}

void PlayLocalFile(const string &in fileName) {
    string cachedPath = Net::GetTrackCachePath(fileName);
    if (cachedPath != "") {
        if (Game::LoadMapNow(cachedPath)) {
            g_statusText = "Loading '" + fileName + "'...";
        } else {
            g_statusText = "Failed to load '" + fileName + "': " + Game::GetLastLoaderStatus();
        }
    }
}

void Main() {
    LoadSettings();
    RefreshLocalDownloads();
    print("ManiaExchange (TMX) plugin initialized.");
}

void RenderMenu() {
    if (UI::MenuItem("ManiaExchange (TMX) Browser", "", g_windowOpen)) {
        g_windowOpen = !g_windowOpen;
        if (g_windowOpen && g_results.length() == 0 && g_activeSearchReq == 0) {
            StartSearch();
        }
    }
}

void Update(float dt) {
    if (g_activeSearchReq != 0 && Net::IsDone(g_activeSearchReq)) {
        int status = Net::GetStatus(g_activeSearchReq);
        string body = Net::GetBody(g_activeSearchReq);
        string err = Net::GetError(g_activeSearchReq);
        Net::Release(g_activeSearchReq);
        g_activeSearchReq = 0;

        g_results.resize(0);
        if (status >= 200 && status < 300 && body != "") {
            int count = Json::GetArrayCount(body, "Results");
            for (int i = 0; i < count; i++) {
                string basePath = "Results." + i;
                TmxTrack@ t = TmxTrack();
                t.id = Json::GetInt(body, basePath + ".TrackId");
                t.name = Json::GetString(body, basePath + ".TrackName");
                t.author = Json::GetString(body, basePath + ".Uploader.Name");
                t.awards = Json::GetInt(body, basePath + ".Awards");
                t.authorTimeMs = Json::GetInt(body, basePath + ".AuthorTime");
                if (t.id > 0) {
                    g_results.insertLast(t);
                }
            }
            g_statusText = "Found " + g_results.length() + " tracks from tmnf.exchange.";
        } else {
            g_statusText = "Search failed (HTTP " + status + "): " + err;
        }
    }

    if (g_activePlayReq != 0 && Net::IsDone(g_activePlayReq)) {
        int status = Net::GetStatus(g_activePlayReq);
        string savedPath = Net::GetBody(g_activePlayReq);
        string err = Net::GetError(g_activePlayReq);
        Net::Release(g_activePlayReq);
        g_activePlayReq = 0;
        g_loadingTrackId = 0;

        if (status >= 200 && status < 300 && err == "" && savedPath != "") {
            RefreshLocalDownloads();
            if (Game::LoadMapNow(savedPath)) {
                g_statusText = "Loading '" + g_loadingName + "' into TMNF...";
            } else {
                g_statusText = "Downloaded '" + g_loadingName + "', but auto-load failed: " + Game::GetLastLoaderStatus();
            }
        } else {
            g_statusText = "Download failed (HTTP " + status + "): " + err;
        }
    }
}

void RenderInterface() {
    if (!g_windowOpen) return;

    UI::SetNextWindowSize(vec2(720, 520));
    if (UI::Begin("ManiaExchange (tmnf.exchange)", g_windowOpen)) {
        UI::SetNextItemWidth(170.0f);
        g_searchName = UI::InputText("Track Name", g_searchName);
        UI::SameLine();
        UI::SetNextItemWidth(140.0f);
        g_searchAuthor = UI::InputText("Author", g_searchAuthor);
        UI::SameLine();
        UI::SetNextItemWidth(95.0f);
        g_searchId = UI::InputText("Track ID", g_searchId);

        UI::SetNextItemWidth(150.0f);
        int newSort = UI::Combo("Sort By", g_sortIdx, "Latest|Most Awarded|Track Name");
        if (newSort != g_sortIdx) {
            g_sortIdx = newSort;
            SaveSettings();
        }
        UI::SameLine();
        if (UI::Button("Search TMX")) {
            StartSearch();
        }
        UI::SameLine();
        if (UI::Button("Open Downloads Folder")) {
            IO::OpenFolder("tmx");
        }
        UI::SameLine();
        if (UI::Button("Refresh Local")) {
            RefreshLocalDownloads();
        }

        UI::TextColored(vec4(0.65f, 0.85f, 1.0f, 1.0f), g_statusText);
        UI::Separator();

        UI::BeginChild("TmxResultsScroll", vec2(0.0f, 290.0f), true);
        if (g_results.length() == 0) {
            UI::TextColored(vec4(0.60f, 0.66f, 0.75f, 1.0f), "No search results loaded yet.");
        } else {
            for (uint i = 0; i < g_results.length(); i++) {
                TmxTrack@ t = g_results[i];
                string cleanName = Text::StripFormatCodes(t.name);
                string cleanAuthor = Text::StripFormatCodes(t.author);
                string atStr = (t.authorTimeMs > 0) ? Text::FormatTimeMs(t.authorTimeMs) : "--";

                string playLabel = (g_activePlayReq != 0 && g_loadingTrackId == t.id) ? "Loading...##play" + t.id : "Play##play" + t.id;
                if (UI::Button(playLabel)) {
                    PlayTrack(t);
                }
                UI::SameLine();
                if (UI::Button("Web##web" + t.id)) {
                    IO::OpenUrl("https://tmnf.exchange/trackshow/" + t.id);
                }
                UI::SameLine();
                UI::Text("[" + t.id + "] " + cleanName + "  by " + cleanAuthor + "  |  AT: " + atStr + "  |  Awards: " + t.awards);
            }
        }
        UI::EndChild();

        if (UI::CollapsingHeader("Downloaded TMX Maps (" + g_localDownloads.length() + ")")) {
            UI::BeginChild("LocalTmxScroll", vec2(0.0f, 120.0f), true);
            for (uint i = 0; i < g_localDownloads.length(); i++) {
                if (UI::Button("Play##loc" + i)) {
                    PlayLocalFile(g_localDownloads[i]);
                }
                UI::SameLine();
                UI::Text(g_localDownloads[i]);
            }
            UI::EndChild();
        }
    }
    UI::End();
}
