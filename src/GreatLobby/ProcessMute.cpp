#include "GreatLobby/ProcessMute.h"

#include "Core/logger.h"

#include <Windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>

namespace {

bool g_muted = false;
bool g_wasMutedBefore = false;

template <typename T>
void Drop(T*& object)
{
	if (object != nullptr)
		object->Release();

	object = nullptr;
}

ISimpleAudioVolume* OpenSessionVolume()
{
	IMMDeviceEnumerator* enumerator = nullptr;
	IMMDevice* device = nullptr;
	IAudioSessionManager* manager = nullptr;
	ISimpleAudioVolume* volume = nullptr;

	if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
			reinterpret_cast<void**>(&enumerator))) &&
		SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
		SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&manager))))
	{
		manager->GetSimpleAudioVolume(nullptr, FALSE, &volume);
	}

	Drop(manager);
	Drop(device);
	Drop(enumerator);
	return volume;
}

}

void ProcessMute::Set(bool mute)
{
	if (mute == g_muted)
		return;

	const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	ISimpleAudioVolume* volume = OpenSessionVolume();

	if (volume != nullptr)
	{
		if (mute)
		{
			BOOL before = FALSE;
			volume->GetMute(&before);
			g_wasMutedBefore = before != FALSE;
			volume->SetMute(TRUE, nullptr);
		}
		else if (!g_wasMutedBefore)
		{
			volume->SetMute(FALSE, nullptr);
		}

		volume->Release();
		g_muted = mute;
		LOG("GreatLobby: game audio %s", mute ? "muted while the watched match syncs" : "back on");
	}
	else
	{
		LOG("GreatLobby: the game's audio session could not be reached, so it is not muted");
		g_muted = mute;
	}

	if (com == S_OK || com == S_FALSE)
		CoUninitialize();
}
