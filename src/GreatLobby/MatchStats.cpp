#include "GreatLobby/MatchStats.h"

#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "GreatLobby/ImHost.h"
#include "GreatLobby/TableMatch.h"
#include "Network/GameResults.h"
#include "Network/NetLog.h"

#include <Windows.h>

namespace {

constexpr double kSlowFrameMs = 20.0;
constexpr double kLongGapMs = 1000.0;   // longer than this is a loading screen or the window in the background

struct Game
{
	bool running = false;
	int table = 0;
	int frames = 0;
	int slowFrames = 0;
	double worstFrameMs = 0.0;
	double lobbyMs = 0.0;
	double worstLobbyMs = 0.0;
	int events = 0;
	int held = 0;
	int watchersMost = 0;
	int liveTablesMost = 0;
	uint32_t rollbacksAtStart = 0;
	uint64_t uploadAtStart = 0;
};

Game g_game;
LARGE_INTEGER g_lastFrame = {};
LARGE_INTEGER g_frequency = {};
int g_watchers = 0;
int g_liveTables = 0;

uint32_t RollbackCount()
{
	uint32_t count = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kRollbackCount)), count);
	return count;
}

uint64_t UploadBytes()
{
	const Uni2AddonHost& host = ImHost::Get();
	return host.getSpectateUploadBytes != nullptr ? host.getSpectateUploadBytes() : 0;
}

class Listener final : public GameResults::Listener
{
public:
	void OnGameStarted() override
	{
		const int table = TableMatch::PlayingTable();

		g_game = Game();

		if (table == 0)
			return;

		g_game.running = true;
		g_game.table = table;
		g_game.rollbacksAtStart = RollbackCount();
		g_game.uploadAtStart = UploadBytes();
		g_lastFrame.QuadPart = 0;
	}

	void OnGameEnded(const GameResults::Report&) override
	{
		if (!g_game.running)
			return;

		const Game game = g_game;
		g_game = Game();

		const double avgLobby = game.frames > 0 ? game.lobbyMs / game.frames : 0.0;
		const uint64_t uploaded = UploadBytes() - game.uploadAtStart;

		NetLog::Write("great lobby game stats: table %d of %d live, %d frames, worst %.1f ms, %d over %.0f ms, "
			"lobby %.2f ms avg (worst %.2f ms), %d lobby events (%d held for later), %d watching, %llu KB to watchers, "
			"rollbacks +%u",
			game.table, game.liveTablesMost, game.frames, game.worstFrameMs, game.slowFrames, kSlowFrameMs, avgLobby,
			game.worstLobbyMs, game.events, game.held, game.watchersMost,
			static_cast<unsigned long long>(uploaded / 1024), RollbackCount() - game.rollbacksAtStart);
	}
};

Listener g_listener;

}

void MatchStats::Install()
{
	QueryPerformanceFrequency(&g_frequency);
	GameResults::AddListener(&g_listener);
}

void MatchStats::OnFrame(double lobbyMs)
{
	if (!g_game.running)
		return;

	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);

	if (g_lastFrame.QuadPart != 0 && g_frequency.QuadPart != 0)
	{
		const double gap = static_cast<double>(now.QuadPart - g_lastFrame.QuadPart) * 1000.0 /
			static_cast<double>(g_frequency.QuadPart);

		if (gap < kLongGapMs)
		{
			++g_game.frames;
			g_game.slowFrames += gap > kSlowFrameMs ? 1 : 0;
			g_game.worstFrameMs = gap > g_game.worstFrameMs ? gap : g_game.worstFrameMs;
			g_game.lobbyMs += lobbyMs;
			g_game.worstLobbyMs = lobbyMs > g_game.worstLobbyMs ? lobbyMs : g_game.worstLobbyMs;
		}
	}

	g_lastFrame = now;
	g_game.watchersMost = g_watchers > g_game.watchersMost ? g_watchers : g_game.watchersMost;
	g_game.liveTablesMost = g_liveTables > g_game.liveTablesMost ? g_liveTables : g_game.liveTablesMost;
}

void MatchStats::OnLobbyEvent(bool held)
{
	if (!g_game.running)
		return;

	++g_game.events;
	g_game.held += held ? 1 : 0;
}

void MatchStats::SetLobbyLoad(int watchers, int liveTables)
{
	g_watchers = watchers;
	g_liveTables = liveTables;
}
