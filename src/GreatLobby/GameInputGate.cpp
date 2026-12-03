#include "GreatLobby/GameInputGate.h"

#include "Core/logger.h"
#include "Hooks/ImportPatch.h"

#include <Windows.h>

#include <atomic>
#include <cstring>

namespace {

struct XPad
{
	WORD buttons;
	BYTE leftTrigger;
	BYTE rightTrigger;
	SHORT thumbLX;
	SHORT thumbLY;
	SHORT thumbRX;
	SHORT thumbRY;
};

struct XState
{
	DWORD packet;
	XPad pad;
};

using XInputGetState_t = DWORD(WINAPI*)(DWORD, XState*);

constexpr int kSlots = 4;
constexpr BYTE kTriggerThreshold = 30;

XInputGetState_t g_original = nullptr;
std::atomic<bool> g_closed{ false };
std::atomic<bool> g_draining[kSlots] = {};
bool g_installed = false;

bool AnyInput(const XPad& pad)
{
	return pad.buttons != 0 || pad.leftTrigger > kTriggerThreshold || pad.rightTrigger > kTriggerThreshold;
}

DWORD WINAPI GatedGetState(DWORD slot, XState* state)
{
	const DWORD result = g_original(slot, state);

	if (result != ERROR_SUCCESS || state == nullptr || slot >= kSlots)
		return result;

	if (g_closed.load(std::memory_order_relaxed))
	{
		g_draining[slot].store(true, std::memory_order_relaxed);
		memset(&state->pad, 0, sizeof(state->pad));
		return result;
	}

	if (!g_draining[slot].load(std::memory_order_relaxed))
		return result;

	if (AnyInput(state->pad))
	{
		memset(&state->pad, 0, sizeof(state->pad));
		return result;
	}

	g_draining[slot].store(false, std::memory_order_relaxed);
	return result;
}

}

// The game may import XInputGetState by ordinal, so the slot is found by the address the loader put in it.
static void** FindSlotByAddress(HMODULE module, const char* dllName, void* target)
{
	const auto base = reinterpret_cast<uint8_t*>(module);
	const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);

	if (dos->e_magic != IMAGE_DOS_SIGNATURE)
		return nullptr;

	const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
	const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];

	if (directory.VirtualAddress == 0)
		return nullptr;

	for (auto entry = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); entry->Name != 0; ++entry)
	{
		if (_stricmp(reinterpret_cast<const char*>(base + entry->Name), dllName) != 0)
			continue;

		for (auto slot = reinterpret_cast<void**>(base + entry->FirstThunk); *slot != nullptr; ++slot)
		{
			if (*slot == target)
				return slot;
		}
	}

	return nullptr;
}

static bool PatchByAddress()
{
	const HMODULE xinput = GetModuleHandleA("xinput1_3.dll");

	if (xinput == nullptr)
		return false;

	void* const real = reinterpret_cast<void*>(GetProcAddress(xinput, "XInputGetState"));
	void** const slot = real != nullptr ? FindSlotByAddress(GetModuleHandleA(nullptr), "XINPUT1_3.dll", real) : nullptr;

	if (slot == nullptr)
		return false;

	DWORD protection = 0;

	if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection))
		return false;

	g_original = reinterpret_cast<XInputGetState_t>(real);
	*slot = reinterpret_cast<void*>(&GatedGetState);
	VirtualProtect(slot, sizeof(void*), protection, &protection);
	return true;
}

bool GameInputGate::Install()
{
	if (g_installed)
		return true;

	void* original = nullptr;

	if (ImportPatch::Replace(GetModuleHandleA(nullptr), "XINPUT1_3.dll", "XInputGetState",
			reinterpret_cast<void*>(&GatedGetState), &original) && original != nullptr)
	{
		g_original = reinterpret_cast<XInputGetState_t>(original);
	}
	else if (!PatchByAddress())
	{
		LOG("GreatLobby: the game's XInputGetState import could not be patched, the pad stays live behind the lobby");
		return false;
	}

	g_installed = true;
	LOG("GreatLobby: pad gate installed on the game's XInputGetState import");
	return true;
}

void GameInputGate::SetClosed(bool closed)
{
	g_closed.store(closed, std::memory_order_relaxed);
}

bool GameInputGate::ReadPad(int slot, Pad& out)
{
	static XInputGetState_t real = nullptr;

	if (real == nullptr)
	{
		real = g_original;

		if (real == nullptr)
		{
			HMODULE module = GetModuleHandleA("xinput1_3.dll");

			if (module == nullptr)
				module = LoadLibraryA("xinput1_3.dll");

			if (module != nullptr)
				real = reinterpret_cast<XInputGetState_t>(GetProcAddress(module, "XInputGetState"));
		}
	}

	XState state = {};

	if (real == nullptr || real(static_cast<DWORD>(slot), &state) != ERROR_SUCCESS)
		return false;

	out.buttons = state.pad.buttons;
	out.leftX = state.pad.thumbLX;
	out.leftY = state.pad.thumbLY;
	return true;
}
