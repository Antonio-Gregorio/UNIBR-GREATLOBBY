#include "GreatLobby/SteamLobbyApi.h"

#include "Core/logger.h"

#include <Windows.h>

#include <cstring>

namespace {

struct PingLocation
{
	uint8_t data[512];
};

#pragma pack(push, 8)
struct LobbyCreated
{
	int32_t result;
	uint64_t lobby;
};

struct LobbyMatchList
{
	uint32_t count;
};

struct LobbyEnter
{
	uint64_t lobby;
	uint32_t permissions;
	bool locked;
	uint32_t response;
};
#pragma pack(pop)

constexpr int kResultOk = 1;
constexpr uint32_t kEnterSuccess = 1;
constexpr int kComparisonEqual = 0;
constexpr int kDistanceWorldwide = 3;
constexpr int kChatEntryMessage = 1;

using Accessor_t = void*(__cdecl*)();

using GetSteamId_t = uint64_t(__cdecl*)(void*);
using GetPersonaName_t = const char*(__cdecl*)(void*);
using GetFriendPersonaName_t = const char*(__cdecl*)(void*, uint64_t);
using GetIPCountry_t = const char*(__cdecl*)(void*);
using SetLobbyOwner_t = bool(__cdecl*)(void*, uint64_t, uint64_t);
using InviteConnect_t = void(__cdecl*)(void*, const char*);
using SetRichPresence_t = bool(__cdecl*)(void*, const char*, const char*);
using GetLaunchCommandLine_t = int(__cdecl*)(void*, char*, int);
using IsAPICallCompleted_t = bool(__cdecl*)(void*, uint64_t, bool*);
using GetAPICallResult_t = bool(__cdecl*)(void*, uint64_t, void*, int, int, bool*);

using CreateLobby_t = uint64_t(__cdecl*)(void*, int, int);
using RequestLobbyList_t = uint64_t(__cdecl*)(void*);
using AddStringFilter_t = void(__cdecl*)(void*, const char*, const char*, int);
using AddDistanceFilter_t = void(__cdecl*)(void*, int);
using AddResultCountFilter_t = void(__cdecl*)(void*, int);
using GetLobbyByIndex_t = uint64_t(__cdecl*)(void*, int);
using JoinLobby_t = uint64_t(__cdecl*)(void*, uint64_t);
using LeaveLobby_t = void(__cdecl*)(void*, uint64_t);
using GetLobbyData_t = const char*(__cdecl*)(void*, uint64_t, const char*);
using SetLobbyData_t = bool(__cdecl*)(void*, uint64_t, const char*, const char*);
using GetLobbyMemberData_t = const char*(__cdecl*)(void*, uint64_t, uint64_t, const char*);
using SetLobbyMemberData_t = void(__cdecl*)(void*, uint64_t, const char*, const char*);
using GetNumLobbyMembers_t = int(__cdecl*)(void*, uint64_t);
using GetLobbyMemberByIndex_t = uint64_t(__cdecl*)(void*, uint64_t, int);
using GetLobbyMemberLimit_t = int(__cdecl*)(void*, uint64_t);
using GetLobbyOwner_t = uint64_t(__cdecl*)(void*, uint64_t);
using SetLobbyJoinable_t = bool(__cdecl*)(void*, uint64_t, bool);
using SendLobbyChatMsg_t = bool(__cdecl*)(void*, uint64_t, const void*, int);
using GetLobbyChatEntry_t = int(__cdecl*)(void*, uint64_t, int, uint64_t*, void*, int, int*);

using InitRelayNetworkAccess_t = void(__cdecl*)(void*);
using GetLocalPingLocation_t = float(__cdecl*)(void*, PingLocation*);
using ConvertPingLocationToString_t = void(__cdecl*)(void*, const PingLocation*, char*, int);
using ParsePingLocationString_t = bool(__cdecl*)(void*, const char*, PingLocation*);
using EstimatePingTimeFromLocalHost_t = int(__cdecl*)(void*, const PingLocation*);

using RegisterCallback_t = void(__cdecl*)(void*, int);

HMODULE g_steam = nullptr;
bool g_ready = false;

Accessor_t g_user = nullptr;
Accessor_t g_friends = nullptr;
Accessor_t g_utils = nullptr;
Accessor_t g_matchmaking = nullptr;
Accessor_t g_networkingUtils = nullptr;

GetSteamId_t g_getSteamId = nullptr;
GetPersonaName_t g_getPersonaName = nullptr;
GetFriendPersonaName_t g_getFriendPersonaName = nullptr;
GetIPCountry_t g_getIPCountry = nullptr;
IsAPICallCompleted_t g_isCallCompleted = nullptr;
GetAPICallResult_t g_getCallResult = nullptr;

CreateLobby_t g_createLobby = nullptr;
RequestLobbyList_t g_requestLobbyList = nullptr;
AddStringFilter_t g_addStringFilter = nullptr;
AddDistanceFilter_t g_addDistanceFilter = nullptr;
AddResultCountFilter_t g_addResultCountFilter = nullptr;
GetLobbyByIndex_t g_getLobbyByIndex = nullptr;
JoinLobby_t g_joinLobby = nullptr;
LeaveLobby_t g_leaveLobby = nullptr;
GetLobbyData_t g_getLobbyData = nullptr;
SetLobbyData_t g_setLobbyData = nullptr;
GetLobbyMemberData_t g_getMemberData = nullptr;
SetLobbyMemberData_t g_setMemberData = nullptr;
GetNumLobbyMembers_t g_getNumMembers = nullptr;
GetLobbyMemberByIndex_t g_getMemberByIndex = nullptr;
GetLobbyMemberLimit_t g_getMemberLimit = nullptr;
GetLobbyOwner_t g_getOwner = nullptr;
SetLobbyJoinable_t g_setJoinable = nullptr;
SendLobbyChatMsg_t g_sendChat = nullptr;
GetLobbyChatEntry_t g_getChatEntry = nullptr;

InitRelayNetworkAccess_t g_initRelay = nullptr;
GetLocalPingLocation_t g_getLocalPing = nullptr;
ConvertPingLocationToString_t g_pingToString = nullptr;
ParsePingLocationString_t g_parsePing = nullptr;
EstimatePingTimeFromLocalHost_t g_estimatePing = nullptr;

RegisterCallback_t g_registerCallback = nullptr;
Accessor_t g_apps = nullptr;
SetLobbyOwner_t g_setOwner = nullptr;
InviteConnect_t g_inviteConnect = nullptr;
SetRichPresence_t g_setRichPresence = nullptr;
GetLaunchCommandLine_t g_launchCommandLine = nullptr;

template <typename T>
void Resolve(T& out, const char* name)
{
	out = reinterpret_cast<T>(GetProcAddress(g_steam, name));
}

void* Get(Accessor_t accessor)
{
	return accessor != nullptr ? accessor() : nullptr;
}

std::string Safe(const char* text)
{
	return text != nullptr ? std::string(text) : std::string();
}

template <typename T>
bool PollResult(uint64_t call, int callback, T& out, bool& failed)
{
	failed = false;
	void* const utils = Get(g_utils);

	if (utils == nullptr || call == 0 || g_isCallCompleted == nullptr || g_getCallResult == nullptr)
	{
		failed = true;
		return true;
	}

	bool ioFailure = false;

	if (!g_isCallCompleted(utils, call, &ioFailure))
		return false;

	if (!g_getCallResult(utils, call, &out, static_cast<int>(sizeof(T)), callback, &ioFailure) || ioFailure)
		failed = true;

	return true;
}

}

