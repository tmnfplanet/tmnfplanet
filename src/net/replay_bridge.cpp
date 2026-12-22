#include "net/replay_bridge.h"

#include "core/logger.h"
#include "core/paths.h"
#include "game/tmnf_state.h"

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace op {

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string TrimWhitespace(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

bool ConstantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

bool ExtractXmlAttr(const std::string& xml, const std::string& tagPrefix, const std::string& attrName, std::string& outVal) {
    size_t tagPos = xml.find(tagPrefix);
    if (tagPos == std::string::npos) return false;
    size_t tagEnd = xml.find('>', tagPos);
    if (tagEnd == std::string::npos) return false;
    std::string key = attrName + "=\"";
    size_t pos = xml.find(key, tagPos);
    if (pos == std::string::npos || pos >= tagEnd) return false;
    pos += key.size();
    size_t qEnd = xml.find('"', pos);
    if (qEnd == std::string::npos || qEnd > tagEnd) return false;
    outVal = xml.substr(pos, qEnd - pos);
    return true;
}

bool ParseReplayHeader(const std::filesystem::path& path, std::string& outUid, int32_t& outBestMs, bool& outValidable) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::string buf(16384, '\0');
    ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
    std::streamsize n = ifs.gcount();
    if (n < 32) return false;
    if (buf[0] != 'G' || buf[1] != 'B' || buf[2] != 'X') return false;
    buf.resize(static_cast<size_t>(n));

    size_t hdrStart = buf.find("<header");
    if (hdrStart == std::string::npos) return false;
    size_t hdrEnd = buf.find("</header>", hdrStart);
    if (hdrEnd == std::string::npos) return false;
    std::string hdr = buf.substr(hdrStart, (hdrEnd + 9) - hdrStart);

    if (!ExtractXmlAttr(hdr, "<challenge ", "uid", outUid) &&
        !ExtractXmlAttr(hdr, "<map ", "uid", outUid)) {
        return false;
    }

    outBestMs = 0;
    std::string bestStr;
    if (ExtractXmlAttr(hdr, "<times ", "best", bestStr)) {
        try {
            outBestMs = std::stoi(bestStr);
        } catch (...) {
            outBestMs = 0;
        }
    }

    outValidable = true;
    std::string valStr;
    if (ExtractXmlAttr(hdr, "<times ", "validable", valStr)) {
        outValidable = (valStr != "0");
    }
    return true;
}

bool EndsWithReplayGbx(const std::filesystem::path& p) {
    std::string fn = ToLowerAscii(p.filename().string());
    const std::string suffix = ".replay.gbx";
    return fn.size() > suffix.size() &&
           fn.compare(fn.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Simple JSON string/bool extractor for small extension result payloads
bool ExtractJsonBoolField(const std::string& body, const std::string& key, bool defaultVal) {
    std::string needle = "\"" + key + "\"";
    size_t pos = body.find(needle);
    if (pos == std::string::npos) return defaultVal;
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return defaultVal;
    ++pos;
    while (pos < body.size() && std::isspace(static_cast<unsigned char>(body[pos]))) ++pos;
    if (body.compare(pos, 4, "true") == 0) return true;
    if (body.compare(pos, 5, "false") == 0) return false;
    return defaultVal;
}

std::string ExtractJsonStringField(const std::string& body, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = body.find(needle);
    if (pos == std::string::npos) return "";
    pos = body.find(':', pos + needle.size());
    if (pos == std::string::npos) return "";
    ++pos;
    while (pos < body.size() && std::isspace(static_cast<unsigned char>(body[pos]))) ++pos;
    if (pos >= body.size() || body[pos] != '"') return "";
    ++pos;
    std::string out;
    while (pos < body.size()) {
        char c = body[pos++];
        if (c == '"') break;
        if (c == '\\' && pos < body.size()) {
            char esc = body[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = send(s, data + sent, static_cast<int>(len - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

void SendHttpResponse(
    SOCKET s,
    int statusCode,
    const char* statusText,
    const char* contentType,
    const void* body,
    size_t bodyLen,
    const std::string& allowOrigin
) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << statusCode << " " << statusText << "\r\n";
    oss << "Content-Type: " << contentType << "\r\n";
    oss << "Content-Length: " << bodyLen << "\r\n";
    oss << "Cache-Control: no-store\r\n";
    if (!allowOrigin.empty()) {
        oss << "Access-Control-Allow-Origin: " << allowOrigin << "\r\n";
        oss << "Access-Control-Allow-Headers: X-Bridge-Token, X-Tmx-User, Content-Type\r\n";
        oss << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
    }
    oss << "Connection: close\r\n\r\n";
    std::string hdr = oss.str();
    if (!SendAll(s, hdr.data(), hdr.size())) return;
    if (body && bodyLen > 0) {
        SendAll(s, static_cast<const char*>(body), bodyLen);
    }
}

bool IsAllowedOrigin(const std::string& origin) {
    if (origin.empty()) return true;
    std::string low = ToLowerAscii(origin);
    if (low.rfind("chrome-extension://", 0) == 0) return true;
    if (low.rfind("moz-extension://", 0) == 0) return true;
    if (low.rfind("extension://", 0) == 0) return true;
    return false;
}

} // namespace

ReplayBridge& ReplayBridge::Instance() {
    static ReplayBridge instance;
    return instance;
}

void ReplayBridge::LoadOrGenerateToken() {
    std::filesystem::path tokenFile = Paths::PluginDataDir() / "Leaderboard" / "bridge_token.txt";
    std::string loaded;
    {
        std::ifstream ifs(tokenFile, std::ios::binary);
        if (ifs.is_open()) {
            std::getline(ifs, loaded);
            loaded = TrimWhitespace(loaded);
        }
    }

    if (loaded.size() >= 16) {
        std::lock_guard<std::mutex> lock(mtx_);
        token_ = loaded;
        return;
    }

    uint8_t rnd[16] = {};
    if (BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        // Fallback entropy if BCrypt fails
        LARGE_INTEGER pc{};
        QueryPerformanceCounter(&pc);
        uint64_t seed = static_cast<uint64_t>(pc.QuadPart) ^ (static_cast<uint64_t>(GetCurrentProcessId()) << 32);
        for (int i = 0; i < 16; ++i) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            rnd[i] = static_cast<uint8_t>((seed >> 32) & 0xFF);
        }
    }

    static const char* kHex = "0123456789abcdef";
    std::string gen;
    gen.reserve(32);
    for (int i = 0; i < 16; ++i) {
        gen.push_back(kHex[(rnd[i] >> 4) & 0xF]);
        gen.push_back(kHex[rnd[i] & 0xF]);
    }

    std::error_code ec;
    std::filesystem::create_directories(tokenFile.parent_path(), ec);
    std::ofstream ofs(tokenFile, std::ios::binary | std::ios::trunc);
    if (ofs.is_open()) {
        ofs << gen << "\n";
    }

    std::lock_guard<std::mutex> lock(mtx_);
    token_ = gen;
}

bool ReplayBridge::Start() {
    if (running_.load()) return true;

    LoadOrGenerateToken();

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        Logger::Instance().Warn("ReplayBridge", "WSAStartup failed.");
        return false;
    }

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        Logger::Instance().Warn("ReplayBridge", "Failed to create listen socket.");
        WSACleanup();
        return false;
    }

    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(kDefaultPort);

    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
        listen(s, 8) == SOCKET_ERROR) {
        Logger::Instance().Warn("ReplayBridge", "Failed to bind 127.0.0.1:" + std::to_string(kDefaultPort));
        closesocket(s);
        WSACleanup();
        return false;
    }

    listenSock_ = static_cast<uintptr_t>(s);
    stopRequested_.store(false);
    running_.store(true);
    serverThread_ = CreateThread(nullptr, 0, &ReplayBridge::ServerThreadProc, this, 0, nullptr);
    if (!serverThread_) {
        running_.store(false);
        closesocket(s);
        listenSock_ = static_cast<uintptr_t>(INVALID_SOCKET);
        WSACleanup();
        return false;
    }

    Logger::Instance().Info("ReplayBridge", "Listening on 127.0.0.1:" + std::to_string(kDefaultPort));
    return true;
}

void ReplayBridge::Shutdown() {
    if (!running_.exchange(false)) return;
    stopRequested_.store(true);

    if (listenSock_ != static_cast<uintptr_t>(INVALID_SOCKET)) {
        closesocket(static_cast<SOCKET>(listenSock_));
        listenSock_ = static_cast<uintptr_t>(INVALID_SOCKET);
    }

    if (serverThread_) {
        WaitForSingleObject(static_cast<HANDLE>(serverThread_), 2000);
        CloseHandle(static_cast<HANDLE>(serverThread_));
        serverThread_ = nullptr;
    }

    WSACleanup();
}

bool ReplayBridge::IsExtensionConnected() const {
    std::lock_guard<std::mutex> lock(mtx_);
    if (!hasEverPinged_) return false;
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - lastPingTime_
    ).count();
    return elapsed <= 10;
}

std::string ReplayBridge::GetPairingToken() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return token_;
}

std::string ReplayBridge::GetTmxUser() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return tmxUser_;
}

