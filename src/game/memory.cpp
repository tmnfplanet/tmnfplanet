#include "game/memory.h"

#include <Windows.h>
#include <Psapi.h>
#include <cstring>
#include <sstream>

#pragma comment(lib, "Psapi.lib")

namespace {

bool SafeReadRaw(uint32_t address, void* outBuf, size_t size) {
    if (address < 0x10000 || !outBuf || size == 0) {
        return false;
    }
    __try {
        std::memcpy(outBuf, reinterpret_cast<const void*>(static_cast<uintptr_t>(address)), size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeWriteRaw(uint32_t address, const void* inBuf, size_t size) {
    if (address < 0x10000 || !inBuf || size == 0) {
        return false;
    }
    __try {
        std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(address)), inBuf, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeReadChar(uint32_t address, char& outChar) {
    if (address < 0x10000) {
        return false;
    }
    __try {
        outChar = *reinterpret_cast<const char*>(static_cast<uintptr_t>(address));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeReadWChar(uint32_t address, wchar_t& outChar) {
    if (address < 0x10000) {
        return false;
    }
    __try {
        outChar = *reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(address));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

namespace op::mem {

uint32_t GetMainModuleBase() {
    HMODULE mod = GetModuleHandleA(nullptr);
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mod));
}

uint32_t GetMainModuleSize() {
    HMODULE mod = GetModuleHandleA(nullptr);
    if (!mod) {
        return 0;
    }
    MODULEINFO info{};
    if (GetModuleInformation(GetCurrentProcess(), mod, &info, sizeof(info))) {
        return static_cast<uint32_t>(info.SizeOfImage);
    }
    return 0;
}

bool ReadUInt32(uint32_t address, uint32_t& outValue) {
    return SafeReadRaw(address, &outValue, sizeof(uint32_t));
}

bool ReadInt32(uint32_t address, int32_t& outValue) {
    return SafeReadRaw(address, &outValue, sizeof(int32_t));
}

bool ReadFloat(uint32_t address, float& outValue) {
    return SafeReadRaw(address, &outValue, sizeof(float));
}

bool ReadBytes(uint32_t address, void* buffer, size_t size) {
    return SafeReadRaw(address, buffer, size);
}

bool WriteInt32(uint32_t address, int32_t value) {
    return SafeWriteRaw(address, &value, sizeof(int32_t));
}

bool WriteFloat(uint32_t address, float value) {
    return SafeWriteRaw(address, &value, sizeof(float));
}

bool WriteBytes(uint32_t address, const void* buffer, size_t size) {
    return SafeWriteRaw(address, buffer, size);
}

std::string ReadCString(uint32_t address, size_t maxLen) {
    std::string result;
    result.reserve(64);
    for (size_t i = 0; i < maxLen; ++i) {
        char c = 0;
        if (!SafeReadChar(address + static_cast<uint32_t>(i), c) || c == '\0') {
            break;
        }
        result.push_back(c);
    }
    return result;
}

std::string ReadFastString(uint32_t structAddress, size_t maxChars) {
    uint32_t len = 0;
    uint32_t dataPtr = 0;
    if (!ReadUInt32(structAddress, len) || !ReadUInt32(structAddress + 4, dataPtr)) {
        return {};
    }
    if (len == 0 || len > 4096 || dataPtr < 0x10000) {
        return {};
    }
    size_t count = (len < maxChars) ? static_cast<size_t>(len) : maxChars;
    return ReadCString(dataPtr, count);
}

std::string ReadWStringAsUtf8(uint32_t address, size_t maxChars) {
    std::wstring wide;
    wide.reserve(64);
    for (size_t i = 0; i < maxChars; ++i) {
        wchar_t wc = 0;
        if (!SafeReadWChar(address + static_cast<uint32_t>(i * sizeof(wchar_t)), wc) || wc == L'\0') {
            break;
        }
        wide.push_back(wc);
    }
    if (wide.empty()) {
        return {};
    }
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

std::string ReadFastStringInt(uint32_t structAddress, size_t maxChars) {
    uint32_t len = 0;
    uint32_t dataPtr = 0;
    if (!ReadUInt32(structAddress, len) || !ReadUInt32(structAddress + 4, dataPtr)) {
        return {};
    }
    if (len == 0 || len > 4096 || dataPtr < 0x10000) {
        return {};
    }
    size_t count = (len < maxChars) ? static_cast<size_t>(len) : maxChars;
    return ReadWStringAsUtf8(dataPtr, count);
}

uint32_t ResolvePointerChain(uint32_t baseAddress, const std::vector<int32_t>& offsets) {
    uint32_t current = baseAddress;
    for (size_t i = 0; i < offsets.size(); ++i) {
        uint32_t ptr = 0;
        if (!ReadUInt32(current, ptr) || ptr < 0x10000) {
            return 0;
        }
        current = static_cast<uint32_t>(static_cast<int64_t>(ptr) + offsets[i]);
    }
    return current;
}

uint32_t FindPattern(const std::string& pattern) {
    uint32_t base = GetMainModuleBase();
    uint32_t size = GetMainModuleSize();
    if (base == 0 || size == 0) {
        return 0;
    }

    std::vector<int> bytes;
    std::istringstream iss(pattern);
    std::string token;
    while (iss >> token) {
        if (token == "?" || token == "??") {
            bytes.push_back(-1);
        } else {
            try {
                bytes.push_back(std::stoi(token, nullptr, 16) & 0xFF);
            } catch (...) {
                return 0;
            }
        }
    }

    if (bytes.empty() || bytes.size() > size) {
        return 0;
    }

    const auto* scanStart = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(base));
    const size_t patternLen = bytes.size();
    const size_t limit = size - patternLen;

    for (size_t i = 0; i <= limit; ++i) {
        bool match = true;
        for (size_t j = 0; j < patternLen; ++j) {
            if (bytes[j] != -1) {
                uint8_t b = 0;
                if (!SafeReadRaw(base + static_cast<uint32_t>(i + j), &b, 1) || b != static_cast<uint8_t>(bytes[j])) {
                    match = false;
                    break;
                }
            }
        }
        if (match) {
            return base + static_cast<uint32_t>(i);
        }
    }
    return 0;
}

} // namespace op::mem