bool SteamLobbyApi::Initialize()
{
	if (g_ready)
		return true;

	g_steam = GetModuleHandleA("steam_api.dll");

	if (g_steam == nullptr)
		return false;

	Resolve(g_user, "SteamAPI_SteamUser_v021");
	Resolve(g_friends, "SteamAPI_SteamFriends_v017");
	Resolve(g_utils, "SteamAPI_SteamUtils_v010");
	Resolve(g_matchmaking, "SteamAPI_SteamMatchmaking_v009");
	Resolve(g_networkingUtils, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004");

	Resolve(g_getSteamId, "SteamAPI_ISteamUser_GetSteamID");
	Resolve(g_getPersonaName, "SteamAPI_ISteamFriends_GetPersonaName");
	Resolve(g_getFriendPersonaName, "SteamAPI_ISteamFriends_GetFriendPersonaName");
	Resolve(g_getIPCountry, "SteamAPI_ISteamUtils_GetIPCountry");
	Resolve(g_isCallCompleted, "SteamAPI_ISteamUtils_IsAPICallCompleted");
	Resolve(g_getCallResult, "SteamAPI_ISteamUtils_GetAPICallResult");

	Resolve(g_createLobby, "SteamAPI_ISteamMatchmaking_CreateLobby");
	Resolve(g_requestLobbyList, "SteamAPI_ISteamMatchmaking_RequestLobbyList");
	Resolve(g_addStringFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter");
	Resolve(g_addDistanceFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter");
	Resolve(g_addResultCountFilter, "SteamAPI_ISteamMatchmaking_AddRequestLobbyListResultCountFilter");
	Resolve(g_getLobbyByIndex, "SteamAPI_ISteamMatchmaking_GetLobbyByIndex");
	Resolve(g_joinLobby, "SteamAPI_ISteamMatchmaking_JoinLobby");
	Resolve(g_leaveLobby, "SteamAPI_ISteamMatchmaking_LeaveLobby");
	Resolve(g_getLobbyData, "SteamAPI_ISteamMatchmaking_GetLobbyData");
	Resolve(g_setLobbyData, "SteamAPI_ISteamMatchmaking_SetLobbyData");
	Resolve(g_getMemberData, "SteamAPI_ISteamMatchmaking_GetLobbyMemberData");
	Resolve(g_setMemberData, "SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
	Resolve(g_getNumMembers, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");
	Resolve(g_getMemberByIndex, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
	Resolve(g_getMemberLimit, "SteamAPI_ISteamMatchmaking_GetLobbyMemberLimit");
	Resolve(g_getOwner, "SteamAPI_ISteamMatchmaking_GetLobbyOwner");
	Resolve(g_setJoinable, "SteamAPI_ISteamMatchmaking_SetLobbyJoinable");
	Resolve(g_sendChat, "SteamAPI_ISteamMatchmaking_SendLobbyChatMsg");
	Resolve(g_getChatEntry, "SteamAPI_ISteamMatchmaking_GetLobbyChatEntry");

	Resolve(g_initRelay, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess");
	Resolve(g_getLocalPing, "SteamAPI_ISteamNetworkingUtils_GetLocalPingLocation");
	Resolve(g_pingToString, "SteamAPI_ISteamNetworkingUtils_ConvertPingLocationToString");
	Resolve(g_parsePing, "SteamAPI_ISteamNetworkingUtils_ParsePingLocationString");
	Resolve(g_estimatePing, "SteamAPI_ISteamNetworkingUtils_EstimatePingTimeFromLocalHost");

	Resolve(g_registerCallback, "SteamAPI_RegisterCallback");
	Resolve(g_apps, "SteamAPI_SteamApps_v008");
	Resolve(g_setOwner, "SteamAPI_ISteamMatchmaking_SetLobbyOwner");
	Resolve(g_inviteConnect, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialogConnectString");
	Resolve(g_setRichPresence, "SteamAPI_ISteamFriends_SetRichPresence");
	Resolve(g_launchCommandLine, "SteamAPI_ISteamApps_GetLaunchCommandLine");

	g_ready = g_matchmaking != nullptr && g_createLobby != nullptr && g_requestLobbyList != nullptr && g_joinLobby != nullptr &&
		g_utils != nullptr && g_isCallCompleted != nullptr && g_getCallResult != nullptr && g_friends != nullptr;

	LOG("GreatLobby: Steam lobby API %s (ping %s)", g_ready ? "resolved" : "MISSING",
		g_estimatePing != nullptr && g_parsePing != nullptr ? "available" : "missing");
	return g_ready;
}

uint64_t SteamLobbyApi::SelfId()
{
	void* const user = Get(g_user);
	return user != nullptr && g_getSteamId != nullptr ? g_getSteamId(user) : 0;
}

std::string SteamLobbyApi::SelfName()
{
	void* const friends = Get(g_friends);
	return friends != nullptr && g_getPersonaName != nullptr ? Safe(g_getPersonaName(friends)) : std::string();
}

std::string SteamLobbyApi::NameOf(uint64_t user)
{
	void* const friends = Get(g_friends);
	return friends != nullptr && g_getFriendPersonaName != nullptr ? Safe(g_getFriendPersonaName(friends, user)) : std::string();
}

std::string SteamLobbyApi::Country()
{
	void* const utils = Get(g_utils);
	return utils != nullptr && g_getIPCountry != nullptr ? Safe(g_getIPCountry(utils)) : std::string();
}

uint64_t SteamLobbyApi::CreateLobby(LobbyType type, int maxMembers)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr ? g_createLobby(matchmaking, static_cast<int>(type), maxMembers) : 0;
}

uint64_t SteamLobbyApi::RequestLobbyList(const char* key, const char* value, int maxResults)
{
	void* const matchmaking = Get(g_matchmaking);

	if (matchmaking == nullptr)
		return 0;

	if (g_addStringFilter != nullptr)
		g_addStringFilter(matchmaking, key, value, kComparisonEqual);

	if (g_addDistanceFilter != nullptr)
		g_addDistanceFilter(matchmaking, kDistanceWorldwide);

	if (g_addResultCountFilter != nullptr)
		g_addResultCountFilter(matchmaking, maxResults);

	return g_requestLobbyList(matchmaking);
}

uint64_t SteamLobbyApi::JoinLobby(uint64_t lobby)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && lobby != 0 ? g_joinLobby(matchmaking, lobby) : 0;
}

void SteamLobbyApi::LeaveLobby(uint64_t lobby)
{
	void* const matchmaking = Get(g_matchmaking);

	if (matchmaking != nullptr && g_leaveLobby != nullptr && lobby != 0)
		g_leaveLobby(matchmaking, lobby);
}

bool SteamLobbyApi::PollCreated(uint64_t call, bool& failed, uint64_t& lobby)
{
	LobbyCreated result = {};

	if (!PollResult(call, kCallbackLobbyCreated, result, failed))
		return false;

	failed = failed || result.result != kResultOk || result.lobby == 0;
	lobby = result.lobby;
	return true;
}

bool SteamLobbyApi::PollList(uint64_t call, bool& failed, int& count)
{
	LobbyMatchList result = {};

	if (!PollResult(call, kCallbackLobbyMatchList, result, failed))
		return false;

	count = static_cast<int>(result.count);
	return true;
}

bool SteamLobbyApi::PollEntered(uint64_t call, bool& failed, uint64_t& lobby)
{
	LobbyEnter result = {};

	if (!PollResult(call, kCallbackLobbyEnter, result, failed))
		return false;

	failed = failed || result.response != kEnterSuccess;
	lobby = result.lobby;
	return true;
}

uint64_t SteamLobbyApi::LobbyAt(int index)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getLobbyByIndex != nullptr ? g_getLobbyByIndex(matchmaking, index) : 0;
}

std::string SteamLobbyApi::LobbyData(uint64_t lobby, const char* key)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getLobbyData != nullptr && lobby != 0 ? Safe(g_getLobbyData(matchmaking, lobby, key))
		: std::string();
}

bool SteamLobbyApi::SetLobbyData(uint64_t lobby, const char* key, const char* value)
{
	void* const matchmaking = Get(g_matchmaking);

	if (matchmaking == nullptr || g_setLobbyData == nullptr || lobby == 0)
		return false;

	// Steam sends every write to every member, even an unchanged one.
	if (LobbyData(lobby, key) == (value != nullptr ? value : ""))
		return true;

	return g_setLobbyData(matchmaking, lobby, key, value);
}

std::string SteamLobbyApi::MemberData(uint64_t lobby, uint64_t member, const char* key)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getMemberData != nullptr && lobby != 0
		? Safe(g_getMemberData(matchmaking, lobby, member, key)) : std::string();
}

bool SteamLobbyApi::SetMemberData(uint64_t lobby, const char* key, const char* value)
{
	void* const matchmaking = Get(g_matchmaking);

	if (matchmaking == nullptr || g_setMemberData == nullptr || lobby == 0)
		return false;

	if (MemberData(lobby, SelfId(), key) == (value != nullptr ? value : ""))
		return true;

	g_setMemberData(matchmaking, lobby, key, value);
	return true;
}

int SteamLobbyApi::MemberCount(uint64_t lobby)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getNumMembers != nullptr && lobby != 0 ? g_getNumMembers(matchmaking, lobby) : 0;
}

uint64_t SteamLobbyApi::MemberAt(uint64_t lobby, int index)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getMemberByIndex != nullptr && lobby != 0 ? g_getMemberByIndex(matchmaking, lobby, index) : 0;
}

int SteamLobbyApi::MemberLimit(uint64_t lobby)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getMemberLimit != nullptr && lobby != 0 ? g_getMemberLimit(matchmaking, lobby) : 0;
}

