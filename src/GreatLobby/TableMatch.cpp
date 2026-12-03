#include "GreatLobby/TableMatch.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Battle/MatchBlock.h"
#include "Game/Engine/CodeSignatures.h"
#include "Game/Engine/GameOffsets.h"
#include "GreatLobby/CardShare.h"
#include "GreatLobby/RoomTemplate.h"
#include "Network/GameResults.h"
#include "Network/GameWinner.h"
#include "Network/SideReadout.h"
#include "GreatLobby/SteamLobbyApi.h"
#include "Network/NetLink.h"
#include "Network/NetLog.h"
#include "Network/Spectate/SpectateHost.h"
#include "Network/Spectate/SpectateViewer.h"
#include "Network/Spectate/SpectateFeed.h"
#include "Training/FrameStepper.h"
#include "Game/Replays/ReplayFiles.h"

#include <Windows.h>

#include <cstdio>
#include <cstring>

namespace {

typedef void(__cdecl* RoomStepFn)();
typedef void(__fastcall* StartSessionFn)(void*);
typedef void(__cdecl* TeardownFn)();
typedef void(__fastcall* FillIdentityFn)(int side, const void* source);

#pragma pack(push, 4)
struct IdentitySource
{
	uint8_t present;
	uint8_t padding[7];
	uint64_t steamId;
	int32_t extra;
	uint8_t tail[0x40];
};
#pragma pack(pop)

enum class Phase
{
	Idle,
	Starting,
	Playing,
	PostGame,
	Returning,
	Watching,
};

constexpr uint32_t kGgpoPath = 1;
constexpr uint32_t kByteMask = 0xff;
constexpr const char* kLoopback = "127.0.0.1";
constexpr DWORD kStartTimeoutMs = 45000;
constexpr DWORD kBarrierGraceMs = 1500;
constexpr DWORD kSessionGoneMs = 2500;
constexpr DWORD kRematchWaitMs = 1500;

// Scene 15 shows the VS screen until the room says both sides loaded, or until its frame counter reaches
// 720 (12 s) — 0x844087 / 0x849ee2. Without a room that is always the 12 s timeout; this trips it earlier.
// The player session that starts right after has its own 15 s synchronisation, so a slow side still waits.
constexpr uintptr_t kVsTimer = 0x5f0d04;
constexpr int kVsTimeout = 0x2d0;
constexpr DWORD kVsShowMs = 3000;

// After the session synchronises, each side marks itself ready and tells the other through the room
// (0x84530c): byte +4 for side 0, +5 for side 1. Without a room the other side's mark never arrives.
constexpr uintptr_t kHandshakeSide0 = GameOffsets::kBattleStartHandshake + 4;
constexpr uintptr_t kHandshakeSide1 = GameOffsets::kBattleStartHandshake + 5;

// The winner screen of an online room match waits for the room (rematch / back to the room) forever.
constexpr uint32_t kSceneWinner = 12;
constexpr DWORD kWinnerShowMs = 2500;
constexpr DWORD kPostGameTimeoutMs = 30000;

// The opponent's PC froze or dropped: the session stays open but no frame moves. Back to the lobby after 15 s.
constexpr DWORD kFrozenMs = 15000;

// Scenes the way the game's dispatcher asks for them: scene id in kSceneId + kSceneRequest = 1.
constexpr int kSceneMenu = 3;
constexpr int kMenuMainPage = 0xa;          // what offline modes use to go back to the main menu (0x661949)
constexpr uint32_t kSceneMainMenu = 5;

// The set is decided: the post-game screen shows the final score while the replay is saved, then 5 s more.
constexpr DWORD kReplaySaveCapMs = 6000;
constexpr DWORD kSetOverShowMs = 5000;

// The game's Network logout (what its own exit runs, 0x5d2254): the "connected" flag, the network-mode object
// reset (0x5d5cf0 on 0x106e100) and the network worker shutdown (0x5f02c0). Without it the next Network login
// waits on the old connection (sub scene 5) until it times out.
constexpr uintptr_t kNetworkConnected = 0xc6e184;
constexpr uintptr_t kNetworkModeObject = 0xc6e100;
constexpr uintptr_t kFnNetworkModeReset = 0x1d5cf0;
constexpr uintptr_t kFnNetworkShutdown = 0x1f02c0;
constexpr uintptr_t kVsFlagA = 0x84357c;    // cleared by the dispatcher before scene 15 (case 10)
constexpr uintptr_t kVsFlagB = 0x843590;
constexpr DWORD kMainMenuSettleMs = 1500;
constexpr DWORD kReturnTimeoutMs = 25000;

// What the main menu sets before it opens Network: battle mode "network menu", no sub mode.
constexpr int kBattleModeNetworkMenu = 0;
constexpr int kSubModeNone = -1;

// Fills one side's player object from a SteamID, the way the room's battle setup does (0x815caf):
// SteamID at +0x4128, "has id" at +0x4120. In online matches the VS and the HUD resolve the name from it.
constexpr uintptr_t kFnFillPlayerIdentity = 0x220e10;
constexpr int kSceneBattle = 1;

Phase g_phase = Phase::Idle;
TableMatch::Plan g_plan;
DWORD g_startedAt = 0;
DWORD g_barrierAt = 0;
DWORD g_goneAt = 0;
DWORD g_rematchAt = 0;
DWORD g_scene15At = 0;
bool g_vsTripped = false;
DWORD g_winnerAt = 0;
int g_wins[2] = {};
int g_game = 1;
bool g_lastEndingDecided = true;
DWORD g_returnAt = 0;
DWORD g_mainMenuAt = 0;
int g_scoreA = 0;
int g_scoreB = 0;
DWORD g_postAt = 0;
bool g_setDone = false;
bool g_watchLive = false;
uint64_t g_watchIds[2] = {};
uint32_t g_watchScene = 0;
DWORD g_watchSceneAt = 0;
DWORD g_watchIdentityAt = 0;

constexpr int kLiveWithinFrames = 90;

int ReadInt(uintptr_t rva);

// Extra game updates while the watched match is far behind: the game simulates up to 8 frames per tick.
bool WatchCatchUpWanted()
{
	if (g_phase != Phase::Watching || g_watchLive || SpectateViewer::GetState() != SpectateViewer::State_Watching)
		return false;

	if (static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId)) != GameOffsets::kSceneBattle)
		return false;

	return SpectateFeed::Buffered() > kLiveWithinFrames;
}

