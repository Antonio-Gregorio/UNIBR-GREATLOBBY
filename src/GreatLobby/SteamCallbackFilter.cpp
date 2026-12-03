#include "GreatLobby/SteamCallbackFilter.h"

#include "Core/logger.h"
#include "GreatLobby/ImHost.h"

#include <Windows.h>

#include <atomic>
#include <cstring>

namespace {

constexpr int kLobbyInvite = 503;
constexpr int kLobbyEnter = 504;
constexpr int kLobbyDataUpdate = 505;
constexpr int kLobbyChatUpdate = 506;
constexpr int kLobbyChatMsg = 507;
constexpr int kLobbyGameCreated = 509;
constexpr int kLobbyMatchList = 510;
constexpr int kLobbyKicked = 512;
constexpr int kLobbyCreated = 513;
constexpr int kGameLobbyJoinRequested = 333;

constexpr int kMaxOwned = 32;


std::atomic<uint64_t> g_owned[kMaxOwned] = {};
std::atomic<bool> g_pending{ false };
std::atomic<int> g_dropped{ 0 };

bool IsOwned(uint64_t lobby)
{
	if (lobby == 0)
		return false;

	for (const std::atomic<uint64_t>& owned : g_owned)
	{
		if (owned.load(std::memory_order_relaxed) == lobby)
			return true;
	}

	return false;
}

uint64_t U64At(const void* param, size_t offset)
{
	uint64_t value = 0;
	memcpy(&value, static_cast<const uint8_t*>(param) + offset, sizeof(value));
	return value;
}

bool ShouldDrop(int id, const void* param)
{
	if (param == nullptr)
		return false;

	const bool pending = g_pending.load(std::memory_order_relaxed);

	switch (id)
	{
	case kLobbyEnter:
		return IsOwned(U64At(param, 0)) || pending;
	case kLobbyCreated:
		return IsOwned(U64At(param, 8)) || pending;
	case kLobbyMatchList:
		return pending;
	case kLobbyDataUpdate:
	case kLobbyChatUpdate:
	case kLobbyChatMsg:
	case kLobbyGameCreated:
	case kLobbyKicked:
	case kGameLobbyJoinRequested:
		return IsOwned(U64At(param, 0));
	case kLobbyInvite:
		return IsOwned(U64At(param, 8));
	default:
		return false;
	}
}

bool __stdcall Drop(int callbackId, const void* data, void*)
{
	if (!ShouldDrop(callbackId, data))
		return false;

	g_dropped.fetch_add(1, std::memory_order_relaxed);
	return true;
}

}

void SteamCallbackFilter::Install()
{
	ImHost::Get().registerSteamCallbackFilter(&Drop, nullptr);
	LOG("GreatLobby: Steam lobby callback filter registered with IM");
}

void SteamCallbackFilter::AddOwnedLobby(uint64_t lobby)
{
	if (lobby == 0 || IsOwned(lobby))
		return;

	for (std::atomic<uint64_t>& owned : g_owned)
	{
		uint64_t expected = 0;

		if (owned.compare_exchange_strong(expected, lobby))
			return;
	}

	g_owned[0].store(lobby);
}

void SteamCallbackFilter::SetRequestPending(bool pending)
{
	g_pending.store(pending, std::memory_order_relaxed);
}

