#include "scripting/bindings.h"

#include "game/tmnf_state.h"
#include "net/replay_bridge.h"

#include <Windows.h>
#include <winhttp.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Async WinHTTP Request Manager
// ---------------------------------------------------------------------------
struct HttpRequestState {
    std::atomic<bool> done{false};
    int statusCode = 0;
    std::string body;
    std::string error;
    std::mutex mtx;
};

std::mutex g_reqMapMutex;
std::unordered_map<int, std::shared_ptr<HttpRequestState>> g_requests;
std::atomic<int> g_nextReqId{1};

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

bool PerformWinHttpGet(const std::string& url, int& outStatus, std::string& outData, std::string& outErr) {
    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[2048] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = 2047;

    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        outErr = "Invalid URL";
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"TMNFPlanet/0.1.1",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        outErr = "WinHttpOpen failed";
        return false;
    }

    WinHttpSetTimeouts(hSession, 8000, 8000, 10000, 15000);
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        outErr = "WinHttpConnect failed";
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", pathBuf,
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outErr = "WinHttpOpenRequest failed";
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        outStatus = static_cast<int>(status);

        std::string buf;
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
            if (buf.size() + avail > 16u * 1024u * 1024u) {
                outErr = "Response exceeded 16 MB limit";
                break;
            }
            size_t oldSz = buf.size();
            buf.resize(oldSz + avail);
            DWORD readBytes = 0;
            if (!WinHttpReadData(hRequest, buf.data() + oldSz, avail, &readBytes)) {
                outErr = "WinHttpReadData failed";
                break;
            }
            buf.resize(oldSz + readBytes);
        }
        outData = std::move(buf);
        ok = outErr.empty();
    } else {
        outErr = "HTTP request failed (err=" + std::to_string(GetLastError()) + ")";
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

int Net_GetAsync(const std::string& url) {
    int id = g_nextReqId.fetch_add(1);
    auto st = std::make_shared<HttpRequestState>();
    {
        std::lock_guard<std::mutex> lock(g_reqMapMutex);
        g_requests[id] = st;
    }
    std::thread([st, url]() {
        int status = 0;
        std::string data, err;
        PerformWinHttpGet(url, status, data, err);
        {
            std::lock_guard<std::mutex> lock(st->mtx);
            st->statusCode = status;
            st->body = std::move(data);
            st->error = std::move(err);
        }
        st->done.store(true);
    }).detach();
    return id;
}

std::string SanitizeGbxFileName(const std::string& raw, const std::string& defaultSuffix, const std::string& fallbackBase) {
    std::string safe;
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            safe.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            safe.push_back('_');
        }
    }
    while (!safe.empty() && safe.front() == '.') {
        safe.erase(safe.begin());
    }
    if (safe.find("..") != std::string::npos || safe.empty()) {
        safe = fallbackBase + defaultSuffix;
    }
    if (safe.size() < 4 || (safe.substr(safe.size() - 4) != ".Gbx" && safe.substr(safe.size() - 4) != ".gbx")) {
        safe += defaultSuffix;
    }
    return safe;
}

std::string SanitizeTrackFileName(const std::string& raw) {
    return SanitizeGbxFileName(raw, ".Challenge.Gbx", "track");
}

std::string SanitizeReplayFileName(const std::string& raw) {
    return SanitizeGbxFileName(raw, ".Replay.Gbx", "replay");
}

bool FileHasGbxHeader(const std::filesystem::path& filePath) {
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) return false;
    char hdr[3] = {};
    ifs.read(hdr, 3);
    return ifs.gcount() == 3 && hdr[0] == 'G' && hdr[1] == 'B' && hdr[2] == 'X';
}

std::string Net_GetTrackCachePath(const std::string& filename) {
    std::filesystem::path baseDir = op::TMNFState::Instance().GetTracksDir();
    if (baseDir.empty()) return "";
    std::filesystem::path destFile = baseDir / "Challenges" / "Downloaded" / "TMNFPlanetTMX" / SanitizeTrackFileName(filename);
    std::error_code ec;
    if (std::filesystem::exists(destFile, ec) && std::filesystem::file_size(destFile, ec) >= 16) {
        if (FileHasGbxHeader(destFile)) {
            return destFile.string();
        }
        std::filesystem::remove(destFile, ec);
    }
    return "";
}