FoundReplayInfo ReplayBridge::FindReplayForMapUid(const std::string& mapUid) const {
    FoundReplayInfo best{};
    if (mapUid.empty()) return best;

    const auto& tracks = TMNFState::Instance().GetTracksDir();
    if (tracks.empty()) return best;

    std::vector<std::filesystem::path> dirs;
    dirs.push_back(tracks / "Replays" / "Autosaves");
    dirs.push_back(tracks / "Replays" / "My Replays");

    std::filesystem::file_time_type bestMtime{};
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;

        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            if (!EndsWithReplayGbx(entry.path())) continue;

            std::string uid;
            int32_t bestMs = 0;
            bool validable = true;
            if (!ParseReplayHeader(entry.path(), uid, bestMs, validable)) continue;
            if (uid != mapUid) continue;

            auto mtime = entry.last_write_time(ec);
            bool take = false;
            if (!best.found) {
                take = true;
            } else if (validable && !best.validable) {
                take = true;
            } else if (validable == best.validable) {
                if (bestMs > 0 && (best.timeMs <= 0 || bestMs < best.timeMs)) {
                    take = true;
                } else if (bestMs == best.timeMs && mtime > bestMtime) {
                    take = true;
                }
            }

            if (take) {
                best.found = true;
                best.fullPath = entry.path();
                best.filename = entry.path().filename().string();
                best.timeMs = bestMs;
                best.validable = validable;
                bestMtime = mtime;
            }
        }
        // Prefer Autosaves if a valid replay was found there
        if (best.found) break;
    }

    return best;
}

