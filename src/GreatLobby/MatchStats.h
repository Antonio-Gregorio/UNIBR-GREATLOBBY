#pragma once

#include <cstdint>

// One line per game in the network log (UNI2_IM_NET_*.log), to tell what costs rollback in a busy lobby:
//
//   great lobby game stats: table 2 of 3 live, 5400 frames, worst 41.2 ms, 12 over 20 ms, lobby 0.31 ms avg
//   (worst 6.80 ms), 37 lobby events (21 held for later), 2 watching, 18 KB to watchers, rollbacks +412
//
// Only games the local player plays at a Great Lobby table are reported.
namespace MatchStats
{
	void Install();

	// Once per rendered frame, with what Great Lobby itself spent in that frame.
	void OnFrame(double lobbyMs);

	// A lobby event (chat command or message) handled now, or held until the fight ends.
	void OnLobbyEvent(bool held);

	// Watchers of the local table and how many tables are live, as LobbyHub sees them.
	void SetLobbyLoad(int watchers, int liveTables);
}