std::string Net_GetReplayPath(const std::string& filename) {
    std::filesystem::path baseDir = op::TMNFState::Instance().GetTracksDir();
    if (baseDir.empty()) return "";
    std::filesystem::path destFile = baseDir / "Replays" / "Downloaded" / "TMNFPlanetTMX" / SanitizeReplayFileName(filename);
    return destFile.string();
}

std::string Net_GetReplayCachePath(const std::string& filename) {
    std::filesystem::path baseDir = op::TMNFState::Instance().GetTracksDir();
    if (baseDir.empty()) return "";
    std::filesystem::path destFile = baseDir / "Replays" / "Downloaded" / "TMNFPlanetTMX" / SanitizeReplayFileName(filename);
    std::error_code ec;
    if (std::filesystem::exists(destFile, ec) && std::filesystem::file_size(destFile, ec) >= 16) {
        if (FileHasGbxHeader(destFile)) {
            return destFile.string();
        }
        std::filesystem::remove(destFile, ec);
    }
    return "";
}

int Net_DownloadGbxAsync(const std::string& url, const std::string& subfolder, const std::string& safeName) {
    int id = g_nextReqId.fetch_add(1);
    auto st = std::make_shared<HttpRequestState>();
    {
        std::lock_guard<std::mutex> lock(g_reqMapMutex);
        g_requests[id] = st;
    }
    std::filesystem::path baseDir = op::TMNFState::Instance().GetTracksDir();

    std::thread([st, url, baseDir, subfolder, safeName]() {
        int status = 0;
        std::string data, err;
        if (baseDir.empty()) {
            err = "Could not locate Documents\\TrackMania\\Tracks folder";
        } else if (PerformWinHttpGet(url, status, data, err)) {
            if (status >= 200 && status < 300 && data.size() >= 16 &&
                data[0] == 'G' && data[1] == 'B' && data[2] == 'X') {
                std::filesystem::path destDir = baseDir / subfolder / "Downloaded" / "TMNFPlanetTMX";
                std::error_code ec;
                std::filesystem::create_directories(destDir, ec);
                std::filesystem::path destFile = destDir / safeName;
                std::ofstream ofs(destFile, std::ios::binary | std::ios::trunc);
                if (ofs.is_open()) {
                    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
                    if (ofs.good()) {
                        data = destFile.string();
                    } else {
                        err = "Failed writing GBX file";
                    }
                } else {
                    err = "Could not open destination file for writing";
                }
            } else if (status >= 200 && status < 300) {
                err = "Server returned non-GBX response";
                data.clear();
            } else {
                err = "HTTP status " + std::to_string(status);
                data.clear();
            }
        }
        {
            std::lock_guard<std::mutex> lock(st->mtx);
            st->statusCode = status;
            st->body = std::move(data);
            st->error = std::move(err);
        }
        st->done.store(true);
    }).detach();
    return id;
}

int Net_DownloadTrackAsync(const std::string& url, const std::string& filename) {
    return Net_DownloadGbxAsync(url, "Challenges", SanitizeTrackFileName(filename));
}

int Net_DownloadReplayAsync(const std::string& url, const std::string& filename) {
    return Net_DownloadGbxAsync(url, "Replays", SanitizeReplayFileName(filename));
}

std::shared_ptr<HttpRequestState> FindReq(int id) {
    std::lock_guard<std::mutex> lock(g_reqMapMutex);
    auto it = g_requests.find(id);
    return (it != g_requests.end()) ? it->second : nullptr;
}

bool Net_IsDone(int id) {
    auto st = FindReq(id);
    return !st || st->done.load();
}

int Net_GetStatus(int id) {
    auto st = FindReq(id);
    if (!st) return 0;
    std::lock_guard<std::mutex> lock(st->mtx);
    return st->statusCode;
}

std::string Net_GetBody(int id) {
    auto st = FindReq(id);
    if (!st) return "";
    std::lock_guard<std::mutex> lock(st->mtx);
    return st->body;
}