int ReplayBridge::QueueUpload(int trackId, const std::string& mapUid, const std::string& mapName) {
    if (trackId <= 0 || mapUid.empty()) {
        std::lock_guard<std::mutex> lock(mtx_);
        lastResultOk_ = false;
        lastResultNeedsLogin_ = false;
        lastResultTrackId_ = trackId;
        lastMessage_ = "Missing Track ID or Map UID.";
        ++resultSeq_;
        return 0;
    }

    FoundReplayInfo found = FindReplayForMapUid(mapUid);
    if (!found.found) {
        std::lock_guard<std::mutex> lock(mtx_);
        lastResultOk_ = false;
        lastResultNeedsLogin_ = false;
        lastResultTrackId_ = trackId;
        lastMessage_ = "No matching .Replay.gbx found in Replays/Autosaves for this map.";
        ++resultSeq_;
        return 0;
    }

    std::ifstream ifs(found.fullPath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        std::lock_guard<std::mutex> lock(mtx_);
        lastResultOk_ = false;
        lastResultNeedsLogin_ = false;
        lastResultTrackId_ = trackId;
        lastMessage_ = "Failed to open replay file: " + found.filename;
        ++resultSeq_;
        return 0;
    }
    std::streamsize sz = ifs.tellg();
    if (sz <= 0 || sz > 16 * 1024 * 1024) {
        std::lock_guard<std::mutex> lock(mtx_);
        lastResultOk_ = false;
        lastResultNeedsLogin_ = false;
        lastResultTrackId_ = trackId;
        lastMessage_ = "Replay file is empty or too large.";
        ++resultSeq_;
        return 0;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), sz)) {
        std::lock_guard<std::mutex> lock(mtx_);
        lastResultOk_ = false;
        lastResultNeedsLogin_ = false;
        lastResultTrackId_ = trackId;
        lastMessage_ = "Failed to read replay file bytes.";
        ++resultSeq_;
        return 0;
    }

    std::lock_guard<std::mutex> lock(mtx_);
    BridgeJob job;
    job.id = nextJobId_++;
    job.trackId = trackId;
    job.mapUid = mapUid;
    job.mapName = mapName;
    job.filename = found.filename;
    job.timeMs = found.timeMs;
    job.bytes = std::move(bytes);
    job.dispatched = false;
    job.createdAt = std::chrono::steady_clock::now();

    activeJob_ = std::move(job);
    hasJob_ = true;
    lastMessage_ = "Sending " + activeJob_.filename + " to browser extension...";
    Logger::Instance().Info(
        "ReplayBridge",
        "Queued upload job #" + std::to_string(activeJob_.id) + " for TMX #" +
        std::to_string(trackId) + " (" + activeJob_.filename + ", " +
        std::to_string(activeJob_.bytes.size()) + " bytes)"
    );
    return activeJob_.id;
}

