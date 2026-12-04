#include "GreatLobby/ImHost.h"

#include "Core/Boot/Compat.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/GameState.h"
#include "Game/Engine/SceneWatch.h"
#include "Game/Replays/ReplayFiles.h"
#include "Game/Stages/StageLibrary.h"
#include "Network/GameResults.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/Spectate/SpectateFeed.h"
#include "Network/Spectate/SpectateHost.h"
#include "Network/Spectate/SpectateViewer.h"
#include "Training/FrameStepper.h"

#include <Windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

// A copy of IM's host table: older IM builds handed addons a table that only lived during UNI2_AddonInit.
Uni2AddonHost g_hostCopy = {};
const Uni2AddonHost* g_host = nullptr;
std::string g_addonDir;
std::string g_gameDir;

constexpr int kMaxListeners = 8;
GameResults::Listener* g_listeners[kMaxListeners] = {};
int g_listenerCount = 0;

std::string WithSlash(std::string path)
{
	if (!path.empty() && path.back() != '\\' && path.back() != '/')
		path += '\\';

	return path;
}

void __stdcall OnGameStarted(void*)
{
	for (int i = 0; i < g_listenerCount; ++i)
		g_listeners[i]->OnGameStarted();
}

void __stdcall OnGameEnded(const Uni2GameResult* result, void*)
{
	if (result == nullptr)
		return;

	GameResults::Report report;
	report.ending = result->ending == UNI2_ENDING_OPPONENT_LEFT ? GameResults::Ending::OpponentLeft
		: result->ending == UNI2_ENDING_CONNECTION_LOST ? GameResults::Ending::ConnectionLost
		: GameResults::Ending::Decided;
	report.winner = result->winner;
	report.localSide = result->localSide;

	for (int side = 0; side < 2; ++side)
	{
		report.steamId[side] = result->steamId[side];
		report.chara[side] = result->chara[side];
	}

	if (result->record != nullptr && result->recordSize > 0)
		report.record.assign(result->record, result->record + result->recordSize);

	for (int i = 0; i < g_listenerCount; ++i)
		g_listeners[i]->OnGameEnded(report);
}

void VLog(int level, const char* format, va_list args)
{
	char text[2048] = {};
	vsnprintf_s(text, _TRUNCATE, format, args);

	if (g_host != nullptr)
		g_host->log(level, text);
}

}

// ---------------------------------------------------------------- ImHost

bool ImHost::Attach(const Uni2AddonHost* host, const char* addonDir)
{
	if (host == nullptr || host->apiVersion < kNeededApi)
		return false;

	g_hostCopy = *host;
	g_host = &g_hostCopy;
	g_addonDir = WithSlash(addonDir != nullptr ? addonDir : "");
	g_gameDir = WithSlash(host->gameDir != nullptr ? host->gameDir : "");
	g_host->registerGameEvents(&OnGameStarted, &OnGameEnded, nullptr);
	return true;
}

void ImHost::Detach()
{
	if (g_host == nullptr)
		return;

	g_host->setSessionBuilder(nullptr, nullptr);
	g_host->setCatchUp(nullptr, nullptr);
	g_host->setPresentSkip(nullptr, nullptr);
	g_host->setKeyboardModal(false);
	g_host = nullptr;
}

const Uni2AddonHost& ImHost::Get()
{
	return *g_host;
}

// ---------------------------------------------------------------- Core

void WriteLog(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	VLog(UNI2_LOG_INFO, format, args);
	va_end(args);
}

void WriteLogAt(LogLevel level, const char* format, ...)
{
	const int mapped = level == LogLevel::Warn ? UNI2_LOG_WARN
		: level == LogLevel::Error ? UNI2_LOG_ERROR
		: level == LogLevel::Debug ? UNI2_LOG_DEBUG
		: UNI2_LOG_INFO;

	va_list args;
	va_start(args, format);
	VLog(mapped, format, args);
	va_end(args);
}

std::string GetModDirectory()
{
	return g_gameDir;
}

std::string GetAddonDirectory()
{
	return g_addonDir;
}

uintptr_t RvaToAddress(uintptr_t rva)
{
	return g_host != nullptr ? g_host->rvaToAddress(rva) : 0;
}