std::string Net_GetError(int id) {
    auto st = FindReq(id);
    if (!st) return "Invalid request ID";
    std::lock_guard<std::mutex> lock(st->mtx);
    return st->error;
}

void Net_Release(int id) {
    std::lock_guard<std::mutex> lock(g_reqMapMutex);
    g_requests.erase(id);
}

std::string Net_UrlEncode(const std::string& text) {
    std::string out;
    out.reserve(text.size() * 3);
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            char buf[4] = {};
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Minimal Recursive-Descent JSON Reader
// ---------------------------------------------------------------------------
struct JsonVal {
    using Array = std::vector<JsonVal>;
    using Object = std::unordered_map<std::string, JsonVal>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v;
};

struct JsonParser {
    const std::string& s;
    size_t i = 0;

    void SkipWs() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    }

    bool Parse(JsonVal& out) {
        SkipWs();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') return ParseObj(out);
        if (c == '[') return ParseArr(out);
        if (c == '"') {
            std::string str;
            if (!ParseStr(str)) return false;
            out.v = std::move(str);
            return true;
        }
        if (c == 't' && s.compare(i, 4, "true") == 0) { i += 4; out.v = true; return true; }
        if (c == 'f' && s.compare(i, 5, "false") == 0) { i += 5; out.v = false; return true; }
        if (c == 'n' && s.compare(i, 4, "null") == 0) { i += 4; out.v = nullptr; return true; }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = i;
            if (s[i] == '-') ++i;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
                if ((s[i] == '+' || s[i] == '-') && i > start && s[i - 1] != 'e' && s[i - 1] != 'E') break;
                ++i;
            }
            try {
                out.v = std::stod(s.substr(start, i - start));
                return true;
            } catch (...) {
                return false;
            }
        }
        return false;
    }

    bool ParseStr(std::string& out) {
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c == '\\' && i < s.size()) {
                char e = s[i++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                        if (i + 4 <= s.size()) {
                            unsigned int cp = 0;
                            try { cp = std::stoul(s.substr(i, 4), nullptr, 16); } catch (...) {}
                            i += 4;
                            if (cp < 0x80) out.push_back(static_cast<char>(cp));
                            else if (cp < 0x800) {
                                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            } else {
                                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            }
                        }
                        break;
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseArr(JsonVal& out) {
        ++i; // '['
        JsonVal::Array arr;
        SkipWs();
        if (i < s.size() && s[i] == ']') { ++i; out.v = std::move(arr); return true; }
        while (i < s.size()) {
            JsonVal elem;
            if (!Parse(elem)) return false;
            arr.push_back(std::move(elem));
            SkipWs();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == ']') { ++i; out.v = std::move(arr); return true; }
            return false;
        }
        return false;
    }

    bool ParseObj(JsonVal& out) {
        ++i; // '{'
        JsonVal::Object obj;
        SkipWs();
        if (i < s.size() && s[i] == '}') { ++i; out.v = std::move(obj); return true; }
        while (i < s.size()) {
            SkipWs();
            std::string key;
            if (!ParseStr(key)) return false;
            SkipWs();
            if (i >= s.size() || s[i] != ':') return false;
            ++i;
            JsonVal val;
            if (!Parse(val)) return false;
            obj[std::move(key)] = std::move(val);
            SkipWs();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == '}') { ++i; out.v = std::move(obj); return true; }
            return false;
        }
        return false;
    }
};

// Cache the last parsed JSON document so querying fields doesn't re-parse or memcmp huge strings
std::mutex g_jsonCacheMtx;
std::string g_jsonCacheStr;
const char* g_jsonCacheDataPtr = nullptr;
size_t g_jsonCacheSize = 0;
uint64_t g_jsonCacheQuickHash = 0;
JsonVal g_jsonCacheRoot;
bool g_jsonCacheValid = false;

std::unordered_map<int, std::shared_ptr<JsonVal>> g_jsonDocs;
std::atomic<int> g_nextJsonDocId{1};