bool ReplayBridge::HasActiveJob() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return hasJob_;
}

int ReplayBridge::GetResultSeq() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return resultSeq_;
}

bool ReplayBridge::GetLastResultOk() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return lastResultOk_;
}

bool ReplayBridge::GetLastResultNeedsLogin() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return lastResultNeedsLogin_;
}

int ReplayBridge::GetLastResultTrackId() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return lastResultTrackId_;
}

std::string ReplayBridge::GetLastMessage() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return lastMessage_;
}

unsigned long __stdcall ReplayBridge::ServerThreadProc(void* param) {
    auto* self = static_cast<ReplayBridge*>(param);
    self->ServerLoop();
    return 0;
}

void ReplayBridge::ServerLoop() {
    while (!stopRequested_.load()) {
        SOCKET ls = static_cast<SOCKET>(listenSock_);
        if (ls == INVALID_SOCKET) break;

        // Expire stalled jobs after 45s so UI never hangs
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (hasJob_) {
                auto age = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::steady_clock::now() - activeJob_.createdAt
                ).count();
                if (age > 45) {
                    lastResultOk_ = false;
                    lastResultNeedsLogin_ = false;
                    lastResultTrackId_ = activeJob_.trackId;
                    lastMessage_ = "Replay Bridge upload timed out. Make sure Chrome/Edge extension is enabled.";
                    hasJob_ = false;
                    ++resultSeq_;
                }
            }
        }

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(ls, &readSet);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 150000;

        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready <= 0) continue;

        sockaddr_in clientAddr{};
        int clientLen = sizeof(clientAddr);
        SOCKET cs = accept(ls, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (cs == INVALID_SOCKET) continue;

        DWORD timeoutMs = 3000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
        setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

        HandleClientSocket(static_cast<uintptr_t>(cs));
        closesocket(cs);
    }
}

