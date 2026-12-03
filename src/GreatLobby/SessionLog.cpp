#include "GreatLobby/SessionLog.h"

namespace {

constexpr size_t kMostEntries = 60;

std::vector<SessionLog::Entry> g_entries;
int g_games = 0;
int g_wins = 0;

}

void SessionLog::Clear()
{
	g_entries.clear();
	g_games = 0;
	g_wins = 0;
}

void SessionLog::Add(const Entry& entry)
{
	g_entries.insert(g_entries.begin(), entry);

	if (g_entries.size() > kMostEntries)
		g_entries.resize(kMostEntries);
}

const std::vector<SessionLog::Entry>& SessionLog::Entries()
{
	return g_entries;
}

void SessionLog::CountMine(bool won)
{
	++g_games;

	if (won)
		++g_wins;
}

int SessionLog::MyGames()
{
	return g_games;
}

int SessionLog::MyWins()
{
	return g_wins;
}