bool IsReadableMemory(const void* address, size_t size)
{
	if (address == nullptr)
		return false;

	const uintptr_t end = reinterpret_cast<uintptr_t>(address) + size;
	uintptr_t at = reinterpret_cast<uintptr_t>(address);

	while (at < end)
	{
		MEMORY_BASIC_INFORMATION mbi = {};

		if (VirtualQuery(reinterpret_cast<const void*>(at), &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT)
			return false;

		const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
			PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

		if ((mbi.Protect & readable) == 0 || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0)
			return false;

		at = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
	}

	return true;
}

bool TryReadMemory(void* destination, const void* source, size_t size)
{
	return g_host != nullptr && g_host->readMemory(destination, reinterpret_cast<uintptr_t>(source), size);
}

bool TryWriteMemory(void* destination, const void* source, size_t size)
{
	return g_host != nullptr && g_host->writeMemory(reinterpret_cast<uintptr_t>(destination), source, size);
}

bool TryReadDword(const void* source, uint32_t& outValue)
{
	return TryReadMemory(&outValue, source, sizeof(outValue));
}

bool Compat::IsWine()
{
	static const bool wine = GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != nullptr;
	return wine;
}

const char* Compat::Describe()
{
	static char text[64] = {};

	if (text[0] == '\0')
	{
		using WineVersionFn = const char*(__cdecl*)();
		const auto version = reinterpret_cast<WineVersionFn>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version"));
		sprintf_s(text, "Wine %s", version != nullptr ? version() : "?");
	}

	return text;
}

void KeyboardCapture::SetModalScreen(bool active)
{
	if (g_host != nullptr)
		g_host->setKeyboardModal(active);
}

// ---------------------------------------------------------------- Game

uintptr_t CodeSignatures::Address(uintptr_t rva)
{
	return g_host != nullptr ? g_host->signatureAddress(rva) : 0;
}

uint32_t SceneWatch::Current()
{
	return g_host != nullptr ? static_cast<uint32_t>(g_host->getScene()) : 0;
}

// Stages below IM's first custom slot are always the game's own.
bool StageLibrary::IsGameStage(int number)
{
	constexpr int kFirstCustomStage = 28;
	return number >= 1 && number < kFirstCustomStage;
}

std::string ReplayFiles::GetFolder()
{
	char folder[MAX_PATH] = {};

	if (g_host == nullptr || !g_host->getReplayFolder(folder, sizeof(folder)))
		return std::string();

	return WithSlash(folder);
}

std::string ReplayFiles::SaveRecord(const std::vector<uint8_t>& record, const char* note, const std::string (&names)[2])
{
	char saved[MAX_PATH] = {};

	if (g_host == nullptr || record.empty() ||
		!g_host->saveReplayRecord(record.data(), record.size(), note, names[0].c_str(), names[1].c_str(), saved, sizeof(saved)))
		return std::string();

	return saved;
}

// ---------------------------------------------------------------- Network

namespace {

uint32_t ReadAt(uintptr_t address)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(address), value);
	return value;
}

bool ReadEndpoint(uintptr_t endpoint, NetLink::Endpoint& out)
{
	constexpr uint32_t kIndividualHigh = 0x01100001;

	if (ReadAt(endpoint + GameOffsets::kGgpoEndpointUdp) == 0)
		return false;

	const uint32_t low = ReadAt(endpoint + GameOffsets::kGgpoEndpointSteamLow);
	const uint32_t high = ReadAt(endpoint + GameOffsets::kGgpoEndpointSteamHigh);

	if (high != kIndividualHigh || low == 0)
		return false;

	out.id = (static_cast<uint64_t>(high) << 32) | low;
	out.state = ReadAt(endpoint + GameOffsets::kGgpoEndpointState);
	out.pending = static_cast<int>(ReadAt(endpoint + GameOffsets::kGgpoEndpointPendingOutput));
	out.ping = static_cast<int>(ReadAt(endpoint + GameOffsets::kGgpoEndpointRoundTrip));
	return true;
}

void ReadPlayers(uintptr_t session, NetLink::Snapshot& out)
{
	const uint32_t players = ReadAt(session + GameOffsets::kGgpoPlayerCount);
	const uint32_t endpoints = ReadAt(session + GameOffsets::kGgpoPlayerEndpoints);
	uint8_t synchronizing = 0;
	TryReadMemory(&synchronizing, reinterpret_cast<const void*>(session + GameOffsets::kGgpoSynchronizing), 1);

	out.players = static_cast<int>(players);
	out.spectators = static_cast<int>(ReadAt(session + GameOffsets::kGgpoSpectatorCount));
	out.synchronizing = synchronizing != 0;

	if (players < 1 || players > static_cast<uint32_t>(GameOffsets::kGgpoMostPlayers) || endpoints < 0x10000)
		return;

	for (uint32_t i = 0; i < players && !out.hasPeer; ++i)
		out.hasPeer = ReadEndpoint(endpoints + i * GameOffsets::kGgpoEndpointStride, out.peer);
}

uint64_t ReadLobby()
{
	uint32_t half[2] = {};

	if (!TryReadMemory(half, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSessionManagerLobbyId)),
		sizeof(half)))
		return 0;

	const uint64_t id = (static_cast<uint64_t>(half[1]) << 32) | half[0];
	return ((id >> 56) & 0xff) == 1 && ((id >> 52) & 0x0f) == 8 ? id : 0;
}

}