// Every 2 s while watching, the log says how far behind the watched match is and how many extra game updates
// the catch-up ran (to tell a catch-up that does not run from one that cannot keep up).
int g_catchUpExtra = 0;
int g_catchUpAsked = 0;
DWORD g_catchUpLoggedAt = 0;

bool WatchCatchUp()
{
	const bool wanted = WatchCatchUpWanted();
	++g_catchUpAsked;
	g_catchUpExtra += wanted ? 1 : 0;

	const DWORD now = GetTickCount();

	if (g_phase == Phase::Watching && now - g_catchUpLoggedAt >= 2000)
	{
		NetLog::Write("great lobby watch: %d frame(s) behind, newest %d, %d extra update(s) in %d check(s), live %d",
			SpectateFeed::Buffered(), SpectateFeed::Newest(), g_catchUpExtra, g_catchUpAsked, g_watchLive ? 1 : 0);
		g_catchUpLoggedAt = now;
		g_catchUpExtra = 0;
		g_catchUpAsked = 0;
	}

	return wanted;
}
DWORD g_replayDoneAt = 0;
RoundEvents::Vitals g_endVitals[2] = {};
int g_myChoice = -1;
int g_theirChoice = -1;
int g_lastFrame = -1;
DWORD g_frameMovedAt = 0;
GameWinner g_roundWinner;
int g_lastRoundWinner = -1;
int g_scoredGame = 0;
bool Frozen(DWORD now);
bool g_setupDone = false;
bool g_sessionSeen = false;
bool g_wantSession = false;
bool g_finished = false;
int g_finishedTable = 0;
bool g_spectatorsWereAllowed = false;
uint8_t g_description[GameOffsets::kSessionDescriptionSize] = {};
char g_status[192] = "idle";

int ReadInt(uintptr_t rva)
{
	int value = 0;
	TryReadMemory(&value, reinterpret_cast<const void*>(RvaToAddress(rva)), sizeof(value));
	return value;
}

bool WriteInt(uintptr_t rva, int value)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), &value, sizeof(value));
}

bool WriteWord(uintptr_t rva, uint16_t value)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), &value, sizeof(value));
}

bool WriteByte(uintptr_t rva, uint8_t value)
{
	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(rva)), &value, sizeof(value));
}

void Status(const char* text)
{
	strncpy_s(g_status, text, _TRUNCATE);
	LOG("GreatLobby match: %s", text);
	NetLog::Write("great lobby match: %s", text);
}

void LogState(const char* when)
{
	char line[448] = {};
	sprintf_s(line, "%s: scene %d, room task 0x%x, kind %d, online %d, sides %d/%d, seed %d, exit stage %d, session 0x%x, "
		"backend %d, order %d [%d %d] local %d, external %d, step %d", when, ReadInt(GameOffsets::kSceneId), ReadInt(GameOffsets::kRoomTaskState), ReadInt(GameOffsets::kMatchKind),
		ReadInt(GameOffsets::kOnlineMatchFlag) & 0xff, ReadInt(GameOffsets::kMatchLocalSide), ReadInt(GameOffsets::kMatchRemoteSide),
		ReadInt(GameOffsets::kMatchSeedCounter), ReadInt(GameOffsets::kNetworkExitStage), ReadInt(GameOffsets::kGgpoSession),
		static_cast<int>(NetLink::Current().backend), ReadInt(GameOffsets::kRoomOrderCount) & 0xffff,
		ReadInt(GameOffsets::kRoomOrder) & 0xffff, (ReadInt(GameOffsets::kRoomOrder) >> 16) & 0xffff,
		ReadInt(GameOffsets::kRoomLocalMember) & 0xffff, ReadInt(GameOffsets::kExternalInputFlag) & 0xff,
		ReadInt(GameOffsets::kBattleStartSessionStep));
	LOG("GreatLobby match: %s", line);
	NetLog::Write("great lobby match: %s", line);
}

