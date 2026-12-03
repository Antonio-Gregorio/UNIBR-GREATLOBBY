#pragma once

#include <cstdint>

// Player cards for table matches. The game keeps one player-info object per side (0x41a0 bytes from
// 0x1d5a550) and the player's card (0x4000 bytes, kPlayerCardBlock) lives at +0x28 of it — offline modes copy
// the local card there for both sides (0x6618f1). A real room fills the opponent's side from the room; here
// the two players send each other their card over the mod channel, and the match writes both sides.
namespace CardShare
{
	void Initialize();

	// Sends the local card to a player (in chunks). Safe to call again; the receiver keeps the newest.
	void SendTo(uint64_t player);

	// Writes the local card at mySide and the opponent's (if it arrived) at the other side.
	void ApplyToMatch(int mySide, uint64_t opponent);
}
