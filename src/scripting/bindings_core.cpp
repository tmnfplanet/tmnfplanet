#include "scripting/bindings.h"

#include "core/logger.h"
#include "core/paths.h"
#include "game/tmnf_state.h"
#include "scripting/script_engine.h"

#include <Windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <new>
#include <sstream>
#include <string>
#include <vector>

namespace {

const auto g_startTime = std::chrono::steady_clock::now();

void AS_Print(const std::string& msg) {
    op::Logger::Instance().Info(op::ScriptEngine::Instance().GetActiveLogSource(), msg);
}

void AS_Warn(const std::string& msg) {
    op::Logger::Instance().Warn(op::ScriptEngine::Instance().GetActiveLogSource(), msg);
}

void AS_Error(const std::string& msg) {
    op::Logger::Instance().Error(op::ScriptEngine::Instance().GetActiveLogSource(), msg);
}

uint64_t AS_TimeNow() {
    auto now = std::chrono::steady_clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - g_startTime).count()
    );
}

int64_t AS_TimeStamp() {
    auto now = std::chrono::system_clock::now();
    return static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count()
    );
}

std::string AS_FormatStamp(int64_t stamp) {
    if (stamp <= 0) return "";
    std::time_t t = static_cast<std::time_t>(stamp);
    std::tm tmLocal{};
    if (localtime_s(&tmLocal, &t) != 0) return "";
    char buf[32] = {};
    std::snprintf(
        buf, sizeof(buf),
        "%04d-%02d-%02d %02d:%02d",
        tmLocal.tm_year + 1900,
        tmLocal.tm_mon + 1,
        tmLocal.tm_mday,
        tmLocal.tm_hour,
        tmLocal.tm_min
    );
    return buf;
}

void Vec2_CtorDefault(void* mem) { new (mem) op::script::Vec2{0.0f, 0.0f}; }
void Vec2_CtorXY(float x, float y, void* mem) { new (mem) op::script::Vec2{x, y}; }

void Vec3_CtorDefault(void* mem) { new (mem) op::script::Vec3{0.0f, 0.0f, 0.0f}; }
void Vec3_CtorXYZ(float x, float y, float z, void* mem) { new (mem) op::script::Vec3{x, y, z}; }

void Vec4_CtorDefault(void* mem) { new (mem) op::script::Vec4{0.0f, 0.0f, 0.0f, 1.0f}; }
void Vec4_CtorXYZW(float x, float y, float z, float w, void* mem) { new (mem) op::script::Vec4{x, y, z, w}; }

bool ResolvePluginDataPath(const std::string& relPath, std::filesystem::path& outPath) {
    if (relPath.empty() || relPath.find(':') != std::string::npos) {
        return false;
    }
    std::filesystem::path rel(relPath);
    if (rel.is_absolute()) {
        return false;
    }
    std::filesystem::path clean;
    for (const auto& part : rel) {
        if (part == "..") {
            return false;
        }
        if (part == "." || part.empty()) {
            continue;
        }
        clean /= part;
    }
    if (clean.empty()) {
        return false;
    }
    outPath = op::Paths::PluginDataDir() / clean;
    return true;
}

bool IO_FileExists(const std::string& relPath) {
    std::filesystem::path p;
    if (!ResolvePluginDataPath(relPath, p)) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec);
}

std::string IO_ReadText(const std::string& relPath) {
    std::filesystem::path p;
    if (!ResolvePluginDataPath(relPath, p)) return "";
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

bool IO_WriteText(const std::string& relPath, const std::string& content) {
    std::filesystem::path p;
    if (!ResolvePluginDataPath(relPath, p)) return false;
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return ofs.good();
}

bool IO_DeleteFile(const std::string& relPath) {
    std::filesystem::path p;
    if (!ResolvePluginDataPath(relPath, p)) return false;
    std::error_code ec;
    return std::filesystem::remove(p, ec);
}

std::string IO_SanitizeFilename(const std::string& raw) {
    uint32_t hash = 2166136261u;
    std::string safe;
    safe.reserve(64);
    for (unsigned char c : raw) {
        hash ^= c;
        hash *= 16777619u;
        if (safe.size() < 48) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_') {
                safe.push_back(static_cast<char>(c));
            } else if (c == ' ' && !safe.empty() && safe.back() != '_') {
                safe.push_back('_');
            }
        }
    }
    if (safe.empty()) {
        safe = "map";
    }
    char hexBuf[16] = {};
    std::snprintf(hexBuf, sizeof(hexBuf), "_%08x", hash);
    return safe + hexBuf;
}

