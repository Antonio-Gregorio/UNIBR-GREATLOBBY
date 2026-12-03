#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <string>

// The game folder, with a trailing backslash.
std::string GetModDirectory();

// This addon's folder (UNI2-IM\Addons\<folder>), with a trailing backslash.
std::string GetAddonDirectory();

uintptr_t RvaToAddress(uintptr_t rva);
bool IsReadableMemory(const void* address, size_t size);
bool TryReadMemory(void* destination, const void* source, size_t size);
bool TryWriteMemory(void* destination, const void* source, size_t size);
bool TryReadDword(const void* source, uint32_t& outValue);