uint64_t SteamLobbyApi::Owner(uint64_t lobby)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_getOwner != nullptr && lobby != 0 ? g_getOwner(matchmaking, lobby) : 0;
}

bool SteamLobbyApi::SetOwner(uint64_t lobby, uint64_t member)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_setOwner != nullptr && lobby != 0 && member != 0 && g_setOwner(matchmaking, lobby, member);
}

bool SteamLobbyApi::OpenInviteDialog(const char* connect)
{
	void* const friends = Get(g_friends);

	if (friends == nullptr || g_inviteConnect == nullptr || connect == nullptr)
		return false;

	g_inviteConnect(friends, connect);
	return true;
}

bool SteamLobbyApi::SetRichPresence(const char* key, const char* value)
{
	void* const friends = Get(g_friends);
	return friends != nullptr && g_setRichPresence != nullptr && g_setRichPresence(friends, key, value != nullptr ? value : "");
}

std::string SteamLobbyApi::LaunchCommandLine()
{
	void* const apps = Get(g_apps);

	if (apps == nullptr || g_launchCommandLine == nullptr)
		return std::string();

	char line[1024] = {};
	const int length = g_launchCommandLine(apps, line, static_cast<int>(sizeof(line)));
	return length > 0 ? std::string(line) : std::string();
}

