#pragma once

#include <Windows.h>
#include <d3d9.h>

// The Great Lobby screen: a full-screen RmlUi page drawn inside the game's frame, opened from the
// Network menu. While it is open the game's keyboard and pad input are held back.
namespace GreatLobby
{
	void InstallGameHooks();

	// Called once per presented frame, before the F1 overlay, on the render thread.
	void Render(IDirect3DDevice9* device);

	// True for most frames while a watched match fast-forwards to the live frame: the frame is not shown,
	// so the game simulates as fast as it can (one in 15 is still shown for the loading screen).
	bool SkipPresent();

	// Window messages, from the mod's window procedure. Returns true when the lobby used the message.
	bool HandleWindowMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

	// Before the game resets its device (alt-tab, minimise): release what would block the Reset.
	void OnDeviceLost();

	bool IsOpen();

	// The Great Lobby module of IM ([Modules] GreatLobby). Read once at start: off, nothing of it runs.
	// On the Network menu and closed: the overlay's "Open" button can open it.
	bool CanOpen();
	void Open();
	void Close();

	// Hides the screen without leaving the Steam lobby (a table match or a watched match is starting).
	// It comes back by itself the next time the Network menu shows.
	void Suspend();

	const char* StatusText();
}
