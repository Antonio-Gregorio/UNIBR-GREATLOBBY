#pragma once

#include <string>

// Great Lobby's Steam side: finding, creating and joining lobbies, the members, the tables and the
// challenge protocol. All calls happen on the render thread; Steam callbacks are queued.
//
// Lobby data (written by the owner):  ugl_hub=1, ugl_v, name, host, tables, ft, cap, country, pop,
//                                      ping_loc, t1..t6 = "<steamA>,<steamB>,<state>"
// Member data:                         char, ping_loc
// Chat (one line per message):         ugl1|ch|<target>   challenge
//                                      ugl1|ok|<challenger>   accepted (the owner seats both)
//                                      ugl1|no|<challenger>   declined
//                                      ugl1|free|<table>   leave / release a table
namespace LobbyHub
{
	void Initialize();
	void Tick();

	void Refresh();
	void JoinLobby(const std::string& id);
	void CreateLobby();
	void LeaveLobby();

	void OpenMember(const std::string& id);
	void Challenge();
	void Accept();
	void Decline();
	void ReleaseTable(int number);

	void OpenPicker();
	void PickCharacter(const std::string& id);
	void PickColour(int colour);
	// An IM custom palette (file in UNI2-IM\\Palettes\\<character>) over the current colour; empty = none.
	void PickCustom(const std::string& file);
	void PickerBack();
	void CycleColour(int delta);

	// Queue mode: join or leave the host's queue.
	void ToggleQueue();

	// Table matches: "ready" on my table; when both are ready the owner sends "go" and both start.
	void Ready(int table);
	void ReadyMyTable();

	// Score screen: send my choice (rematch or back) to the opponent and keep the page data current.
	void PostGameChoice(bool again);
	void UpdatePostGame();
	void OnMatchFinished(int table);
	bool InLobby();

	// Leaves any lobby and returns to the browser (closing the screen, a disconnect).
	void Reset();

	void ShowNotice(const std::string& title, const std::string& text);

	void Watch(int number);
	// Stops watching the table (B on the spectator screen, or the set ended) and goes back to the lobby.
	void LeaveWatch();
	// Right + Start while watching: the chat panel over the match, open or closed.
	void ToggleWatchChat();
	// LB/RB pick a reaction in the watch chat panel, X sends it.
	void CycleReaction(int delta);
	void SendReaction();

	// One button: the queue in queue lobbies, otherwise a challenge to the free player with the lowest ping.
	void QuickMatch();
	// Steam's invite window (friends join through Great Lobby, never the game's own rooms).
	void Invite();
	void ShowHistory(bool open);
	void ShowTournament(bool open);
	void TournamentSignup();     // host: open the sign-up
	void TournamentJoin();       // anyone: in / out of the sign-up
	void TournamentStart();      // host: draw the bracket from who signed up
	void TournamentCancel();     // host
	void KickMember();           // host, on the open member card
	void MuteMember();
	void GiveHost();
	void ToggleAutoReady();

	// Lobby chat: a typed line (keyboard) or a quick phrase (pad / hitbox).
	void SendChat(const std::string& text);
	void SendDraft();

	// On-screen keyboard. Target "chat" sends the line on OK; "name" fills the lobby name.
	void OpenKeyboard(const std::string& target);
	void KeyboardType(const std::string& utf8);
	void KeyboardTypeCodepoint(unsigned codepoint);
	void KeyboardBackspace();
	void KeyboardShift();
	void KeyboardConfirm();
	void KeyboardCancel();

	void Toast(const std::string& text);

	// Button glyph style for every page: "xbox", "ps" (PlayStation) or "flat" (A B C D). Saved in me.ini.
	void SetGlyphs(const std::string& style);
}
