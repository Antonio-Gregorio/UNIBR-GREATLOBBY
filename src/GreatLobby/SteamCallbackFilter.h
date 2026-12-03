#pragma once

#include <cstdint>

// Keeps the game's own Steam lobby callbacks from seeing Great Lobby's lobbies.
//
// IM wraps the game's lobby callbacks from its DllMain (SteamCallbackGate) and asks this filter about each event
// (addon API registerSteamCallbackFilter): events about lobbies Great Lobby created or joined are dropped, so the
// game's room code never thinks it entered a room.
namespace SteamCallbackFilter
{
	// Registers the filter with IM.
	void Install();

	void AddOwnedLobby(uint64_t lobby);

	// While true, LobbyCreated / LobbyEnter / LobbyMatchList events with no known lobby are dropped:
	// they answer a Great Lobby request, not one of the game's.
	void SetRequestPending(bool pending);

}