bool RunStep(uintptr_t rva)
{
	__try
	{
		reinterpret_cast<RoomStepFn>(CodeSignatures::Address(rva))();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

// What a real room match looks like to the game while it plays: room task "battle" (0x18), two players in
// the room order, and this machine's member being the one at its side. The battle start (0x8485xx) and
// scene 15 (0x43f2b0) both check this, and without it the game treats the local machine as a spectator.
bool ApplySeatedRoom()
{
	return WriteWord(GameOffsets::kRoomOrderCount, 2) && WriteWord(GameOffsets::kRoomOrder, 0) &&
		WriteWord(GameOffsets::kRoomOrder + 2, 1) && WriteWord(GameOffsets::kRoomLocalMember, static_cast<uint16_t>(g_plan.side)) &&
		WriteInt(GameOffsets::kRoomTaskState, GameOffsets::kRoomTaskBattle) && WriteByte(GameOffsets::kExternalInputFlag, 1) &&
		WriteInt(GameOffsets::kExternalInputExtra, 0);
}

void ClearSeatedRoom()
{
	WriteWord(GameOffsets::kRoomOrderCount, 0);
	WriteWord(GameOffsets::kRoomOrder, 0);
	WriteWord(GameOffsets::kRoomOrder + 2, 0);
	WriteWord(GameOffsets::kRoomLocalMember, 0);
	WriteInt(GameOffsets::kRoomTaskState, 0);
}

bool CallFillIdentity(int side, const IdentitySource* source);

// The watched players' names and ranks: the spectator match has no room either, so the viewer fills them like the
// players do. Done when the VS screen or the battle shows, and every second while they show.
void ApplyWatchIdentities(DWORD now)
{
	const uint32_t scene = static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId));

	if (scene != g_watchScene)
	{
		g_watchScene = scene;
		g_watchSceneAt = now;
		g_watchIdentityAt = 0;
	}

	if (scene != 15 && scene != GameOffsets::kSceneBattle)
		return;

	constexpr DWORD kEveryMs = 1000;

	if (g_watchIdentityAt != 0 && now - g_watchIdentityAt < kEveryMs)
		return;

	g_watchIdentityAt = now;

	for (int side = 0; side < 2; ++side)
	{
		if (g_watchIds[side] == 0)
			continue;

		IdentitySource source = {};
		source.present = 1;
		source.steamId = g_watchIds[side];
		CallFillIdentity(side, &source);
	}

}

bool CallFillIdentity(int side, const IdentitySource* source)
{
	__try
	{
		reinterpret_cast<FillIdentityFn>(RvaToAddress(kFnFillPlayerIdentity))(side, source);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

// Both sides' SteamIDs into the player objects, so the VS screen and the HUD show the players' names.
void ApplyIdentities()
{
	const uint64_t self = SteamLobbyApi::SelfId();
	const uint64_t ids[2] = { g_plan.side == 0 ? self : g_plan.opponent, g_plan.side == 0 ? g_plan.opponent : self };

	for (int side = 0; side < 2; ++side)
	{
		if (ids[side] == 0)
			continue;

		IdentitySource source = {};
		source.present = 1;
		source.steamId = ids[side];

		if (!CallFillIdentity(side, &source))
			LOG("GreatLobby match: the player identity of side %d could not be written", side);
	}

}

MatchBlock::Block BuildBlock()
{
	// Layout seen in real room matches: P1 chara, colour, 0 | P2 chara, colour, 0 | stage | bgm | rules x4.
	MatchBlock::Block block = {};
	block.values[0] = g_plan.chara[0];
	block.values[1] = g_plan.colour[0];
	block.values[3] = g_plan.chara[1];
	block.values[4] = g_plan.colour[1];
	block.values[MatchBlock::kStageSlot] = g_plan.stage;
	block.values[MatchBlock::kBgmSlot] = g_plan.bgm;
	block.values[8] = 8249;
	block.values[9] = 8225;
	block.values[10] = 8249;
	block.values[11] = 8225;
	return block;
}

bool ApplySides()
{
	return WriteInt(GameOffsets::kMatchLocalSide, g_plan.side) &&
		WriteInt(GameOffsets::kMatchRemoteSide, 1 - g_plan.side) &&
		WriteByte(GameOffsets::kMatchSettingsWin, g_plan.side == 0 ? 1 : 0);
}

bool ApplyMatch()
{
	uint8_t records[GameOffsets::kMatchRecordsSize] = {};

	return TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kRoomSettings)), RoomTemplate::kRoomSettings,
			sizeof(RoomTemplate::kRoomSettings)) &&
		TryWriteMemory(reinterpret_cast<void*>(RvaToAddress(GameOffsets::kMatchRecords)), records, sizeof(records)) &&
		WriteInt(GameOffsets::kMatchSeedCounter, g_plan.seed) && ApplySides() && MatchBlock::Apply(BuildBlock());
}

// The room's own way out of the Network scene into a room battle (player kind: casual, no ranked server).
bool LeaveForBattle()
{
	return WriteInt(GameOffsets::kMatchKind, GameOffsets::kMatchKindPlayer) && WriteByte(GameOffsets::kOnlineMatchFlag, 1) &&
		WriteInt(GameOffsets::kNetworkCommand, GameOffsets::kNetworkCommandRoomBattle) &&
		WriteInt(GameOffsets::kNetworkExitResult, GameOffsets::kNetworkExitResultRoom) &&
		WriteInt(GameOffsets::kNetworkExitStage, GameOffsets::kNetworkExitStageDispatch);
}

void Put(uintptr_t offset, uint32_t value)
{
	memcpy(g_description + offset, &value, sizeof(value));
}

