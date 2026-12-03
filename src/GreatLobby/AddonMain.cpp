// Great Lobby as an IM addon: GreatLobby.dll in UNI2-IM\Addons\GreatLobby, loaded by IM (addon.ini: Native).
// The two entry points are exported undecorated by addon/GreatLobby.def (IM looks them up by name).
// IM calls UNI2_AddonInit once, at the end of its own start-up, and UNI2_AddonShutdown when the game closes.

#include "GreatLobby/GreatLobby.h"
#include "GreatLobby/ImHost.h"

#include "Core/logger.h"

#include <Windows.h>
#include <d3d9.h>

namespace {

void __stdcall Render(void*)
{
	GreatLobby::Render(static_cast<IDirect3DDevice9*>(ImHost::Get().getD3D9Device()));
}

void __stdcall DeviceLost(void*)
{
	GreatLobby::OnDeviceLost();
}

void __stdcall DeviceReset(void*)
{
}

bool __stdcall WindowMessage(void* hwnd, uint32_t message, uintptr_t wParam, intptr_t lParam, void*)
{
	// IM's own overlay (F1) keeps the mouse and keyboard while it is open.
	if (ImHost::Get().isImOverlayOpen())
		return false;

	return GreatLobby::HandleWindowMessage(static_cast<HWND>(hwnd), message, static_cast<WPARAM>(wParam),
		static_cast<LPARAM>(lParam));
}

bool __stdcall SkipPresent(void*)
{
	return GreatLobby::SkipPresent();
}

// IM's menu (F1): opens Great Lobby (in Network mode) or leaves it.
void __stdcall ToggleFromMenu(void*)
{
	if (GreatLobby::IsOpen())
		GreatLobby::Close();
	else if (GreatLobby::CanOpen())
		GreatLobby::Open();
	else
		ImHost::Get().showToast(UNI2_TOAST_INFO, "Great Lobby", GreatLobby::StatusText());
}

}

extern "C" bool __stdcall UNI2_AddonInit(const Uni2AddonHost* host, const char* addonDir)
{
	if (!ImHost::Attach(host, addonDir))
	{
		if (host != nullptr && host->log != nullptr)
			host->log(UNI2_LOG_ERROR, "GreatLobby: this IM is too old (addon API 3 or newer is needed)");

		return false;
	}

	LOG("GreatLobby: addon loaded from %s (IM %s)", addonDir != nullptr ? addonDir : "?", host->imVersion);

	host->registerRenderCallback(&Render, nullptr);
	host->registerDeviceCallbacks(&DeviceLost, &DeviceReset, nullptr);
	host->registerWndProcCallback(&WindowMessage, nullptr);
	host->setPresentSkip(&SkipPresent, nullptr);
	host->addMainMenuButton("great-lobby", "Great Lobby",
		"Big lobbies: up to 6 tables, queue or challenges, tournaments and spectating. Always casual.", &ToggleFromMenu,
		nullptr, nullptr);

	GreatLobby::InstallGameHooks();
	return true;
}

extern "C" void __stdcall UNI2_AddonShutdown()
{
	GreatLobby::Suspend();
	ImHost::Detach();
}