std::filesystem::path ResolveSpecialFolder(const std::string& kind) {
    const auto& tracks = op::TMNFState::Instance().GetTracksDir();
    if (kind == "tmx" && !tracks.empty()) {
        return tracks / "Challenges" / "Downloaded" / "TMNFPlanetTMX";
    }
    if (kind == "replays" && !tracks.empty()) {
        return tracks / "Replays";
    }
    if (kind == "autosaves" && !tracks.empty()) {
        return tracks / "Replays" / "Autosaves";
    }
    if (kind == "challenges" && !tracks.empty()) {
        return tracks / "Challenges";
    }
    if (kind == "plugindata") {
        return op::Paths::PluginDataDir();
    }
    if (kind == "extension") {
        return op::Paths::DataDir() / "BrowserExtension" / "tmx-replay-bridge";
    }
    return {};
}

std::string IO_ListFiles(const std::string& folderKind) {
    std::filesystem::path dir = ResolveSpecialFolder(folderKind);
    if (dir.empty()) return "";
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return "";

    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
        if (ec) break;
        if (entry.is_regular_file(ec)) {
            auto rel = std::filesystem::relative(entry.path(), dir, ec);
            if (!ec) {
                names.push_back(rel.string());
            }
        }
        if (names.size() >= 256) break;
    }
    std::sort(names.begin(), names.end());
    std::ostringstream oss;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i > 0) oss << '\n';
        oss << names[i];
    }
    return oss.str();
}