bool CallStartSession(void* holder)
{
	__try
	{
		reinterpret_cast<StartSessionFn>(CodeSignatures::Address(GameOffsets::kFnStartSessionFromDescription))(holder);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

// The same player description the game's own builder makes: our side, the opponent's SteamID.
bool BuildSession(void* holder)
{
	// Every time the game asks during a table match (it may rebuild the session between games).
	if (!g_wantSession)
		return false;

	memset(g_description, 0, sizeof(g_description));

	Put(GameOffsets::kDescriptionGgpo, kGgpoPath);
	Put(GameOffsets::kDescriptionLocalIndex, static_cast<uint32_t>(g_plan.side));
	Put(GameOffsets::kDescriptionLocalPort, GameOffsets::kGgpoLocalPort);
	Put(GameOffsets::kDescriptionFrameDelay, static_cast<uint32_t>(ReadInt(GameOffsets::kInputDelayOption)) & kByteMask);
	Put(GameOffsets::kDescriptionPadSlot, static_cast<uint32_t>(ReadInt(GameOffsets::kNetplayPadSlot)));
	Put(GameOffsets::kDescriptionRemotePort, GameOffsets::kGgpoLocalPort);
	Put(GameOffsets::kDescriptionRemoteSteamLow, static_cast<uint32_t>(g_plan.opponent));
	Put(GameOffsets::kDescriptionRemoteSteamHigh, static_cast<uint32_t>(g_plan.opponent >> 32));
	strncpy_s(reinterpret_cast<char*>(g_description + GameOffsets::kDescriptionRemoteIp), GameOffsets::kDescriptionRemoteIpBytes,
		kLoopback, _TRUNCATE);

	const uintptr_t description = reinterpret_cast<uintptr_t>(g_description);

	if (!TryWriteMemory(holder, &description, sizeof(description)) || !CallStartSession(holder))
	{
		Status("the game refused the player session");
		return false;
	}

	char text[128] = {};
	sprintf_s(text, "player session started as side %d against %llu", g_plan.side,
		static_cast<unsigned long long>(g_plan.opponent));
	Status(text);
	return true;
}

bool EndSession()
{
	if (ReadInt(GameOffsets::kGgpoSession) == 0)
		return true;

	__try
	{
		reinterpret_cast<TeardownFn>(CodeSignatures::Address(GameOffsets::kFnSessionTeardown))();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}

	return true;
}

// The way the game's own match dispatcher changes scene (its cases 10 and 13): scene id + request flags.
bool RequestScene(int scene, int flag, bool setFlag)
{
	bool ok = WriteInt(GameOffsets::kSceneResultA, 0) && WriteInt(GameOffsets::kSceneResultB, 0) &&
		WriteInt(GameOffsets::kSceneId, scene);

	if (setFlag)
		ok = ok && WriteInt(GameOffsets::kSceneRequestFlag, flag);

	return ok && WriteInt(GameOffsets::kSceneRequest, 1);
}

// The replay of each game: IM builds it when the game ends. The win screen asks for it (SaveReplay); whichever
// comes second saves it.
std::vector<uint8_t> g_record;
int g_recordGame = -1;
int g_replayWanted = -1;

void StoreReplay();

void KeepRecord(const std::vector<uint8_t>& record)
{
	if (record.empty())
		return;

	g_record = record;
	g_recordGame = g_game;

	if (g_replayWanted == g_game)
		StoreReplay();
}

// GameResults tells who won each game; the table plays until someone reaches the lobby's FT.
class Results final : public GameResults::Listener
{
public:
	void OnGameEnded(const GameResults::Report& report) override
	{
		if (g_phase != Phase::Playing && g_phase != Phase::Starting)
			return;

		g_lastEndingDecided = report.ending == GameResults::Ending::Decided;
		KeepRecord(report.record);


		char text[128] = {};
		sprintf_s(text, "game %d ended (%s), score %d-%d, first to %d", g_game, GameResults::EndingName(report.ending),
			g_wins[0], g_wins[1], g_plan.winsNeeded);
		Status(text);
	}
};

Results g_results;

void Finish(const char* why)
{
	LogState(why);
	EndSession();
	ClearSeatedRoom();
	WriteInt(GameOffsets::kMatchKind, 0);
	WriteByte(GameOffsets::kOnlineMatchFlag, 0);
	WriteByte(GameOffsets::kExternalInputFlag, 0);
	WriteInt(GameOffsets::kMatchLocalSide, -1);
	WriteInt(GameOffsets::kMatchRemoteSide, -1);

	if (!RequestScene(kSceneMenu, kMenuMainPage, true))
		LOG("GreatLobby match: the main menu could not be requested");

	if (g_plan.side == 0)
		SpectateHost::SetAllowed(g_spectatorsWereAllowed);

	g_wantSession = false;
	SpectateViewer::SetSessionOverride(nullptr);
	g_scoreA = g_wins[0];
	g_scoreB = g_wins[1];
	g_phase = Phase::Returning;
	g_returnAt = GetTickCount();
	g_mainMenuAt = 0;
	Status(why);
}

void MarkHandshake()
{
	const int step = ReadInt(GameOffsets::kBattleStartHandshake);

	if (step == 1 || step == 2)
	{
		WriteByte(kHandshakeSide0, 1);
		WriteByte(kHandshakeSide1, 1);
	}
}

void UpdateStarting(DWORD now)
{
	// The game writes the room's match block when the room battle starts; put ours back on top.
	if (ReadInt(GameOffsets::kSceneId) == GameOffsets::kSceneRoomBattleStart &&
		ReadInt(GameOffsets::kRoomTaskState) != GameOffsets::kRoomTaskBattle)
	{
		ApplySeatedRoom();
	}

	if (!g_setupDone && ReadInt(GameOffsets::kSceneId) == GameOffsets::kSceneRoomBattleStart)
	{
		g_setupDone = true;
		const bool ok = ApplySides() && MatchBlock::Apply(BuildBlock()) && ApplySeatedRoom();
		CardShare::ApplyToMatch(g_plan.side, g_plan.opponent);
		ApplyIdentities();
		g_scene15At = now;
		LogState(ok ? "room battle start, table data applied again" : "room battle start, table data could NOT be applied");
	}

	if (g_scene15At != 0 && !g_vsTripped && now - g_scene15At >= kVsShowMs && ReadInt(kVsTimer) < kVsTimeout)
	{
		g_vsTripped = true;
		WriteInt(kVsTimer, kVsTimeout);
		LogState("VS screen: no room to say both loaded, moved on (the session syncs both sides)");
	}

	MarkHandshake();

	// Without a game room nobody opens the room's last barrier: let it through as the game does.
	if (ReadInt(GameOffsets::kRoomTaskState) == GameOffsets::kRoomTaskBarrier)
	{
		if (g_barrierAt == 0)
		{
			g_barrierAt = now;
			LogState("reached the room's last barrier");
		}
		else if (now - g_barrierAt >= kBarrierGraceMs)
		{
			WriteInt(GameOffsets::kRoomTaskState, GameOffsets::kRoomTaskBattle);
			g_barrierAt = 0;
			LogState("passed the room's last barrier");
		}
	}

	if (ReadInt(GameOffsets::kGgpoSession) != 0)
	{
		g_sessionSeen = true;
		g_phase = Phase::Playing;
		LogState("the match is running");

		return;
	}

	if (Frozen(now))
	{
		Finish("the opponent stopped responding for 15 s");
		return;
	}

	if (now - g_startedAt >= kStartTimeoutMs)
		Finish("the match did not start in time, back to the menu");
}

// True when the session is open but the netplay frame has not moved for kFrozenMs.
bool Frozen(DWORD now)
{
	const NetLink::Snapshot& link = NetLink::Current();

	if (ReadInt(GameOffsets::kGgpoSession) == 0 || !link.netplayActive)
	{
		g_lastFrame = -1;
		g_frameMovedAt = now;
		return false;
	}

	if (link.netplayFrame != g_lastFrame)
	{
		g_lastFrame = link.netplayFrame;
		g_frameMovedAt = now;
		return false;
	}

	// A stalled frame alone can be a long loading screen: the link must also show the other side not answering.
	const bool linkTrouble = !link.hasPeer || link.peer.state != GameOffsets::kGgpoStateRunning || link.peer.pending > 0;
	return linkTrouble && now - g_frameMovedAt >= kFrozenMs;
}

bool SetOver()
{
	return !g_lastEndingDecided || g_wins[0] >= g_plan.winsNeeded || g_wins[1] >= g_plan.winsNeeded;
}

void NextGame(DWORD now)
{
	EndSession();
	++g_game;

	// Both sides derive the same seed for the next game.
	g_plan.seed = static_cast<int32_t>(static_cast<uint32_t>(g_plan.seed) * 1103515245u + 12345u + static_cast<uint32_t>(g_game));

	ApplyMatch();
	ApplySeatedRoom();
	CardShare::ApplyToMatch(g_plan.side, g_plan.opponent);
	ApplyIdentities();
	WriteInt(kVsFlagA, 0);
	WriteInt(kVsFlagB, 0);
	WriteByte(GameOffsets::kOnlineMatchFlag, 1);

	if (!RequestScene(GameOffsets::kSceneRoomBattleStart, 0, false))
	{
		Finish("the next game could not be requested");
		return;
	}

	g_roundWinner.Reset();
	g_lastRoundWinner = -1;
	g_endVitals[0] = g_endVitals[1] = RoundEvents::Vitals();
	g_setDone = false;
	g_phase = Phase::Starting;
	g_startedAt = now;
	g_barrierAt = 0;
	g_goneAt = 0;
	g_rematchAt = 0;
	g_setupDone = false;
	g_sessionSeen = false;
	g_scene15At = 0;
	g_vsTripped = false;
	g_winnerAt = 0;

	char text[96] = {};
	sprintf_s(text, "rematch: game %d, score %d-%d", g_game, g_wins[0], g_wins[1]);
	Status(text);
	LogState("next game requested");
}

void UpdatePostGame(DWORD now)
{
	if (g_setDone)
	{
		if (g_myChoice == 0)
		{
			Finish("the set is decided, back to the lobby (my choice)");
			return;
		}

		if (g_replayDoneAt == 0)
		{
			const bool recording = ReadInt(GameOffsets::kReplayRecording) != 0;

			if (!recording || now - g_postAt >= kReplaySaveCapMs)
			{
				g_replayDoneAt = now;
				char text[96] = {};
				sprintf_s(text, "replay %s (save result %d)", recording ? "still recording, moving on" : "saved",
					ReadInt(GameOffsets::kReplaySaveResult));
				LogState(text);
			}

			return;
		}

		if (now - g_replayDoneAt >= kSetOverShowMs)
			Finish("the set is decided, back to the lobby");

		return;
	}

	if (g_myChoice == 0 || g_theirChoice == 0)
	{
		Finish(g_myChoice == 0 ? "back to the lobby (my choice)" : "back to the lobby (the opponent's choice)");
		return;
	}

	if (g_myChoice == 1 && g_theirChoice == 1)
	{
		NextGame(now);
		return;
	}

	if (now - g_postAt >= kPostGameTimeoutMs)
		Finish("no rematch decided in time, back to the lobby");
}

typedef void(__fastcall* NetworkModeResetFn)(void* self);
typedef void(__cdecl* NetworkShutdownFn)();

void LogOutOfNetwork()
{
	uint8_t connected = 0;
	TryReadMemory(&connected, reinterpret_cast<const void*>(RvaToAddress(kNetworkConnected)), sizeof(connected));

	bool reset = true;
	bool shutdown = true;

	__try
	{
		reinterpret_cast<NetworkModeResetFn>(RvaToAddress(kFnNetworkModeReset))(reinterpret_cast<void*>(RvaToAddress(kNetworkModeObject)));
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		reset = false;
	}

	__try
	{
		reinterpret_cast<NetworkShutdownFn>(RvaToAddress(kFnNetworkShutdown))();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		shutdown = false;
	}

	WriteByte(kNetworkConnected, 0);
	LOG("GreatLobby match: Network logged out before going back (connected flag was %u, reset %d, shutdown %d)", connected,
		reset, shutdown);
}

void UpdateReturning(DWORD now)
{
	const uint32_t scene = static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId));

	if (scene == kSceneMainMenu)
	{
		if (g_mainMenuAt == 0)
			g_mainMenuAt = now;
		else if (now - g_mainMenuAt >= kMainMenuSettleMs)
		{
			LogOutOfNetwork();
			WriteInt(GameOffsets::kBattleMode, kBattleModeNetworkMenu);
			WriteInt(GameOffsets::kSubMode, kSubModeNone);
			RequestScene(static_cast<int>(GameOffsets::kSceneNetwork), 1, true);
			g_finished = true;
			g_finishedTable = g_plan.table;
			g_phase = Phase::Idle;
			Status("back to the Network menu through the main menu");
			return;
		}
	}
	else
	{
		g_mainMenuAt = 0;
	}

	if (now - g_returnAt >= kReturnTimeoutMs)
	{
		g_finished = true;
		g_finishedTable = g_plan.table;
		g_phase = Phase::Idle;
		LogState("the main menu never showed after the match");
	}
}

