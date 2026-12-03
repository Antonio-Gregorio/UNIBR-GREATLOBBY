#pragma once

#include <cstdint>
#include <string>
#include <vector>

// A single-elimination bracket for a lobby (2-16 players). The host keeps it and publishes it as lobby data
// ("tour"); everyone else only reads it. Byes go to the top seeds when the count is not a power of two.
namespace Tournament
{
	constexpr int kMostPlayers = 16;

	struct Match
	{
		uint64_t a = 0;
		uint64_t b = 0;        // 0 = bye: a goes through
		uint64_t winner = 0;
		int table = 0;         // the table it is being played on, 0 while waiting
	};

	struct Bracket
	{
		std::vector<std::vector<Match>> rounds;

		bool IsEmpty() const { return rounds.empty(); }
		uint64_t Champion() const;
	};

	// Shuffled with the seed so every run differs; byes are filled in at once.
	Bracket Build(std::vector<uint64_t> players, uint32_t seed);

	// The winner of the match between a and b (either order). False when no open match has both.
	bool Report(Bracket& bracket, uint64_t a, uint64_t b, uint64_t winner);

	// When every match of the last round has a winner, the next round is built from them. True if it did.
	bool Advance(Bracket& bracket);

	// Matches ready to be played (both players known, no winner, not on a table yet).
	std::vector<Match*> Waiting(Bracket& bracket);

	// Clears the table of a match that was on table `table` and did not finish (a player left the table).
	void FreeTable(Bracket& bracket, int table);

	std::string Encode(const Bracket& bracket);
	Bracket Decode(const std::string& text);

	// "Quartas", "Semifinal", "Final"...
	std::string RoundName(int round, int rounds);
}
