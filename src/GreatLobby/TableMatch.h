#pragma once


#include <cstdint>

// Starts a casual (player-kind) match between the two players seated at a Great Lobby table, without the
// game's room: the match data is written the way a room writes it, the Network scene is sent to battle
// through the room's own exit, and the GGPO session is built as a player session against the opponent's
// SteamID (the same session the game builds itself). Nothing here goes through the ranked path.
namespace TableMatch
{
	struct Plan
	{
		int table = 0;
		int side = 0;            // 0 = P1 (left), 1 = P2
		uint64_t opponent = 0;
		int32_t seed = 0;
		int chara[2] = {};       // game character index, by side
		int colour[2] = {};      // 0-based colour, by side
		int stage = 1;
		int bgm = 6;
		int winsNeeded = 2;   // the lobby's FT
	};

	void Install();

	bool Start(const Plan& plan);
	void Update();

	// True from Start until the game is back in a menu after the match.
	bool IsBusy();

	// True once, after a match (or a watched match) ended: the lobby should reopen on its own.
	bool TakeFinished(int& table);

	bool Watch(uint64_t host, int table);
	void StopWatching();
	bool IsWatching();

	// After each game: the score screen. The two players choose rematch (true) or back to the lobby (false).
	bool InPostGame();
	bool IsReturning();
	// Playing a table match (or on its post-game screen): the table being played, else 0.
	int PlayingTable();

	enum WatchStage
	{
		Watch_None,
		Watch_Waiting,   // between the set's games (or asking the host)
		Watch_Syncing,   // the match loads and fast-forwards to the live frame
		Watch_Live,
	};

	WatchStage CurrentWatchStage();
	// Stops watching; when the game is not on the Network menu, goes back to it the way players do.
	void LeaveWatch(int table);
	// The two players of the watched table (side 0 = P1) and their ranked records, for the names and ranks the
	// viewer's VS screen and HUD show.
	void SetWatchPlayers(uint64_t side0, uint64_t side1);
	void Choose(bool again);
	void RemoteChoice(uint64_t from, bool again);
	void PostGameState(int& scoreSide0, int& scoreSide1, int& myChoice, int& theirChoice, int& secondsLeft, int& winsNeeded,
		int& game);
	const Plan& CurrentPlan();

	// Score of the last finished set (side 0, side 1).
	void LastScore(int& a, int& b);
	// P2 takes P1's count of the set (P1 is the one source of the score, so both screens agree).
	void AdoptScore(uint64_t from, int game, int scoreSide0, int scoreSide1);

	const char* StatusText();
}