// The game's winner: a KO leaves the loser at 0 health; otherwise the winner's pose; otherwise (time out) the
// side with more health left.
int DecideGame()
{
	const RoundEvents::Vitals& a = g_endVitals[0];
	const RoundEvents::Vitals& b = g_endVitals[1];

	if (a.IsRead() && b.IsRead() && a.IsDown() != b.IsDown())
		return a.IsDown() ? 1 : 0;

	if (g_lastRoundWinner == 0 || g_lastRoundWinner == 1)
		return g_lastRoundWinner;

	if (!a.IsRead() || !b.IsRead())
		return -1;

	const long long left = static_cast<long long>(a.current) * b.max;
	const long long right = static_cast<long long>(b.current) * a.max;

	return left == right ? -1 : (left > right ? 0 : 1);
}

// Every table game is kept as a replay, in one folder per night: Replays\Great Lobby 2026-11-24\.
void StoreReplay()
{
	g_replayWanted = -1;

	const uint64_t self = SteamLobbyApi::SelfId();
	const uint64_t ids[2] = { g_plan.side == 0 ? self : g_plan.opponent, g_plan.side == 0 ? g_plan.opponent : self };
	std::string names[2];

	for (int side = 0; side < 2; ++side)
		names[side] = SteamLobbyApi::NameOf(ids[side]);

	SYSTEMTIME today = {};
	GetLocalTime(&today);

	const std::string saved = ReplayFiles::SaveRecord(g_record, "GreatLobby", names);
	g_record.clear();
	g_recordGame = -1;

	if (saved.empty())
	{
		LOG("GreatLobby match: the replay of game %d could not be saved", g_game);
		return;
	}

	char folder[64] = {};
	sprintf_s(folder, "Great Lobby %04u-%02u-%02u", today.wYear, today.wMonth, today.wDay);
	const std::string night = ReplayFiles::GetFolder() + folder + "\\";
	CreateDirectoryA(night.c_str(), nullptr);

	const size_t slash = saved.find_last_of("\\/");
	const std::string target = night + (slash == std::string::npos ? saved : saved.substr(slash + 1));

	if (MoveFileExA(saved.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
		LOG("GreatLobby match: replay of game %d saved in %s", g_game, folder);
	else
		LOG("GreatLobby match: replay of game %d saved as %s", g_game, saved.c_str());
}

void SaveReplay()
{
	if (g_recordGame == g_game)
		StoreReplay();
	else
		g_replayWanted = g_game;
}

void UpdatePlaying(DWORD now)
{
	MarkHandshake();

	if (ReadInt(GameOffsets::kSceneId) == kSceneBattle)
	{
		const int winner = g_roundWinner.Update({ SideReadout::ReadPattern(0), SideReadout::ReadVitals(0) },
			{ SideReadout::ReadPattern(1), SideReadout::ReadVitals(1) });

		const RoundEvents::Vitals first = SideReadout::ReadVitals(0);
		const RoundEvents::Vitals second = SideReadout::ReadVitals(1);

		if (first.IsRead() && second.IsRead())
		{
			// A new round starts with both at full health: the pose seen in an earlier round no longer counts.
			if (first.IsFull() && second.IsFull())
				g_lastRoundWinner = -1;

			g_endVitals[0] = first;
			g_endVitals[1] = second;
		}

		if (winner == 0 || winner == 1)
		{
			g_lastRoundWinner = winner;
			char text[64] = {};
			sprintf_s(text, "round won by side %d", winner);
			NetLog::Write("great lobby match: %s", text);
		}
	}

	if (static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId)) == kSceneWinner)
	{
		if (g_winnerAt == 0)
		{
			g_winnerAt = now;

			SaveReplay();
			const int decided = DecideGame();

			if (g_scoredGame != g_game && decided >= 0)
			{
				g_scoredGame = g_game;
				g_lastRoundWinner = decided;
				++g_wins[decided];
				g_lastEndingDecided = true;
			}

			char text[96] = {};
			sprintf_s(text, "winner screen: game %d won by side %d, score %d-%d", g_game, g_lastRoundWinner, g_wins[0], g_wins[1]);
			LogState(text);
		}
		else if (now - g_winnerAt >= kWinnerShowMs)
		{
			if (!g_lastEndingDecided)
			{
				Finish("the game did not end normally");
				return;
			}

			g_phase = Phase::PostGame;
			g_postAt = now;
			g_myChoice = -1;
			g_theirChoice = -1;
			g_setDone = SetOver();
			g_replayDoneAt = 0;
			LogState(g_setDone ? "post game: the set is decided, saving the replay then back to the lobby" :
				"post game: score shown, waiting for rematch or back");
			return;
		}
	}

	if (Frozen(now))
	{
		Finish("the opponent stopped responding for 15 s");
		return;
	}

	const bool session = ReadInt(GameOffsets::kGgpoSession) != 0;

	if (session)
		g_goneAt = 0;
	else if (g_goneAt == 0)
		g_goneAt = now;

	if (!session && now - g_goneAt >= kSessionGoneMs)
	{
		Finish("the match ended (session closed)");
		return;
	}

	// The set is over when the game waits for a room rematch that no room will answer.
	if (ReadInt(GameOffsets::kAfterMatchState) == GameOffsets::kAfterMatchAwaitRematch)
	{
		if (g_rematchAt == 0)
			g_rematchAt = now;
		else if (now - g_rematchAt >= kRematchWaitMs)
			Finish("the set ended");
	}
	else
	{
		g_rematchAt = 0;
	}
}

}