bool SteamLobbyApi::SendChat(uint64_t lobby, const std::string& text)
{
	void* const matchmaking = Get(g_matchmaking);
	return matchmaking != nullptr && g_sendChat != nullptr && lobby != 0 &&
		g_sendChat(matchmaking, lobby, text.c_str(), static_cast<int>(text.size() + 1));
}

bool SteamLobbyApi::ReadChat(uint64_t lobby, int chatId, uint64_t& from, std::string& text)
{
	void* const matchmaking = Get(g_matchmaking);

	if (matchmaking == nullptr || g_getChatEntry == nullptr)
		return false;

	char buffer[1024] = {};
	int type = 0;
	from = 0;
	const int size = g_getChatEntry(matchmaking, lobby, chatId, &from, buffer, static_cast<int>(sizeof(buffer) - 1), &type);

	if (size <= 0 || type != kChatEntryMessage)
		return false;

	buffer[size < static_cast<int>(sizeof(buffer)) ? size : static_cast<int>(sizeof(buffer)) - 1] = 0;
	text = buffer;
	return true;
}

void SteamLobbyApi::StartRelayNetwork()
{
	void* const utils = Get(g_networkingUtils);

	if (utils != nullptr && g_initRelay != nullptr)
		g_initRelay(utils);
}

std::string SteamLobbyApi::LocalPingLocation()
{
	void* const utils = Get(g_networkingUtils);

	if (utils == nullptr || g_getLocalPing == nullptr || g_pingToString == nullptr)
		return std::string();

	PingLocation location = {};

	if (g_getLocalPing(utils, &location) < 0.0f)
		return std::string();

	char text[1024] = {};
	g_pingToString(utils, &location, text, static_cast<int>(sizeof(text)));
	return text;
}

int SteamLobbyApi::EstimatePing(const std::string& location)
{
	void* const utils = Get(g_networkingUtils);

	if (utils == nullptr || g_parsePing == nullptr || g_estimatePing == nullptr || location.empty())
		return kPingUnknown;

	PingLocation parsed = {};

	if (!g_parsePing(utils, location.c_str(), &parsed))
		return kPingUnknown;

	const int ping = g_estimatePing(utils, &parsed);
	return ping >= 0 ? ping : kPingUnknown;
}

bool SteamLobbyApi::RegisterCallback(void* callbackBase, int id)
{
	if (g_steam == nullptr)
		g_steam = GetModuleHandleA("steam_api.dll");

	if (g_registerCallback == nullptr && g_steam != nullptr)
		Resolve(g_registerCallback, "SteamAPI_RegisterCallback");

	if (g_registerCallback == nullptr || callbackBase == nullptr)
		return false;

	g_registerCallback(callbackBase, id);
	return true;
}
