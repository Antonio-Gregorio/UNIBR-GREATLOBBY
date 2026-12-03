#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ReplayFiles
{
	// The game's replay folder, with a trailing backslash.
	std::string GetFolder();

	// Saves a replay record (as built by IM at the end of each online game). Returns the file, or "".
	std::string SaveRecord(const std::vector<uint8_t>& record, const char* note, const std::string (&names)[2]);
}
