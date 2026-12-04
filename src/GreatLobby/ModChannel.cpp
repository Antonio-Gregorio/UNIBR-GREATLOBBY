#include "Network/ModChannel.h"

#include "Core/logger.h"

#include <Windows.h>

#include <cstring>

namespace {

constexpr int kChannel = 0x474C;
constexpr int kSendReliable = 2;
constexpr int kMostRoutes = 8;
constexpr int kReadsPerPump = 32;

typedef void*(__cdecl* AccessorFn)();
typedef bool(__cdecl* SendFn)(void*, uint64_t, const void*, uint32_t, int, int);
typedef bool(__cdecl* AvailableFn)(void*, uint32_t*, int);
typedef bool(__cdecl* ReadFn)(void*, void*, uint32_t, uint32_t*, uint64_t*, int);

struct Route
{
	uint16_t kind;
	ModChannel::Handler handler;
};

AccessorFn g_accessor = nullptr;
SendFn g_send = nullptr;
AvailableFn g_available = nullptr;
ReadFn g_read = nullptr;
bool g_resolved = false;
Route g_routes[kMostRoutes] = {};
int g_routeCount = 0;
uint8_t g_buffer[ModChannel::kMaxBytes] = {};

bool Resolve()
{
	if (g_resolved)
		return g_accessor != nullptr;

	const HMODULE steam = GetModuleHandleA("steam_api.dll");

	if (steam == nullptr)
		return false;

	g_resolved = true;
	g_send = reinterpret_cast<SendFn>(GetProcAddress(steam, "SteamAPI_ISteamNetworking_SendP2PPacket"));
	g_available = reinterpret_cast<AvailableFn>(GetProcAddress(steam, "SteamAPI_ISteamNetworking_IsP2PPacketAvailable"));
	g_read = reinterpret_cast<ReadFn>(GetProcAddress(steam, "SteamAPI_ISteamNetworking_ReadP2PPacket"));
	g_accessor = reinterpret_cast<AccessorFn>(GetProcAddress(steam, "SteamAPI_SteamNetworking_v006"));

	if (g_accessor == nullptr || g_send == nullptr || g_available == nullptr || g_read == nullptr)
	{
		g_accessor = nullptr;
		LOG_ERROR("GreatLobby: steam_api.dll lacks the P2P networking exports");
		return false;
	}

	return true;
}

void* Networking()
{
	if (!Resolve())
		return nullptr;

	__try
	{
		return g_accessor();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return nullptr;
	}
}

bool SendPacket(void* networking, uint64_t to, const void* data, int size)
{
	__try
	{
		return g_send(networking, to, data, static_cast<uint32_t>(size), kSendReliable, kChannel);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

bool ReadPacket(void* networking, int& outSize, uint64_t& outFrom)
{
	uint32_t waiting = 0;
	uint32_t got = 0;
	uint64_t from = 0;

	__try
	{
		if (!g_available(networking, &waiting, kChannel) || waiting == 0 ||
			!g_read(networking, g_buffer, sizeof(g_buffer), &got, &from, kChannel))
			return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	outSize = static_cast<int>(got);
	outFrom = from;
	return true;
}

uint16_t KindOf(int size)
{
	if (size < static_cast<int>(sizeof(ModChannel::Header)))
		return 0;

	ModChannel::Header header = {};
	memcpy(&header, g_buffer, sizeof(header));
	return header.magic == ModChannel::kMagic ? header.kind : 0;
}

}

void ModChannel::Register(uint16_t kind, Handler handler)
{
	for (int i = 0; i < g_routeCount; ++i)
	{
		if (g_routes[i].kind == kind)
		{
			g_routes[i].handler = handler;
			return;
		}
	}

	if (g_routeCount < kMostRoutes)
		g_routes[g_routeCount++] = { kind, handler };
}

bool ModChannel::SendTo(uint64_t to, const void* data, int size, uint32_t, const char* label)
{
	if (to == 0 || data == nullptr || size <= 0 || size > kMaxBytes)
		return false;

	void* const networking = Networking();

	if (networking == nullptr || !SendPacket(networking, to, data, size))
	{
		LOG("GreatLobby: could not send %s to %llu", label != nullptr ? label : "a message",
			static_cast<unsigned long long>(to));
		return false;
	}

	return true;
}

void ModChannel::Pump()
{
	void* const networking = Networking();

	if (networking == nullptr)
		return;

	for (int i = 0; i < kReadsPerPump; ++i)
	{
		int size = 0;
		uint64_t from = 0;

		if (!ReadPacket(networking, size, from))
			return;

		const uint16_t kind = KindOf(size);

		for (int r = 0; r < g_routeCount; ++r)
		{
			if (kind != 0 && g_routes[r].kind == kind && g_routes[r].handler != nullptr)
				g_routes[r].handler(g_buffer, size, from);
		}
	}
}