void ReplayBridge::HandleClientSocket(uintptr_t clientSock) {
    SOCKET cs = static_cast<SOCKET>(clientSock);

    std::string req;
    req.reserve(2048);
    char buf[2048];
    size_t headerEnd = std::string::npos;
    size_t contentLength = 0;

    while (req.size() < 65536) {
        int n = recv(cs, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        if (headerEnd == std::string::npos) {
            headerEnd = req.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string hdrLower = ToLowerAscii(req.substr(0, headerEnd));
                size_t clPos = hdrLower.find("content-length:");
                if (clPos != std::string::npos) {
                    size_t lineEnd = hdrLower.find("\r\n", clPos);
                    std::string clStr = TrimWhitespace(hdrLower.substr(clPos + 15, lineEnd - (clPos + 15)));
                    try {
                        contentLength = static_cast<size_t>(std::stoul(clStr));
                    } catch (...) {
                        contentLength = 0;
                    }
                }
                if (req.size() >= headerEnd + 4 + contentLength) break;
            }
        } else if (req.size() >= headerEnd + 4 + contentLength) {
            break;
        }
    }

    if (headerEnd == std::string::npos) {
        return;
    }

    std::string headerPart = req.substr(0, headerEnd);
    std::string bodyPart = (headerEnd + 4 < req.size()) ? req.substr(headerEnd + 4) : "";

    // Parse request line
    size_t firstLineEnd = headerPart.find("\r\n");
    std::string reqLine = (firstLineEnd == std::string::npos) ? headerPart : headerPart.substr(0, firstLineEnd);
    std::istringstream rls(reqLine);
    std::string method, path;
    rls >> method >> path;

    // Strip query string from path
    size_t qPos = path.find('?');
    if (qPos != std::string::npos) {
        path = path.substr(0, qPos);
    }

    // Parse relevant headers
    std::string origin;
    std::string bridgeToken;
    std::string tmxUserHdr;
    if (firstLineEnd != std::string::npos) {
        size_t pos = firstLineEnd + 2;
        while (pos < headerPart.size()) {
            size_t next = headerPart.find("\r\n", pos);
            std::string line = (next == std::string::npos)
                ? headerPart.substr(pos)
                : headerPart.substr(pos, next - pos);
            size_t colon = line.find(':');
            if (colon != std::string::npos) {
                std::string k = ToLowerAscii(TrimWhitespace(line.substr(0, colon)));
                std::string v = TrimWhitespace(line.substr(colon + 1));
                if (k == "origin") origin = v;
                else if (k == "x-bridge-token") bridgeToken = v;
                else if (k == "x-tmx-user") tmxUserHdr = v;
            }
            if (next == std::string::npos) break;
            pos = next + 2;
        }
    }

    if (!IsAllowedOrigin(origin)) {
        const char* err = "{\"ok\":false,\"error\":\"Origin not allowed\"}";
        SendHttpResponse(cs, 403, "Forbidden", "application/json", err, std::strlen(err), "");
        return;
    }

    std::string allowOrigin = origin.empty() ? "*" : origin;

    if (method == "OPTIONS") {
        SendHttpResponse(cs, 204, "No Content", "text/plain", "", 0, allowOrigin);
        return;
    }

    std::string expectedToken;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        expectedToken = token_;
    }

    if (!ConstantTimeEquals(bridgeToken, expectedToken)) {
        const char* err = "{\"ok\":false,\"error\":\"Invalid pairing token\"}";
        SendHttpResponse(cs, 403, "Forbidden", "application/json", err, std::strlen(err), allowOrigin);
        return;
    }

    // Valid authenticated request from the paired extension: record heartbeat
    {
        std::lock_guard<std::mutex> lock(mtx_);
        hasEverPinged_ = true;
        lastPingTime_ = std::chrono::steady_clock::now();
        if (!tmxUserHdr.empty()) {
            tmxUser_ = tmxUserHdr;
        }
    }

    if (method == "GET" && path == "/poll") {
        std::string json;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (hasJob_ && !activeJob_.dispatched) {
                activeJob_.dispatched = true;
                activeJob_.dispatchedAt = std::chrono::steady_clock::now();
                std::ostringstream oss;
                oss << "{\"ok\":true,\"job\":{"
                    << "\"id\":" << activeJob_.id << ","
                    << "\"trackId\":" << activeJob_.trackId << ","
                    << "\"filename\":\"" << JsonEscape(activeJob_.filename) << "\","
                    << "\"mapName\":\"" << JsonEscape(activeJob_.mapName) << "\","
                    << "\"timeMs\":" << activeJob_.timeMs
                    << "}}";
                json = oss.str();
            } else {
                json = "{\"ok\":true,\"job\":null}";
            }
        }
        SendHttpResponse(cs, 200, "OK", "application/json", json.data(), json.size(), allowOrigin);
        return;
    }

    if (method == "GET" && path == "/status") {
        std::string json;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::ostringstream oss;
            oss << "{\"ok\":true,\"running\":true,\"hasJob\":" << (hasJob_ ? "true" : "false")
                << ",\"lastMessage\":\"" << JsonEscape(lastMessage_) << "\"}";
            json = oss.str();
        }
        SendHttpResponse(cs, 200, "OK", "application/json", json.data(), json.size(), allowOrigin);
        return;
    }

    // GET /job/<id>/file
    if (method == "GET" && path.rfind("/job/", 0) == 0 && path.size() > 10 &&
        path.compare(path.size() - 5, 5, "/file") == 0) {
        int reqId = 0;
        try {
            reqId = std::stoi(path.substr(5, path.size() - 10));
        } catch (...) {
            reqId = 0;
        }
        std::vector<uint8_t> bytesCopy;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (hasJob_ && activeJob_.id == reqId) {
                bytesCopy = activeJob_.bytes;
            }
        }
        if (bytesCopy.empty()) {
            const char* err = "{\"ok\":false,\"error\":\"Job not found\"}";
            SendHttpResponse(cs, 404, "Not Found", "application/json", err, std::strlen(err), allowOrigin);
            return;
        }
        SendHttpResponse(cs, 200, "OK", "application/octet-stream", bytesCopy.data(), bytesCopy.size(), allowOrigin);
        return;
    }

    // POST /job/<id>/result
    if (method == "POST" && path.rfind("/job/", 0) == 0 && path.size() > 12 &&
        path.compare(path.size() - 7, 7, "/result") == 0) {
        int reqId = 0;
        try {
            reqId = std::stoi(path.substr(5, path.size() - 12));
        } catch (...) {
            reqId = 0;
        }
        bool ok = ExtractJsonBoolField(bodyPart, "ok", false);
        bool needsLogin = ExtractJsonBoolField(bodyPart, "needsLogin", false);
        std::string msg = ExtractJsonStringField(bodyPart, "message");
        std::string user = ExtractJsonStringField(bodyPart, "tmxUser");
        if (msg.empty()) {
            msg = ok ? "Replay uploaded to tmnf.exchange!" : "Replay upload failed.";
        }

        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (!user.empty()) {
                tmxUser_ = user;
            }
            if (hasJob_ && activeJob_.id == reqId) {
                lastResultTrackId_ = activeJob_.trackId;
                hasJob_ = false;
            }
            lastResultOk_ = ok;
            lastResultNeedsLogin_ = needsLogin;
            lastMessage_ = msg;
            ++resultSeq_;
        }

        Logger::Instance().Info(
            "ReplayBridge",
            "Job #" + std::to_string(reqId) + " result: ok=" + std::string(ok ? "1" : "0") +
            " needsLogin=" + std::string(needsLogin ? "1" : "0") + " msg='" + msg + "'"
        );

        const char* resp = "{\"ok\":true}";
        SendHttpResponse(cs, 200, "OK", "application/json", resp, std::strlen(resp), allowOrigin);
        return;
    }

    const char* notFound = "{\"ok\":false,\"error\":\"Not found\"}";
    SendHttpResponse(cs, 404, "Not Found", "application/json", notFound, std::strlen(notFound), allowOrigin);
}

} // namespace op
