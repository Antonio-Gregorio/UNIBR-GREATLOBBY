#pragma once

// UNI2's own custom colours (the game's colour customiser: 5 slots per character, colours 43-47). Great Lobby
// offers them in its colour picker and sends the player card, so the other PC paints them the same.
namespace GameCustomColour
{
	constexpr int kSlots = 5;

	// The game's customiser data is in memory (it is once the game has loaded the player card).
	bool IsAvailable();
}