void TableMatch::Install()
{
	static bool installed = false;

	if (!installed)
	{
		installed = true;
		GameResults::AddListener(&g_results);
	}
}

int TableMatch::PlayingTable()
{
	return g_phase == Phase::Playing || g_phase == Phase::PostGame || g_phase == Phase::Starting ? g_plan.table : 0;
}

TableMatch::WatchStage TableMatch::CurrentWatchStage()
{
	if (g_phase != Phase::Watching)
	{
		g_watchLive = false;
		return Watch_None;
	}

	const SpectateViewer::State state = SpectateViewer::GetState();

	if (state != SpectateViewer::State_Watching)
	{
		g_watchLive = false;
		return state == SpectateViewer::State_Entering ? Watch_Syncing : Watch_Waiting;
	}

	const uint32_t scene = static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId));

	// The game ended here too: the viewer sees the end screen (the players are on theirs).
	if (scene == kSceneWinner)
	{
		g_watchLive = false;
		return Watch_Waiting;
	}

	const bool battle = scene == GameOffsets::kSceneBattle;

	if (!g_watchLive && battle && SpectateFeed::Buffered() <= kLiveWithinFrames && SpectateFeed::Newest() > kLiveWithinFrames)
	{
		g_watchLive = true;
		LOG("GreatLobby: watching live (%d frames received)", SpectateFeed::Newest() + 1);
	}

	return g_watchLive ? Watch_Live : Watch_Syncing;
}

