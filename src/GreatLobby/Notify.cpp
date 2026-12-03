#include "GreatLobby/Notify.h"

#include <mmsystem.h>

namespace {

HWND g_window = nullptr;
DWORD g_lastAt = 0;

constexpr DWORD kQuietMs = 3000;   // never more than one call every 3 s

}

void Notify::SetWindow(HWND window)
{
	if (window != nullptr)
		g_window = window;
}

void Notify::Attention()
{
	const DWORD now = GetTickCount();

	if (g_lastAt != 0 && now - g_lastAt < kQuietMs)
		return;

	g_lastAt = now;
	PlaySoundA("SystemNotification", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);

	if (g_window == nullptr || GetForegroundWindow() == g_window)
		return;

	FLASHWINFO flash = {};
	flash.cbSize = sizeof(flash);
	flash.hwnd = g_window;
	flash.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG;
	flash.uCount = 0;
	flash.dwTimeout = 0;
	FlashWindowEx(&flash);
}
