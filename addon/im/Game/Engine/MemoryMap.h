#pragma once

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"

namespace MemoryMap
{
	inline void* GetCharaSlot(int index)
	{
		if (index < 0 || index >= GameOffsets::kCharaArrayCount)
			return nullptr;

		const uintptr_t base = RvaToAddress(GameOffsets::kCharaArrayBase);

		if (base == 0)
			return nullptr;

		return reinterpret_cast<void*>(base + static_cast<uintptr_t>(index) * GameOffsets::kPlayerDataSize);
	}
}
