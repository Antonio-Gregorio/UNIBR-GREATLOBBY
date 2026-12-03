#pragma once

// While a Great Lobby screen is open the game must not see the pad, or the Network menu behind it
// would move. Only the game's own import of XInputGetState is patched; the mod's PadInput resolves
// the real function itself, so the lobby still reads the pad.
namespace GameInputGate
{
	bool Install();

	// Closed: the game reads a neutral pad. Reopening waits until every button is released, so the
	// button that closed the lobby never reaches the game as a fresh press.
	void SetClosed(bool closed);

	struct Pad
	{
		unsigned short buttons;
		short leftX;
		short leftY;
	};

	// The real pad state for the lobby itself (never gated). False when nothing is plugged in that slot.
	bool ReadPad(int slot, Pad& out);
}
