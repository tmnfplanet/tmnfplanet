#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace op::mem {

uint32_t GetMainModuleBase();
uint32_t GetMainModuleSize();

bool ReadUInt32(uint32_t address, uint32_t& outValue);
bool ReadInt32(uint32_t address, int32_t& outValue);
bool ReadFloat(uint32_t address, float& outValue);
bool ReadBytes(uint32_t address, void* buffer, size_t size);
bool WriteInt32(uint32_t address, int32_t value);
bool WriteFloat(uint32_t address, float value);
bool WriteBytes(uint32_t address, const void* buffer, size_t size);
std::string ReadCString(uint32_t address, size_t maxLen = 256);
std::string ReadFastString(uint32_t structAddress, size_t maxChars = 256);
std::string ReadWStringAsUtf8(uint32_t address, size_t maxChars = 256);
std::string ReadFastStringInt(uint32_t structAddress, size_t maxChars = 256);

// Follows a base address + list of offsets: *(*(*(base) + off[0]) + off[1]) ... + off[n-1]
// Returns the final resolved address (0 on failure).
uint32_t ResolvePointerChain(uint32_t baseAddress, const std::vector<int32_t>& offsets);

// IDA-style byte pattern scan inside the main module, e.g. "8B 0D ? ? ? ? 85 C9"
uint32_t FindPattern(const std::string& pattern);

} // namespace op::mem
