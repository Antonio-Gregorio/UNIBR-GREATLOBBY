#pragma once

#include <cstddef>
#include <cstdint>

namespace GameOffsets
{
	constexpr uintptr_t kPlayerDataSize = 0xbc0;

	constexpr uintptr_t kCharaArrayBase = 0xc65280;
	constexpr int kCharaArrayCount = 12;

	constexpr uintptr_t kPlayerDataPattern = 0x1c;

	constexpr uintptr_t kExternalInputFlag = 0x1d595ec;

	constexpr uintptr_t kBgPendingNumber = 0x657b80;

	constexpr uintptr_t kPlayerDataHp = 0x8c;
	constexpr uintptr_t kPlayerDataHpTrailing = 0x90;
	constexpr uintptr_t kPlayerDataHpRecord = 0x868;
	constexpr uintptr_t kHpRecordFirstSegment = 0x10;
	constexpr int kHpRecordSegments = 5;

	constexpr uintptr_t kSceneId = 0x5a4a84;
	constexpr uintptr_t kSceneRequest = 0x776b64;
	constexpr uintptr_t kSceneRequestFlag = 0x5a4a8c;
	constexpr uintptr_t kSceneResultA = 0x5a58d0;
	constexpr uintptr_t kSceneResultB = 0x5a58d4;

	constexpr uint32_t kSceneBattle = 1;
	constexpr uint32_t kSceneMenu = 3;
	constexpr uint32_t kSceneNetwork = 49;
	constexpr uint32_t kSceneMainMenu = 5;

	constexpr size_t kPlayerInfoStride = 0x4168;

	constexpr uintptr_t kBattleMode = 0x5a5948;
	constexpr uintptr_t kSubMode = 0x5a594c;
	constexpr uint32_t kBattleModeNetworkMenu = 0;
	constexpr int32_t kSubModeNone = -1;

	constexpr uintptr_t kRenderSizeWidthWrites[] = { 0x4df493, 0xd3dc7 };
	constexpr uintptr_t kRenderSizeHeightWrites[] = { 0x4df49d, 0xd3dd1 };
	constexpr uintptr_t kRenderSizeWidthLiterals[] = { 0x4df4b2, 0x4df4de };
	constexpr uintptr_t kRenderSizeHeightLiterals[] = { 0x4df4c2, 0x4df4d9 };

	constexpr uintptr_t kReferenceHalfWidth[] = { 0x569f38, 0x56a38c };
	constexpr uintptr_t kReferenceHalfHeight[] = { 0x569f40, 0x56a390 };

	constexpr uintptr_t kRenderDestWidthOperands[] = { 0x24178f, 0x2417d1, 0x243e64, 0x243e99 };
	constexpr uintptr_t kRenderDestHeightOperands[] = { 0x241787, 0x2417cb, 0x243e5e, 0x243e93 };
	constexpr uintptr_t kRenderBackBufferDestWidthOperands[] = { 0x4de49e, 0x4e01a5 };
	constexpr uintptr_t kRenderBackBufferDestHeightOperands[] = { 0x4de498, 0x4e019f };
	constexpr uintptr_t kRenderBackBufferSourceWidthOperands[] = { 0x4de48e, 0x4e0195 };
	constexpr uintptr_t kRenderBackBufferSourceHeightOperands[] = { 0x4de488, 0x4e018f };
	constexpr uintptr_t kRenderSwappedDestWidthOperands[] = { 0x4460d2, 0x45c3f5 };
	constexpr uintptr_t kRenderSwappedDestHeightOperands[] = { 0x4460cc, 0x45c3ef };
	constexpr uintptr_t kRenderSwappedSourceWidthOperands[] = { 0x4460c2, 0x45c3e5 };
	constexpr uintptr_t kRenderSwappedSourceHeightOperands[] = { 0x4460bc, 0x45c3df };

	constexpr uintptr_t kSearchPathGateWrite[2] = { 0x447612, 0x447964 };

	constexpr uintptr_t kRollbackCount = 0x845194;

	constexpr uintptr_t kGgpoSession = 0x4448858;
	constexpr uintptr_t kGgpoBackendVTable = 0x537910;
	constexpr uintptr_t kGgpoSpectatorBackendVTable = 0x5379f4;
	constexpr uintptr_t kGgpoPlayerEndpoints = 0xbd8;
	constexpr uintptr_t kGgpoSpectatorHostEndpoint = 0x450;
	constexpr uintptr_t kGgpoPlayerCount = 0x5d868;
	constexpr uintptr_t kGgpoSpectatorCount = 0x5d85c;
	constexpr uintptr_t kGgpoSynchronizing = 0x5d864;
	constexpr int kGgpoMostPlayers = 4;
	constexpr size_t kGgpoEndpointStride = 0x2e64;
	constexpr uintptr_t kGgpoEndpointUdp = 0x04;
	constexpr uintptr_t kGgpoEndpointSteamLow = 0x18;
	constexpr uintptr_t kGgpoEndpointSteamHigh = 0x1c;
	constexpr uintptr_t kGgpoEndpointRoundTrip = 0x860;
	constexpr uintptr_t kGgpoEndpointState = 0x888;
	constexpr uintptr_t kGgpoEndpointPendingOutput = 0x1ea8;
	constexpr uintptr_t kSessionManagerLobbyId = 0x849031;
	constexpr uintptr_t kNetplayActive = 0x5a49a0;
	constexpr uintptr_t kNetplayFrame = 0x5a49a4;