// The same reading IM's NetLink does: the game's GGPO session, its peer endpoint and the room lobby.
const NetLink::Snapshot& NetLink::Current()
{
	static Snapshot snapshot = {};
	snapshot = {};
	snapshot.session = ReadAt(RvaToAddress(GameOffsets::kGgpoSession));

	if (snapshot.session >= 0x10000)
	{
		const uint32_t vtable = ReadAt(snapshot.session);

		if (vtable == RvaToAddress(GameOffsets::kGgpoBackendVTable))
		{
			snapshot.backend = Backend_Players;
			ReadPlayers(snapshot.session, snapshot);
		}
		else if (vtable == RvaToAddress(GameOffsets::kGgpoSpectatorBackendVTable))
		{
			snapshot.backend = Backend_Spectator;
			snapshot.hasPeer = ReadEndpoint(snapshot.session + GameOffsets::kGgpoSpectatorHostEndpoint, snapshot.peer);
		}
		else if (vtable != 0)
		{
			snapshot.backend = Backend_Unknown;
		}
	}

	uint8_t active = 0;
	TryReadMemory(&active, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kNetplayActive)), 1);
	snapshot.netplayActive = active != 0;
	snapshot.netplayFrame = static_cast<int>(ReadAt(RvaToAddress(GameOffsets::kNetplayFrame)));
	snapshot.rollbacks = static_cast<int>(ReadAt(RvaToAddress(GameOffsets::kRollbackCount)));
	snapshot.lobby = ReadLobby();
	return snapshot;
}

uint64_t NetLink::Lobby()
{
	return Current().lobby;
}

void NetLog::Write(const char* format, ...)
{
	char text[1024] = {};
	va_list args;
	va_start(args, format);
	vsnprintf_s(text, _TRUNCATE, format, args);
	va_end(args);

	if (g_host != nullptr)
		g_host->log(UNI2_LOG_INFO, text);
}

void GameResults::AddListener(Listener* listener)
{
	if (listener == nullptr || g_listenerCount >= kMaxListeners)
		return;

	for (int i = 0; i < g_listenerCount; ++i)
	{
		if (g_listeners[i] == listener)
			return;
	}

	g_listeners[g_listenerCount++] = listener;
}

const char* GameResults::EndingName(Ending ending)
{
	switch (ending)
	{
	case Ending::Decided:
		return "decided";
	case Ending::OpponentLeft:
		return "opponent left";
	case Ending::ConnectionLost:
		return "connection lost";
	default:
		return "?";
	}
}

// ---------------------------------------------------------------- Spectating and frame pacing

namespace {

bool __stdcall BuildSession(void* holder, void* user)
{
	const auto fn = reinterpret_cast<SpectateViewer::SessionOverrideFn>(user);
	return fn != nullptr && fn(holder);
}

bool __stdcall CatchUp(void* user)
{
	const auto fn = reinterpret_cast<FrameStepper::CatchUpFn>(user);
	return fn != nullptr && fn();
}

}

bool SpectateViewer::Watch(uint64_t host)
{
	return g_host != nullptr && g_host->spectateWatch(host);
}

void SpectateViewer::Leave()
{
	if (g_host != nullptr)
		g_host->spectateLeave(false);
}

void SpectateViewer::LeaveToMenu()
{
	if (g_host != nullptr)
		g_host->spectateLeave(true);
}

SpectateViewer::State SpectateViewer::GetState()
{
	return g_host != nullptr ? static_cast<State>(g_host->getSpectateState()) : State_Idle;
}

void SpectateViewer::SetSessionOverride(SessionOverrideFn fn)
{
	if (g_host != nullptr)
		g_host->setSessionBuilder(fn != nullptr ? &BuildSession : nullptr, reinterpret_cast<void*>(fn));
}

bool SpectateHost::IsAllowed()
{
	return g_host != nullptr && g_host->getSpectatorsAllowed();
}

void SpectateHost::SetAllowed(bool allowed)
{
	if (g_host != nullptr)
		g_host->setSpectatorsAllowed(allowed);
}

int SpectateFeed::Newest()
{
	return g_host != nullptr ? g_host->getSpectateNewestFrame() : -1;
}

int SpectateFeed::Buffered()
{
	return g_host != nullptr ? g_host->getSpectateBufferedFrames() : 0;
}

void FrameStepper::SetCatchUp(CatchUpFn fn)
{
	if (g_host != nullptr)
		g_host->setCatchUp(fn != nullptr ? &CatchUp : nullptr, reinterpret_cast<void*>(fn));
}