bool IO_OpenFolder(const std::string& folderKind) {
    std::filesystem::path dir = ResolveSpecialFolder(folderKind);
    if (dir.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    auto r = reinterpret_cast<intptr_t>(ShellExecuteA(nullptr, "open", dir.string().c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return r > 32;
}

bool IO_OpenUrl(const std::string& url) {
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
        return false;
    }
    auto r = reinterpret_cast<intptr_t>(ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return r > 32;
}

bool IO_SetClipboardText(const std::string& text) {
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void* ptr = GlobalLock(hMem);
    if (ptr) {
        std::memcpy(ptr, text.c_str(), text.size() + 1);
        GlobalUnlock(hMem);
        if (!SetClipboardData(CF_TEXT, hMem)) {
            GlobalFree(hMem);
            CloseClipboard();
            return false;
        }
    } else {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

// ---------------------------------------------------------------------------
// Text helpers (TMNF formatting codes & race time formatting)
// ---------------------------------------------------------------------------
bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

std::string Text_StripFormatCodes(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 1 < s.size()) {
            char next = s[i + 1];
            if (next == '$') {
                out.push_back('$');
                ++i;
            } else if (IsHexDigit(next)) {
                // $RGB 3-hex-digit color code
                i += 1;
                if (i + 1 < s.size() && IsHexDigit(s[i + 1])) ++i;
                if (i + 1 < s.size() && IsHexDigit(s[i + 1])) ++i;
            } else if (next == 'l' || next == 'L' || next == 'h' || next == 'H') {
                ++i;
                if (i + 1 < s.size() && s[i + 1] == '[') {
                    size_t close = s.find(']', i + 2);
                    if (close != std::string::npos) {
                        i = close;
                    }
                }
            } else {
                // Single-letter style code ($s, $w, $n, $o, $i, $t, $m, $g, $z)
                ++i;
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string Text_FormatTimeMs(int ms) {
    bool neg = ms < 0;
    int absMs = neg ? -ms : ms;
    int mins = absMs / 60000;
    int secs = (absMs / 1000) % 60;
    int hundredths = (absMs % 1000) / 10;
    char buf[32] = {};
    if (mins > 0) {
        std::snprintf(buf, sizeof(buf), "%s%d:%02d.%02d", neg ? "-" : "", mins, secs, hundredths);
    } else {
        std::snprintf(buf, sizeof(buf), "%s%d.%02d", neg ? "-" : "", secs, hundredths);
    }
    return buf;
}

std::string Text_FormatDurationSec(int totalSec) {
    if (totalSec < 0) totalSec = 0;
    int hrs = totalSec / 3600;
    int mins = (totalSec / 60) % 60;
    int secs = totalSec % 60;
    char buf[32] = {};
    if (hrs > 0) {
        std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", hrs, mins, secs);
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
    }
    return buf;
}

// ---------------------------------------------------------------------------
// Shared cross-plugin key-value store (enables Ultimate Medals Extended API)
// ---------------------------------------------------------------------------
std::mutex g_sharedMtx;
std::map<std::string, std::string> g_sharedMap;

void Shared_Set(const std::string& key, const std::string& val) {
    std::lock_guard<std::mutex> lock(g_sharedMtx);
    g_sharedMap[key] = val;
}

std::string Shared_Get(const std::string& key) {
    std::lock_guard<std::mutex> lock(g_sharedMtx);
    auto it = g_sharedMap.find(key);
    return (it != g_sharedMap.end()) ? it->second : "";
}

void Shared_Remove(const std::string& key) {
    std::lock_guard<std::mutex> lock(g_sharedMtx);
    g_sharedMap.erase(key);
}

std::string Shared_ListKeys(const std::string& prefix) {
    std::lock_guard<std::mutex> lock(g_sharedMtx);
    std::ostringstream oss;
    bool first = true;
    for (const auto& [k, v] : g_sharedMap) {
        if (prefix.empty() || k.rfind(prefix, 0) == 0) {
            if (!first) oss << '\n';
            oss << k;
            first = false;
        }
    }
    return oss.str();
}

} // namespace

namespace op::script {

void RegisterCoreBindings(asIScriptEngine* engine) {
    // Global logging (matches Openplanet)
    engine->RegisterGlobalFunction("void print(const string &in)", asFUNCTION(AS_Print), asCALL_CDECL);
    engine->RegisterGlobalFunction("void warn(const string &in)", asFUNCTION(AS_Warn), asCALL_CDECL);
    engine->RegisterGlobalFunction("void error(const string &in)", asFUNCTION(AS_Error), asCALL_CDECL);

    // vec2
    engine->RegisterObjectType("vec2", sizeof(Vec2), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Vec2>() | asOBJ_APP_CLASS_ALLFLOATS);
    engine->RegisterObjectBehaviour("vec2", asBEHAVE_CONSTRUCT, "void f()", asFUNCTION(Vec2_CtorDefault), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectBehaviour("vec2", asBEHAVE_CONSTRUCT, "void f(float, float)", asFUNCTION(Vec2_CtorXY), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectProperty("vec2", "float x", asOFFSET(Vec2, x));
    engine->RegisterObjectProperty("vec2", "float y", asOFFSET(Vec2, y));
    engine->RegisterObjectMethod("vec2", "float Length() const", asMETHOD(Vec2, Length), asCALL_THISCALL);

    // vec3
    engine->RegisterObjectType("vec3", sizeof(Vec3), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Vec3>() | asOBJ_APP_CLASS_ALLFLOATS);
    engine->RegisterObjectBehaviour("vec3", asBEHAVE_CONSTRUCT, "void f()", asFUNCTION(Vec3_CtorDefault), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectBehaviour("vec3", asBEHAVE_CONSTRUCT, "void f(float, float, float)", asFUNCTION(Vec3_CtorXYZ), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectProperty("vec3", "float x", asOFFSET(Vec3, x));
    engine->RegisterObjectProperty("vec3", "float y", asOFFSET(Vec3, y));
    engine->RegisterObjectProperty("vec3", "float z", asOFFSET(Vec3, z));
    engine->RegisterObjectMethod("vec3", "float Length() const", asMETHOD(Vec3, Length), asCALL_THISCALL);

    // vec4
    engine->RegisterObjectType("vec4", sizeof(Vec4), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Vec4>() | asOBJ_APP_CLASS_ALLFLOATS);
    engine->RegisterObjectBehaviour("vec4", asBEHAVE_CONSTRUCT, "void f()", asFUNCTION(Vec4_CtorDefault), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectBehaviour("vec4", asBEHAVE_CONSTRUCT, "void f(float, float, float, float)", asFUNCTION(Vec4_CtorXYZW), asCALL_CDECL_OBJLAST);
    engine->RegisterObjectProperty("vec4", "float x", asOFFSET(Vec4, x));
    engine->RegisterObjectProperty("vec4", "float y", asOFFSET(Vec4, y));
    engine->RegisterObjectProperty("vec4", "float z", asOFFSET(Vec4, z));
    engine->RegisterObjectProperty("vec4", "float w", asOFFSET(Vec4, w));

    // Time namespace
    engine->SetDefaultNamespace("Time");
    engine->RegisterGlobalFunction("uint64 get_Now() property", asFUNCTION(AS_TimeNow), asCALL_CDECL);
    engine->RegisterGlobalFunction("int64 get_Stamp() property", asFUNCTION(AS_TimeStamp), asCALL_CDECL);
    engine->RegisterGlobalFunction("string FormatStamp(int64)", asFUNCTION(AS_FormatStamp), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    // IO namespace (sandboxed under TMNFPlanet/PluginData)
    engine->SetDefaultNamespace("IO");
    engine->RegisterGlobalFunction("bool FileExists(const string &in)", asFUNCTION(IO_FileExists), asCALL_CDECL);
    engine->RegisterGlobalFunction("string ReadText(const string &in)", asFUNCTION(IO_ReadText), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool WriteText(const string &in, const string &in)", asFUNCTION(IO_WriteText), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool DeleteFile(const string &in)", asFUNCTION(IO_DeleteFile), asCALL_CDECL);
    engine->RegisterGlobalFunction("string SanitizeFilename(const string &in)", asFUNCTION(IO_SanitizeFilename), asCALL_CDECL);
    engine->RegisterGlobalFunction("string ListFiles(const string &in)", asFUNCTION(IO_ListFiles), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool OpenFolder(const string &in)", asFUNCTION(IO_OpenFolder), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool OpenUrl(const string &in)", asFUNCTION(IO_OpenUrl), asCALL_CDECL);
    engine->RegisterGlobalFunction("bool SetClipboardText(const string &in)", asFUNCTION(IO_SetClipboardText), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    // Text namespace
    engine->SetDefaultNamespace("Text");
    engine->RegisterGlobalFunction("string StripFormatCodes(const string &in)", asFUNCTION(Text_StripFormatCodes), asCALL_CDECL);
    engine->RegisterGlobalFunction("string FormatTimeMs(int)", asFUNCTION(Text_FormatTimeMs), asCALL_CDECL);
    engine->RegisterGlobalFunction("string FormatDurationSec(int)", asFUNCTION(Text_FormatDurationSec), asCALL_CDECL);
    engine->SetDefaultNamespace("");

    // Shared cross-plugin bus (used by Ultimate Medals Extended for third-party medals)
    engine->SetDefaultNamespace("Shared");
    engine->RegisterGlobalFunction("void Set(const string &in, const string &in)", asFUNCTION(Shared_Set), asCALL_CDECL);
    engine->RegisterGlobalFunction("string Get(const string &in)", asFUNCTION(Shared_Get), asCALL_CDECL);
    engine->RegisterGlobalFunction("void Remove(const string &in)", asFUNCTION(Shared_Remove), asCALL_CDECL);
    engine->RegisterGlobalFunction("string ListKeys(const string &in = \"\")", asFUNCTION(Shared_ListKeys), asCALL_CDECL);
    engine->SetDefaultNamespace("");
}

} // namespace op::script