void TableMatch::SetWatchPlayers(uint64_t side0, uint64_t side1)
{
	g_watchIds[0] = side0;
	g_watchIds[1] = side1;
}

void TableMatch::LeaveWatch(int table)
{
	if (g_phase != Phase::Watching)
		return;

	const bool atNetwork = static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId)) == GameOffsets::kSceneNetwork;
	SpectateViewer::LeaveToMenu();
	g_plan.table = table;
	g_watchLive = false;

	if (atNetwork)
	{
		g_phase = Phase::Idle;
		g_finished = true;
		g_finishedTable = table;
		Status("stopped watching");
		return;
	}

	// The spectator match took the game away from Network: back there like the players.
	g_phase = Phase::Returning;
	g_returnAt = GetTickCount();
	g_mainMenuAt = 0;
	Status("stopped watching, back to the lobby");

	if (static_cast<uint32_t>(ReadInt(GameOffsets::kSceneId)) != kSceneMainMenu)
		RequestScene(kSceneMenu, kMenuMainPage, true);
}

bool TableMatch::IsReturning()
{
	return g_phase == Phase::Returning;
}

bool TableMatch::InPostGame()
{
	return g_phase == Phase::PostGame;
}

void TableMatch::Choose(bool again)
{
	if (g_phase == Phase::PostGame && g_myChoice < 0 && !(g_setDone && again))
		g_myChoice = again ? 1 : 0;
}

void TableMatch::RemoteChoice(uint64_t from, bool again)
{
	if (g_phase == Phase::PostGame && from == g_plan.opponent)
		g_theirChoice = again ? 1 : 0;
}

void TableMatch::PostGameState(int& scoreSide0, int& scoreSide1, int& myChoice, int& theirChoice, int& secondsLeft,
	int& winsNeeded, int& game)
{
	scoreSide0 = g_wins[0];
	scoreSide1 = g_wins[1];
	myChoice = g_myChoice;
	theirChoice = g_theirChoice;
	const DWORD now = GetTickCount();

	if (g_setDone)
	{
		const DWORD until = g_replayDoneAt != 0 ? g_replayDoneAt + kSetOverShowMs : g_postAt + kReplaySaveCapMs + kSetOverShowMs;
		secondsLeft = now >= until ? 0 : static_cast<int>((until - now + 999) / 1000);
	}
	else
	{
		const DWORD elapsed = now - g_postAt;
		secondsLeft = elapsed >= kPostGameTimeoutMs ? 0 : static_cast<int>((kPostGameTimeoutMs - elapsed + 999) / 1000);
	}
	winsNeeded = g_plan.winsNeeded;
	game = g_game;
}

