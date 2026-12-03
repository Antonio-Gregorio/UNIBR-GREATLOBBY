#pragma once

#include <cstdint>
#include <string>

// The Steamworks calls Great Lobby needs, resolved from the game's own steam_api.dll (flat API).
namespace SteamLobbyApi
{
	enum LobbyType
	{
		LobbyType_Private = 0,
		LobbyType_FriendsOnly = 1,
		LobbyType_Public = 2,
		LobbyType_Invisible = 3,
	};

	constexpr int kCallbackLobbyEnter = 504;
	constexpr int kCallbackLobbyDataUpdate = 505;
	constexpr int kCallbackLobbyChatUpdate = 506;
	constexpr int kCallbackLobbyChatMsg = 507;
	constexpr int kCallbackLobbyMatchList = 510;
	constexpr int kCallbackLobbyCreated = 513;

	constexpr int kPingUnknown = -1;

	bool Initialize();

	uint64_t SelfId();
	std::string SelfName();
	std::string NameOf(uint64_t user);
	std::string Country();

	// Asynchronous calls return a handle; Poll* reports when Steam answered.
	uint64_t CreateLobby(LobbyType type, int maxMembers);
	uint64_t RequestLobbyList(const char* key, const char* value, int maxResults);
	uint64_t JoinLobby(uint64_t lobby);
	void LeaveLobby(uint64_t lobby);

	// Done: true once Steam answered. failed: no answer (I/O failure) or a bad result.
	bool PollCreated(uint64_t call, bool& failed, uint64_t& lobby);
	bool PollList(uint64_t call, bool& failed, int& count);
	bool PollEntered(uint64_t call, bool& failed, uint64_t& lobby);

	uint64_t LobbyAt(int index);

	std::string LobbyData(uint64_t lobby, const char* key);
	bool SetLobbyData(uint64_t lobby, const char* key, const char* value);
	std::string MemberData(uint64_t lobby, uint64_t member, const char* key);
	bool SetMemberData(uint64_t lobby, const char* key, const char* value);

	int MemberCount(uint64_t lobby);
	uint64_t MemberAt(uint64_t lobby, int index);
	int MemberLimit(uint64_t lobby);
	uint64_t Owner(uint64_t lobby);
	// Hands the lobby to another member (only the current owner can).
	bool SetOwner(uint64_t lobby, uint64_t member);

	// Steam's invite window; the invite carries a connect string ("+great_lobby <id>"), which the game itself
	// ignores and Great Lobby reads (GameRichPresenceJoinRequested, 337), so the game never sees our lobby.
	bool OpenInviteDialog(const char* connect);
	bool SetRichPresence(const char* key, const char* value);
	// The game's launch command line (Steam puts the connect string there when it starts the game from an invite).
	std::string LaunchCommandLine();

	constexpr int kCallbackRichPresenceJoinRequested = 337;

	bool SendChat(uint64_t lobby, const std::string& text);
	bool ReadChat(uint64_t lobby, int chatId, uint64_t& from, std::string& text);

	// Steam Datagram Relay ping locations: "" until the relay network answered.
	void StartRelayNetwork();
	std::string LocalPingLocation();
	int EstimatePing(const std::string& location);

	// Registers a callback object straight with Steam (not through the game's filtered import).
	bool RegisterCallback(void* callbackBase, int id);
}
