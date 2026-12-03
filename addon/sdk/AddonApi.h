#pragma once

#include <cstddef>
#include <cstdint>

#define UNI2_ADDON_API_VERSION 3u

#define UNI2_MODMSG_MAGIC 0x32494e55u
#define UNI2_MODMSG_MAX_BYTES 4096
#define UNI2_MODMSG_FIRST_ADDON_KIND 5u
#define UNI2_ADDON_INIT_EXPORT "UNI2_AddonInit"
#define UNI2_ADDON_SHUTDOWN_EXPORT "UNI2_AddonShutdown"

extern "C" {

enum Uni2AddonLogLevel
{
	UNI2_LOG_INFO = 0,
	UNI2_LOG_WARN = 1,
	UNI2_LOG_ERROR = 2,
	UNI2_LOG_DEBUG = 3
};

enum Uni2AddonToastKind
{
	UNI2_TOAST_INFO = 0,
	UNI2_TOAST_SUCCESS = 1,
	UNI2_TOAST_WARNING = 2,
	UNI2_TOAST_ERROR = 3
};

enum Uni2GameEnding
{
	UNI2_ENDING_DECIDED = 0,
	UNI2_ENDING_OPPONENT_LEFT = 1,
	UNI2_ENDING_CONNECTION_LOST = 2
};

struct Uni2GameResult
{
	int ending;
	int winner;
	int localSide;
	uint64_t steamId[2];
	int chara[2];
	const uint8_t* record;
	size_t recordSize;
};

enum Uni2NetBackend
{
	UNI2_NET_NONE = 0,
	UNI2_NET_PLAYERS = 1,
	UNI2_NET_SPECTATOR = 2,
	UNI2_NET_UNKNOWN = 3
};

enum Uni2SpectateState
{
	UNI2_SPECTATE_IDLE = 0,
	UNI2_SPECTATE_ASKING = 1,
	UNI2_SPECTATE_PENDING = 2,
	UNI2_SPECTATE_WAITING = 3,
	UNI2_SPECTATE_ENTERING = 4,
	UNI2_SPECTATE_WATCHING = 5,
	UNI2_SPECTATE_REFUSED = 6,
	UNI2_SPECTATE_KICKED = 7
};

struct Uni2NetStatus
{
	uint32_t size;
	uint32_t session;
	int backend;
	bool netplayActive;
	bool synchronizing;
	bool hasPeer;
	uint32_t peerState;
	int peerPending;
	int peerPing;
	uint64_t peer;
	uint64_t lobby;
	int players;
	int spectators;
	int netplayFrame;
	int rollbacks;
};

struct Uni2ModMessageHeader
{
	uint32_t magic;
	uint16_t version;
	uint16_t kind;
};

struct Uni2AddonHost
{
	uint32_t apiVersion;
	const char* imVersion;
	const char* gameDir;
	const char* modRootDir;

	void (__stdcall* log)(int level, const char* message);
	void* (__stdcall* getD3D9Device)();
	void* (__stdcall* getGameWindow)();
	void* (__stdcall* getImGuiContext)();

	uintptr_t (__stdcall* rvaToAddress)(uintptr_t rva);
	uintptr_t (__stdcall* signatureAddress)(uintptr_t rva);
	bool (__stdcall* readMemory)(void* dst, uintptr_t address, size_t size);
	bool (__stdcall* writeMemory)(uintptr_t address, const void* src, size_t size);

	void (__stdcall* registerFrameCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerOverlayCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerHudCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerWndProcCallback)(
		bool (__stdcall* cb)(void* hwnd, uint32_t msg, uintptr_t wParam, intptr_t lParam, void* user),
		void* user);
	void (__stdcall* registerDeviceCallbacks)(
		void (__stdcall* onLost)(void*),
		void (__stdcall* onReset)(void*),
		void* user);

	void (__stdcall* showToast)(int kind, const char* title, const char* text);
	void (__stdcall* notify)(const char* text);
	bool (__stdcall* addMainMenuButton)(
		const char* id,
		const char* label,
		const char* summary,
		void (__stdcall* onToggle)(void*),
		bool (__stdcall* isOpen)(void*),
		void* user);

	void (__stdcall* registerRenderCallback)(void (__stdcall* cb)(void*), void* user);
	void (__stdcall* registerGameEvents)(
		void (__stdcall* onStarted)(void*),
		void (__stdcall* onEnded)(const Uni2GameResult* result, void*),
		void* user);
	void (__stdcall* setOverlayBlocksInput)(bool block);

	bool (__stdcall* createHook)(void* target, void* detour, void** original, const char* label);
	bool (__stdcall* createApiHook)(const char* moduleName, const char* functionName, void* detour, void** original);
	bool (__stdcall* setHookEnabled)(void* target, bool enabled);

	int (__stdcall* getScene)();
	int (__stdcall* getSceneFrames)();
	bool (__stdcall* isInMatch)();
	bool (__stdcall* isOnline)();
	bool (__stdcall* isSpectating)();
	int (__stdcall* getLocalSide)();
	int (__stdcall* getLoadedCharacter)(int side);
	const char* (__stdcall* getCharacterName)(int charaId);

	uint64_t (__stdcall* getLocalSteamId)();
	void (__stdcall* setRichPresenceNote)(const char* note);
	bool (__stdcall* getReplayFolder)(char* outBuf, size_t outSize);
	bool (__stdcall* saveReplayRecord)(
		const uint8_t* record,
		size_t size,
		const char* note,
		const char* name0,
		const char* name1,
		char* outPath,
		size_t outPathSize);

	bool (__stdcall* configGetString)(
		const char* section,
		const char* key,
		const char* fallback,
		char* outBuf,
		size_t outSize);
	int (__stdcall* configGetInt)(const char* section, const char* key, int fallback);
	void (__stdcall* configSetString)(const char* section, const char* key, const char* value);
	void (__stdcall* configSetInt)(const char* section, const char* key, int value);

	// ---- API v3 (check apiVersion >= 3 before using anything below) ----
	// Netplay, spectating, mod messages and frame pacing: what a network addon such as Great Lobby needs.

	// Fills out (set out->size = sizeof(Uni2NetStatus) first). False when out is null or too small.
	bool (__stdcall* getNetStatus)(Uni2NetStatus* out);
	void (__stdcall* netLog)(const char* message);

	// Mod messages ride IM's Steam P2P channel. Every message starts with a Uni2ModMessageHeader
	// (magic UNI2_MODMSG_MAGIC, your kind); kinds below UNI2_MODMSG_FIRST_ADDON_KIND belong to IM.
	bool (__stdcall* registerModMessages)(
		uint16_t kind,
		void (__stdcall* cb)(const uint8_t* data, int size, uint64_t from, void* user),
		void* user);
	bool (__stdcall* sendModMessage)(uint64_t to, const void* data, int size, uint32_t ttlMs, const char* label);

	// IM's spectator mode (Uni2SpectateState).
	int (__stdcall* getSpectateState)();
	bool (__stdcall* spectateWatch)(uint64_t host);
	// Leaves the host; with toMainMenu, also ends a spectated match that is running here.
	void (__stdcall* spectateLeave)(bool toMainMenu);
	bool (__stdcall* getSpectatorsAllowed)();
	void (__stdcall* setSpectatorsAllowed)(bool allowed);
	// Newest frame received from the host, and frames received but not played yet.
	int (__stdcall* getSpectateNewestFrame)();
	int (__stdcall* getSpectateBufferedFrames)();

	// When the game asks for a netplay session, cb may build it (return true) instead of IM. Null clears it.
	void (__stdcall* setSessionBuilder)(bool (__stdcall* cb)(void* holder, void* user), void* user);
	// Asked after every game update: true runs one more update in the same tick (up to 7). Null clears it.
	void (__stdcall* setCatchUp)(bool (__stdcall* cb)(void* user), void* user);
	// Asked before every Present: true skips showing that frame. Null clears it.
	void (__stdcall* setPresentSkip)(bool (__stdcall* cb)(void* user), void* user);

	// A full-screen addon screen owns the keyboard: IM's hotkeys and overlay keys stay off while it is set.
	void (__stdcall* setKeyboardModal)(bool modal);
	bool (__stdcall* isImOverlayOpen)();

	// IM palettes: a character's palette folder, re-reading it, and the colour worn in online matches.
	bool (__stdcall* getPaletteFolder)(int charaId, char* outBuf, size_t outSize);
	void (__stdcall* rescanPalettes)(int charaId);
	void (__stdcall* setNetworkPalettePick)(int charaId, int colour, const char* file);

	// True for the stages the game itself has (bg number), false for IM custom stages and empty slots.
	bool (__stdcall* isGameStage)(int number);

	// The game's own Steam lobby callbacks (lobby enter/created/data/chat/invite/kicked/match list/join
	// requested) pass through drop() first; true keeps that event from the game. IM wraps them from DllMain,
	// before the game registers them.
	void (__stdcall* registerSteamCallbackFilter)(bool (__stdcall* drop)(int callbackId, const void* data, void* user),
		void* user);

	// Bytes of match inputs this PC has sent to its spectators since the game started (only grows).
	uint64_t (__stdcall* getSpectateUploadBytes)();
};

typedef bool (__stdcall* Uni2AddonInitFn)(const Uni2AddonHost* host, const char* addonDir);
typedef void (__stdcall* Uni2AddonShutdownFn)();

}