	constexpr uintptr_t kFnStartSessionFromDescription = 0x1c21c0;
	constexpr uintptr_t kFnSessionTeardown = 0x1c0550;
	constexpr uintptr_t kOnlineMatchFlag = 0x1d595ed;
	constexpr uintptr_t kNetworkProfile = 0xc7e670;
	constexpr uintptr_t kNetworkProfileChara = 0x4;
	constexpr uintptr_t kNetworkProfileColour = 0x8;
	constexpr uintptr_t kAfterMatchState = 0x84380c;
	constexpr int kAfterMatchAwaitRematch = 0x401;
	constexpr uintptr_t kReplayRecording = 0x1d8a044;
	constexpr uintptr_t kReplaySaveResult = 0x1e8a15c;
	constexpr uintptr_t kFnApplyMatchBlock = 0x447f60;

	constexpr uint32_t kGgpoStateRunning = 2;
	constexpr uint32_t kGgpoLocalPort = 0xe4a;

	constexpr size_t kSessionDescriptionSize = 0x280;
	constexpr uintptr_t kDescriptionGgpo = 0x00;
	constexpr uintptr_t kDescriptionLocalIndex = 0x08;
	constexpr uintptr_t kDescriptionLocalPort = 0x0c;
	constexpr uintptr_t kDescriptionFrameDelay = 0x10;
	constexpr uintptr_t kDescriptionPadSlot = 0x14;
	constexpr uintptr_t kDescriptionRemoteIp = 0x18;
	constexpr size_t kDescriptionRemoteIpBytes = 0x40;
	constexpr uintptr_t kDescriptionRemotePort = 0x58;
	constexpr uintptr_t kDescriptionRemoteSteamLow = 0x5c;
	constexpr uintptr_t kDescriptionRemoteSteamHigh = 0x60;
	constexpr uintptr_t kInputDelayOption = 0x5a862a;
	constexpr uintptr_t kNetplayPadSlot = 0x7762e8;

	constexpr uintptr_t kMatchRecords = 0x1d59b50;
	constexpr size_t kMatchRecordsSize = 0x80;
	constexpr uintptr_t kMatchKind = 0x1d58fe4;
	constexpr int kMatchKindPlayer = 2;
	constexpr uintptr_t kMatchLocalSide = 0x1d59520;
	constexpr uintptr_t kMatchRemoteSide = 0x1d59524;
	constexpr uintptr_t kMatchSettingsWin = 0x1d58fd4;
	constexpr uintptr_t kMatchSeedCounter = 0x1d595e0;
	constexpr uintptr_t kRoomSettings = 0x1d59860;
	constexpr uintptr_t kBattleCharaRecord = 0x776c78;
	constexpr size_t kBattleCharaRecordStride = 0x40;
	constexpr uintptr_t kBattleCharaColor = 0x758184;
	constexpr uintptr_t kBattleCharaExtra = 0x75818c;
	constexpr size_t kBattleCharaSlotStride = 0x1c;
	constexpr uintptr_t kBattleBgm = 0x4448fe4;
	constexpr uintptr_t kBattleRuleA = 0x4448798;
	constexpr uintptr_t kBattleRuleB = 0x444879c;
	constexpr uintptr_t kBattleRuleC = 0x4448768;
	constexpr uintptr_t kBattleRuleD = 0x444876c;

	constexpr uintptr_t kRoomTaskState = 0xcbcf90;
	constexpr uintptr_t kRoomLocalMember = 0xcbcfd4;
	constexpr uintptr_t kRoomOrderCount = 0x1eaffb8;
	constexpr uintptr_t kRoomOrder = 0x1eaffbc;
	constexpr uintptr_t kBattleStartSessionStep = 0x43fce10;
	constexpr uintptr_t kBattleStartHandshake = 0x3805598;
	constexpr uintptr_t kNetworkSubScene = 0x1eb0060;
	constexpr uintptr_t kNetworkSubTask = 0x1eb006c;
	constexpr uintptr_t kNetworkExitStage = 0x1d5a53c;
	constexpr uintptr_t kNetworkExitResult = 0x1d5a540;
	constexpr uintptr_t kNetworkCommand = 0x1eb859c;
	constexpr int kNetworkExitResultRoom = 1;
	constexpr int kNetworkExitStageDispatch = 3;
	constexpr int kNetworkCommandRoomBattle = 4;
	constexpr int kRoomTaskBarrier = 0x17;
	constexpr int kRoomTaskBattle = 0x18;
	constexpr uintptr_t kFnRoomRulesToBattle = 0x2ca030;
	constexpr uintptr_t kFnRoomMatchStarting = 0x2cbfa0;
	constexpr uintptr_t kExternalInputExtra = 0x1d595f0;
	constexpr int kSceneRoomBattleStart = 15;

	constexpr uintptr_t kPlayerCardBlock = 0x5be238;
	constexpr size_t kPlayerCardBlockSize = 0x4000;

	constexpr uintptr_t kColourSlotsLive = 0x4433ef0;

	constexpr int kColourCharacterMax = 64;

	constexpr int kColourSlotsPerCharacter = 8;
	constexpr int kColourEntriesPerSlot = 8;

	constexpr uintptr_t kColourNameTable = 0x85d4e4;
	constexpr uintptr_t kColourNameTableIndex = 0x874704;
	constexpr uintptr_t kColourNameCharaStride = 0x8d0;
	constexpr uintptr_t kColourNameStride = 0x30;
	constexpr uintptr_t kColourNameSwatch = 0x4;
	constexpr uintptr_t kColourNameSwatchStride = 0x4;
}
