#pragma once

#include <string>
#include <vector>

// What happened in this lobby tonight: every finished set (anyone's), newest first, and this player's own
// count of sets and wins. Kept only while the player is in the lobby.
namespace SessionLog
{
	struct Entry
	{
		std::string time;      // "21:42"
		int table = 0;
		std::string nameA;
		std::string nameB;
		int scoreA = 0;
		int scoreB = 0;
		bool mine = false;
		std::string note;      // "Torneio · Semifinal", "" for a normal set
	};

	void Clear();
	void Add(const Entry& entry);
	const std::vector<Entry>& Entries();

	void CountMine(bool won);
	int MyGames();
	int MyWins();
}
