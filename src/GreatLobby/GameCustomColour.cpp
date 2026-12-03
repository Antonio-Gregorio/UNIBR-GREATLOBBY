#include "GreatLobby/GameCustomColour.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

#include <cstdint>

bool GameCustomColour::IsAvailable()
{
	const uintptr_t card = RvaToAddress(GameOffsets::kPlayerCardBlock);
	const uintptr_t live = RvaToAddress(GameOffsets::kColourSlotsLive);

	if (card == 0 || live == 0)
		return false;

	constexpr size_t kLiveBytes = GameOffsets::kColourCharacterMax * GameOffsets::kColourSlotsPerCharacter *
		GameOffsets::kColourEntriesPerSlot * sizeof(uint32_t);

	return IsReadableMemory(reinterpret_cast<const void*>(card), GameOffsets::kPlayerCardBlockSize) &&
		IsReadableMemory(reinterpret_cast<const void*>(live), kLiveBytes);
}
