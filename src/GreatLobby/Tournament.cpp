#include "GreatLobby/Tournament.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

bool HasPlayers(const Tournament::Match& match, uint64_t a, uint64_t b)
{
	return (match.a == a && match.b == b) || (match.a == b && match.b == a);
}

void ResolveByes(std::vector<Tournament::Match>& round)
{
	for (Tournament::Match& match : round)
	{
		if (match.winner == 0 && match.b == 0 && match.a != 0)
			match.winner = match.a;
		else if (match.winner == 0 && match.a == 0 && match.b != 0)
			match.winner = match.b;
	}
}

// Seed order for a bracket of `size` slots (1 vs size, 2 vs size-1, ...), so byes land on separate halves.
std::vector<int> SeedOrder(int size)
{
	std::vector<int> order = { 0 };

	while (static_cast<int>(order.size()) < size)
	{
		const int next = static_cast<int>(order.size()) * 2;
		std::vector<int> grown;

		for (int seed : order)
		{
			grown.push_back(seed);
			grown.push_back(next - 1 - seed);
		}

		order.swap(grown);
	}

	return order;
}

}

uint64_t Tournament::Bracket::Champion() const
{
	if (rounds.empty() || rounds.back().size() != 1)
		return 0;

	return rounds.back()[0].winner;
}

Tournament::Bracket Tournament::Build(std::vector<uint64_t> players, uint32_t seed)
{
	Bracket bracket;
	players.erase(std::remove(players.begin(), players.end(), 0ull), players.end());

	if (players.size() > static_cast<size_t>(kMostPlayers))
		players.resize(kMostPlayers);

	if (players.size() < 2)
		return bracket;

	// Fisher-Yates with a small LCG: same seed, same draw on every machine (only the host draws anyway).
	uint32_t state = seed | 1u;

	for (size_t i = players.size() - 1; i > 0; --i)
	{
		state = state * 1664525u + 1013904223u;
		std::swap(players[i], players[state % (i + 1)]);
	}

	int size = 2;

	while (size < static_cast<int>(players.size()))
		size *= 2;

	const std::vector<int> order = SeedOrder(size);
	std::vector<Match> first;

	for (int i = 0; i < size; i += 2)
	{
		Match match;
		const int left = order[i];
		const int right = order[i + 1];
		match.a = left < static_cast<int>(players.size()) ? players[left] : 0;
		match.b = right < static_cast<int>(players.size()) ? players[right] : 0;
		first.push_back(match);
	}

	ResolveByes(first);
	bracket.rounds.push_back(first);
	Advance(bracket);
	return bracket;
}

bool Tournament::Report(Bracket& bracket, uint64_t a, uint64_t b, uint64_t winner)
{
	if (bracket.rounds.empty() || (winner != a && winner != b))
		return false;

	for (Match& match : bracket.rounds.back())
	{
		if (match.winner == 0 && HasPlayers(match, a, b))
		{
			match.winner = winner;
			match.table = 0;
			return true;
		}
	}

	return false;
}

bool Tournament::Advance(Bracket& bracket)
{
	if (bracket.rounds.empty())
		return false;

	const std::vector<Match>& last = bracket.rounds.back();

	if (last.size() <= 1)
		return false;

	for (const Match& match : last)
	{
		if (match.winner == 0)
			return false;
	}

	std::vector<Match> next;

	for (size_t i = 0; i + 1 < last.size(); i += 2)
	{
		Match match;
		match.a = last[i].winner;
		match.b = last[i + 1].winner;
		next.push_back(match);
	}

	ResolveByes(next);
	bracket.rounds.push_back(next);
	Advance(bracket);
	return true;
}

std::vector<Tournament::Match*> Tournament::Waiting(Bracket& bracket)
{
	std::vector<Match*> waiting;

	if (bracket.rounds.empty())
		return waiting;

	for (Match& match : bracket.rounds.back())
	{
		if (match.winner == 0 && match.a != 0 && match.b != 0 && match.table == 0)
			waiting.push_back(&match);
	}

	return waiting;
}

void Tournament::FreeTable(Bracket& bracket, int table)
{
	if (bracket.rounds.empty() || table == 0)
		return;

	for (Match& match : bracket.rounds.back())
	{
		if (match.table == table && match.winner == 0)
			match.table = 0;
	}
}

// "a,b,w,t;a,b,w,t|a,b,w,t" with ids in hex.
std::string Tournament::Encode(const Bracket& bracket)
{
	std::string text;

	for (size_t r = 0; r < bracket.rounds.size(); ++r)
	{
		if (r > 0)
			text += "|";

		for (size_t m = 0; m < bracket.rounds[r].size(); ++m)
		{
			const Match& match = bracket.rounds[r][m];
			char part[96] = {};
			sprintf_s(part, "%s%llx,%llx,%llx,%d", m > 0 ? ";" : "", static_cast<unsigned long long>(match.a),
				static_cast<unsigned long long>(match.b), static_cast<unsigned long long>(match.winner), match.table);
			text += part;
		}
	}

	return text;
}

Tournament::Bracket Tournament::Decode(const std::string& text)
{
	Bracket bracket;
	size_t at = 0;

	while (at < text.size())
	{
		const size_t end = (std::min)(text.find('|', at), text.size());
		const std::string roundText = text.substr(at, end - at);
		std::vector<Match> round;
		size_t m = 0;

		while (m < roundText.size())
		{
			const size_t stop = (std::min)(roundText.find(';', m), roundText.size());
			const std::string part = roundText.substr(m, stop - m);
			unsigned long long a = 0, b = 0, w = 0;
			int table = 0;

			if (sscanf_s(part.c_str(), "%llx,%llx,%llx,%d", &a, &b, &w, &table) == 4)
			{
				Match match;
				match.a = a;
				match.b = b;
				match.winner = w;
				match.table = table;
				round.push_back(match);
			}

			m = stop + 1;
		}

		if (!round.empty())
			bracket.rounds.push_back(round);

		at = end + 1;
	}

	return bracket;
}

std::string Tournament::RoundName(int round, int rounds)
{
	const int fromEnd = rounds - 1 - round;

	if (fromEnd == 0)
		return "Final";

	if (fromEnd == 1)
		return "Semifinal";

	if (fromEnd == 2)
		return "Quartas";

	if (fromEnd == 3)
		return "Oitavas";

	return "Rodada " + std::to_string(round + 1);
}
