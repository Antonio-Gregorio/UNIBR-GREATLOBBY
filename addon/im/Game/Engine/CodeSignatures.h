#pragma once

#include <cstdint>

namespace CodeSignatures
{
	// Where a game function is in this build of the game (IM resolves it from its signature).
	uintptr_t Address(uintptr_t rva);
}