const TableMatch::Plan& TableMatch::CurrentPlan()
{
	return g_plan;
}

void TableMatch::AdoptScore(uint64_t from, int game, int scoreSide0, int scoreSide1)
{
	if (g_plan.side != 1 || from != g_plan.opponent || game != g_game)
		return;

	if (g_phase != Phase::PostGame && g_phase != Phase::Playing)
		return;

	if (g_wins[0] != scoreSide0 || g_wins[1] != scoreSide1)
	{
		char text[96] = {};
		sprintf_s(text, "score from P1: %d-%d (mine was %d-%d)", scoreSide0, scoreSide1, g_wins[0], g_wins[1]);
		LogState(text);
	}

	g_wins[0] = scoreSide0;
	g_wins[1] = scoreSide1;
	g_scoredGame = game;
	g_scoreA = scoreSide0;
	g_scoreB = scoreSide1;

	if (g_phase == Phase::PostGame && !g_setDone && SetOver())
	{
		g_setDone = true;
		g_replayDoneAt = 0;
		g_postAt = GetTickCount();
	}
}

void TableMatch::LastScore(int& a, int& b)
{
	a = g_scoreA;
	b = g_scoreB;
}

bool TableMatch::Start(const Plan& plan)
{
	if (g_phase != Phase::Idle)
		return false;

	if (ReadInt(GameOffsets::kGgpoSession) != 0 || NetLink::Lobby() != 0)
	{
		Status("not started: the game is already in a match or a room");
		return false;
	}

	g_plan = plan;
	char text[192] = {};
	sprintf_s(text, "starting table %d as side %d vs %llu: characters %d/%d colours %d/%d, stage %d, seed %d", plan.table,
		plan.side, static_cast<unsigned long long>(plan.opponent), plan.chara[0], plan.chara[1], plan.colour[0], plan.colour[1],
		plan.stage, plan.seed);
	Status(text);
	LogState("before starting");

	if (!ApplyMatch() || !ApplySeatedRoom())
	{
		Status("not started: the match data could not be written");
		return false;
	}

	CardShare::ApplyToMatch(g_plan.side, g_plan.opponent);
	ApplyIdentities();

	const bool rules = RunStep(GameOffsets::kFnRoomRulesToBattle);
	const bool starting = RunStep(GameOffsets::kFnRoomMatchStarting);
	ApplyMatch();
	ApplySeatedRoom();

	if (!rules || !starting)
		LogState("a room step faulted (rules %d, starting %d); going on");

	g_wantSession = true;
	// P1 takes the table's spectators (they join at any point of the match).
	if (g_plan.side == 0 && !SpectateHost::IsAllowed())
	{
		g_spectatorsWereAllowed = false;
		SpectateHost::SetAllowed(true);
	}
	else if (g_plan.side == 0)
	{
		g_spectatorsWereAllowed = true;
	}

	SpectateViewer::SetSessionOverride(&BuildSession);

	if (!LeaveForBattle())
	{
		g_wantSession = false;
		SpectateViewer::SetSessionOverride(nullptr);
		Status("not started: the Network scene did not take the battle exit");
		return false;
	}

	g_phase = Phase::Starting;
	g_startedAt = GetTickCount();
	g_barrierAt = 0;
	g_goneAt = 0;
	g_rematchAt = 0;
	g_setupDone = false;
	g_sessionSeen = false;
	g_scene15At = 0;
	g_vsTripped = false;
	g_winnerAt = 0;
	g_wins[0] = g_wins[1] = 0;
	g_game = 1;
	g_scoredGame = 0;
	g_roundWinner.Reset();
	g_lastRoundWinner = -1;
	g_endVitals[0] = g_endVitals[1] = RoundEvents::Vitals();
	g_setDone = false;
	g_lastFrame = -1;
	g_frameMovedAt = GetTickCount();
	g_lastEndingDecided = true;
	LogState("sent to battle");
	return true;
}

void TableMatch::Update()
{
	const DWORD now = GetTickCount();


	switch (g_phase)
	{
	case Phase::Starting:
		UpdateStarting(now);
		break;
	case Phase::Playing:
		UpdatePlaying(now);
		break;
	case Phase::PostGame:
		UpdatePostGame(now);
		break;
	case Phase::Returning:
		UpdateReturning(now);
		break;
	case Phase::Watching:
		if (SpectateViewer::GetState() == SpectateViewer::State_Idle)
		{
			TableMatch::LeaveWatch(g_plan.table);
			break;
		}

		ApplyWatchIdentities(now);
		break;
	default:
		break;
	}
}

bool TableMatch::IsBusy()
{
	return g_phase != Phase::Idle;
}

bool TableMatch::TakeFinished(int& table)
{
	if (!g_finished)
		return false;

	g_finished = false;
	table = g_finishedTable;
	return true;
}

bool TableMatch::Watch(uint64_t host, int table)
{
	if (g_phase != Phase::Idle || host == 0)
		return false;

	g_plan = Plan();
	g_plan.table = table;
	g_watchLive = false;
	g_watchScene = 0;
	FrameStepper::SetCatchUp(&WatchCatchUp);

	if (!SpectateViewer::Watch(host))
		return false;

	g_phase = Phase::Watching;
	Status("watching a table");
	return true;
}

void TableMatch::StopWatching()
{
	if (g_phase != Phase::Watching)
		return;

	SpectateViewer::Leave();
	g_phase = Phase::Idle;
}

bool TableMatch::IsWatching()
{
	return g_phase == Phase::Watching;
}

const char* TableMatch::StatusText()
{
	return g_status;
}
