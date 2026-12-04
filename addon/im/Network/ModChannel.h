#pragma once

#include <cstdint>

// Great Lobby's own Steam P2P channel between players (ISteamNetworking, its own channel number, so IM's mod
// channel never sees these messages). Messages start with the same header IM's mod messages use.
namespace ModChannel
{
	constexpr uint32_t kMagic = 0x32494e55;
	constexpr uint16_t kKindGreatLobby = 5;
	constexpr int kMaxBytes = 4096;

#pragma pack(push, 1)
	struct Header
	{
		uint32_t magic;
		uint16_t version;
		uint16_t kind;
	};
#pragma pack(pop)

	using Handler = void(*)(const uint8_t* data, int size, uint64_t from);

	void Register(uint16_t kind, Handler handler);
	bool SendTo(uint64_t to, const void* data, int size, uint32_t ttlMs, const char* label);

	// Reads what arrived and hands it to the handlers. Called once per frame from the game thread.
	void Pump();
}
