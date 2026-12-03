#pragma once

#include "AddonApi.h"

#include <cstdint>

// IM's Steam P2P channel for mod messages (addon API registerModMessages / sendModMessage).
namespace ModChannel
{
	constexpr uint32_t kMagic = UNI2_MODMSG_MAGIC;
	constexpr uint16_t kKindGreatLobby = 5;
	constexpr int kMaxBytes = UNI2_MODMSG_MAX_BYTES;

	using Header = Uni2ModMessageHeader;
	using Handler = void(*)(const uint8_t* data, int size, uint64_t from);

	void Register(uint16_t kind, Handler handler);
	bool SendTo(uint64_t to, const void* data, int size, uint32_t ttlMs, const char* label);
}
