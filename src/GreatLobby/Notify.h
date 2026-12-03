#pragma once

#include <Windows.h>

// Gets the player's attention when it is their turn (seated at a table, challenged): a short system sound and,
// when the game is not in front, the taskbar button flashes until the window is brought back.
namespace Notify
{
	void SetWindow(HWND window);
	void Attention();
}