uint64_t QuickJsonFingerprint(const std::string& s) {
    uint64_t h = 14695981039346656037ULL ^ static_cast<uint64_t>(s.size());
    const size_t n = s.size();
    if (n <= 256) {
        for (size_t i = 0; i < n; ++i) {
            h ^= static_cast<unsigned char>(s[i]);
            h *= 1099511628211ULL;
        }
        return h;
    }
    // Sample prefix, middle, and suffix (192 bytes total) for O(1) cache verification
    for (size_t i = 0; i < 64; ++i) {
        h ^= static_cast<unsigned char>(s[i]);
        h *= 1099511628211ULL;
    }
    size_t mid = n / 2;
    for (size_t i = 0; i < 64; ++i) {
        h ^= static_cast<unsigned char>(s[mid - 32 + i]);
        h *= 1099511628211ULL;
    }
    for (size_t i = n - 64; i < n; ++i) {
        h ^= static_cast<unsigned char>(s[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

const JsonVal* NavigateJsonPath(const JsonVal* root, const std::string& path) {
    if (!root) return nullptr;
    const JsonVal* cur = root;
    if (path.empty()) return cur;

    size_t pos = 0;
    while (pos <= path.size()) {
        size_t dot = path.find('.', pos);
        std::string seg = (dot == std::string::npos) ? path.substr(pos) : path.substr(pos, dot - pos);
        if (!seg.empty()) {
            if (auto* obj = std::get_if<JsonVal::Object>(&cur->v)) {
                auto it = obj->find(seg);
                if (it == obj->end()) return nullptr;
                cur = &it->second;
            } else if (auto* arr = std::get_if<JsonVal::Array>(&cur->v)) {
                try {
                    size_t idx = std::stoul(seg);
                    if (idx >= arr->size()) return nullptr;
                    cur = &(*arr)[idx];
                } catch (...) {
                    return nullptr;
                }
            } else {
                return nullptr;
            }
        }
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return cur;
}

const JsonVal* ResolveJsonPath(const std::string& jsonStr, const std::string& path) {
    uint64_t fp = QuickJsonFingerprint(jsonStr);
    bool fastMatch = (jsonStr.data() == g_jsonCacheDataPtr &&
                      jsonStr.size() == g_jsonCacheSize &&
                      fp == g_jsonCacheQuickHash);
    if (!fastMatch && (jsonStr.size() != g_jsonCacheSize || fp != g_jsonCacheQuickHash || jsonStr != g_jsonCacheStr)) {
        g_jsonCacheStr = jsonStr;
        g_jsonCacheDataPtr = jsonStr.data();
        g_jsonCacheSize = jsonStr.size();
        g_jsonCacheQuickHash = fp;
        g_jsonCacheRoot = JsonVal{};
        JsonParser p{g_jsonCacheStr, 0};
        g_jsonCacheValid = p.Parse(g_jsonCacheRoot);
    } else if (!fastMatch) {
        g_jsonCacheDataPtr = jsonStr.data();
    }
    if (!g_jsonCacheValid) return nullptr;
    return NavigateJsonPath(&g_jsonCacheRoot, path);
}

int Json_ExtractArrayCount(const JsonVal* v) {
    if (!v) return 0;
    if (auto* arr = std::get_if<JsonVal::Array>(&v->v)) {
        return static_cast<int>(arr->size());
    }
    return 0;
}

std::string Json_ExtractString(const JsonVal* v) {
    if (!v) return "";
    if (auto* str = std::get_if<std::string>(&v->v)) return *str;
    if (auto* num = std::get_if<double>(&v->v)) {
        if (*num == static_cast<double>(static_cast<int64_t>(*num))) {
            return std::to_string(static_cast<int64_t>(*num));
        }
        return std::to_string(*num);
    }
    if (auto* b = std::get_if<bool>(&v->v)) return *b ? "true" : "false";
    return "";
}

int Json_ExtractInt(const JsonVal* v) {
    if (!v) return 0;
    if (auto* num = std::get_if<double>(&v->v)) return static_cast<int>(*num);
    if (auto* b = std::get_if<bool>(&v->v)) return *b ? 1 : 0;
    if (auto* str = std::get_if<std::string>(&v->v)) {
        try { return std::stoi(*str); } catch (...) { return 0; }
    }
    return 0;
}

bool Json_ExtractBool(const JsonVal* v) {
    if (!v) return false;
    if (auto* b = std::get_if<bool>(&v->v)) return *b;
    if (auto* num = std::get_if<double>(&v->v)) return (*num != 0.0);
    return false;
}

int Json_ParseDoc(const std::string& jsonStr) {
    auto doc = std::make_shared<JsonVal>();
    JsonParser p{jsonStr, 0};
    if (!p.Parse(*doc)) return 0;
    int id = g_nextJsonDocId.fetch_add(1);
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    g_jsonDocs[id] = std::move(doc);
    return id;
}

void Json_ReleaseDoc(int docId) {
    if (docId <= 0) return;
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    g_jsonDocs.erase(docId);
}

int Json_GetArrayCountDoc(int docId, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    auto it = g_jsonDocs.find(docId);
    if (it == g_jsonDocs.end()) return 0;
    return Json_ExtractArrayCount(NavigateJsonPath(it->second.get(), path));
}

std::string Json_GetStringDoc(int docId, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    auto it = g_jsonDocs.find(docId);
    if (it == g_jsonDocs.end()) return "";
    return Json_ExtractString(NavigateJsonPath(it->second.get(), path));
}

int Json_GetIntDoc(int docId, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    auto it = g_jsonDocs.find(docId);
    if (it == g_jsonDocs.end()) return 0;
    return Json_ExtractInt(NavigateJsonPath(it->second.get(), path));
}

bool Json_GetBoolDoc(int docId, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    auto it = g_jsonDocs.find(docId);
    if (it == g_jsonDocs.end()) return false;
    return Json_ExtractBool(NavigateJsonPath(it->second.get(), path));
}

int Json_GetArrayCount(const std::string& jsonStr, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    return Json_ExtractArrayCount(ResolveJsonPath(jsonStr, path));
}

std::string Json_GetString(const std::string& jsonStr, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    return Json_ExtractString(ResolveJsonPath(jsonStr, path));
}

int Json_GetInt(const std::string& jsonStr, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    return Json_ExtractInt(ResolveJsonPath(jsonStr, path));
}

bool Json_GetBool(const std::string& jsonStr, const std::string& path) {
    std::lock_guard<std::mutex> lock(g_jsonCacheMtx);
    return Json_ExtractBool(ResolveJsonPath(jsonStr, path));
}

bool Net_BridgeIsRunning() {
    return op::ReplayBridge::Instance().IsRunning();
}

bool Net_BridgeIsConnected() {
    return op::ReplayBridge::Instance().IsExtensionConnected();
}

std::string Net_BridgeGetToken() {
    return op::ReplayBridge::Instance().GetPairingToken();
}

std::string Net_BridgeGetTmxUser() {
    return op::ReplayBridge::Instance().GetTmxUser();
}

int Net_BridgeGetPort() {
    return static_cast<int>(op::ReplayBridge::Instance().GetPort());
}

int Net_BridgeQueueUpload(int trackId, const std::string& mapUid, const std::string& mapName) {
    return op::ReplayBridge::Instance().QueueUpload(trackId, mapUid, mapName);
}

bool Net_BridgeHasActiveJob() {
    return op::ReplayBridge::Instance().HasActiveJob();
}

int Net_BridgeGetResultSeq() {
    return op::ReplayBridge::Instance().GetResultSeq();
}

bool Net_BridgeGetLastResultOk() {
    return op::ReplayBridge::Instance().GetLastResultOk();
}

bool Net_BridgeGetLastResultNeedsLogin() {
    return op::ReplayBridge::Instance().GetLastResultNeedsLogin();
}

int Net_BridgeGetLastResultTrackId() {
    return op::ReplayBridge::Instance().GetLastResultTrackId();
}

std::string Net_BridgeGetLastMessage() {
    return op::ReplayBridge::Instance().GetLastMessage();
}

std::string Net_BridgeFindReplayPath(const std::string& mapUid) {
    auto info = op::ReplayBridge::Instance().FindReplayForMapUid(mapUid);
    return info.found ? info.fullPath.string() : "";
}

} // namespace

namespace op::script {

void RegisterNetBindings(asIScriptEngine* engine) {
    engine->SetDefaultNamespace("Net");
    engine->RegisterGlobalFunction("int GetAsync(const string &in)", asFUNCTION(Net_GetAsync), asCALL_CDECL);
    engine->RegisterGlobalFunction("int DownloadTrackAsync(const string &in, const string &in)", asFUNCTION(Net_DownloadTrackAsync), asCALL_CDECL);
    engine->RegisterGlobalFunction("int DownloadReplayAsync(const string &in, const string &in)", asFUNCTION(Net_DownloadReplayAsync), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetTrackCachePath(const string &in)", asFUNCTION(Net_GetTrackCachePath), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetReplayPath(const string &in)", asFUNCTION(Net_GetReplayPath), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetReplayCachePath(const string &in)", asFUNCTION(Net_GetReplayCachePath), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool IsDone(int)", asFUNCTION(Net_IsDone), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetStatus(int)", asFUNCTION(Net_GetStatus), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetBody(int)", asFUNCTION(Net_GetBody), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetError(int)", asFUNCTION(Net_GetError), asCALL_CDECL);
    engine->RegisterGlobalFunction("void Release(int)", asFUNCTION(Net_Release), asCALL_CDECL);
    engine->RegisterGlobalFunction("string UrlEncode(const string &in)", asFUNCTION(Net_UrlEncode), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BridgeIsRunning()", asFUNCTION(Net_BridgeIsRunning), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BridgeIsConnected()", asFUNCTION(Net_BridgeIsConnected), asCALL_CDECL);
    engine->RegisterGlobalFunction("string BridgeGetToken()", asFUNCTION(Net_BridgeGetToken), asCALL_CDECL);
    engine->RegisterGlobalFunction("string BridgeGetTmxUser()", asFUNCTION(Net_BridgeGetTmxUser), asCALL_CDECL);
    engine->RegisterGlobalFunction("int BridgeGetPort()", asFUNCTION(Net_BridgeGetPort), asCALL_CDECL);
    engine->RegisterGlobalFunction("int BridgeQueueUpload(int, const string &in, const string &in)", asFUNCTION(Net_BridgeQueueUpload), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BridgeHasActiveJob()", asFUNCTION(Net_BridgeHasActiveJob), asCALL_CDECL);
    engine->RegisterGlobalFunction("int BridgeGetResultSeq()", asFUNCTION(Net_BridgeGetResultSeq), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BridgeGetLastResultOk()", asFUNCTION(Net_BridgeGetLastResultOk), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool BridgeGetLastResultNeedsLogin()", asFUNCTION(Net_BridgeGetLastResultNeedsLogin), asCALL_CDECL);
    engine->RegisterGlobalFunction("int BridgeGetLastResultTrackId()", asFUNCTION(Net_BridgeGetLastResultTrackId), asCALL_CDECL);
    engine->RegisterGlobalFunction("string BridgeGetLastMessage()", asFUNCTION(Net_BridgeGetLastMessage), asCALL_CDECL);
    engine->RegisterGlobalFunction("string BridgeFindReplayPath(const string &in)", asFUNCTION(Net_BridgeFindReplayPath), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    engine->SetDefaultNamespace("Json");
    engine->RegisterGlobalFunction("int Parse(const string &in)", asFUNCTION(Json_ParseDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("void Release(int)", asFUNCTION(Json_ReleaseDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetArrayCount(int, const string &in = \"\")", asFUNCTION(Json_GetArrayCountDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetString(int, const string &in)", asFUNCTION(Json_GetStringDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetInt(int, const string &in)", asFUNCTION(Json_GetIntDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool GetBool(int, const string &in)", asFUNCTION(Json_GetBoolDoc), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetArrayCount(const string &in, const string &in = \"\")", asFUNCTION(Json_GetArrayCount), asCALL_CDECL);
    engine->RegisterGlobalFunction("string GetString(const string &in, const string &in)", asFUNCTION(Json_GetString), asCALL_CDECL);
    engine->RegisterGlobalFunction("int GetInt(const string &in, const string &in)", asFUNCTION(Json_GetInt), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool GetBool(const string &in, const string &in)", asFUNCTION(Json_GetBool), asCALL_CDECL);
    engine->SetDefaultNamespace("");
}

} // namespace op::script
