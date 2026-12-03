#include "GreatLobby/LobbyHub.h"

#include "Core/info.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Menus/ColourNameTable.h"
#include "GreatLobby/LobbyView.h"
#include "GreatLobby/MatchStats.h"
#include "GreatLobby/SteamCallbackFilter.h"
#include "GreatLobby/SteamLobbyApi.h"
#include "GreatLobby/TableMatch.h"
#include "Palette/NetworkPick.h"
#include "Palette/PaletteLibrary.h"
#include "GreatLobby/GameCustomColour.h"
#include "GreatLobby/Notify.h"
#include "GreatLobby/SessionLog.h"
#include "GreatLobby/Tournament.h"

#include "GreatLobby/CardShare.h"
#include "GreatLobby/GreatLobby.h"
#include "Game/Stages/StageLibrary.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <vector>

namespace {

using LobbyView::State;

constexpr const char* kHubKey = "ugl_hub";
constexpr const char* kVersion = "1";
constexpr const char* kChatPrefix = "ugl1|";
constexpr const char* kDemoId = "demo";
constexpr int kMaxTables = 6;
constexpr int kMaxResults = 50;
constexpr int kMaxChat = 8;
constexpr DWORD kRefreshMs = 500;
constexpr DWORD kInMatchOwnerMs = 2000;
constexpr DWORD kFightingOwnerMs = 5000;
constexpr DWORD kPingRetryMs = 1000;
constexpr DWORD kPendingGraceMs = 3000;
constexpr DWORD kToastMs = 3500;
constexpr int kPingGood = 60;
constexpr int kPingFair = 120;

struct CharacterInfo
{
	const char* id;
	const char* name;
	int game;
};

// Ordered like the game's own select screen; "game" is the game's character index.
const CharacterInfo kCharacters[] = {
	{ "hyde", "Hyde", 0 }, { "linne", "Linne", 1 }, { "waldstein", "Waldstein", 2 }, { "carmine", "Carmine", 3 },
	{ "orie", "Orie", 4 }, { "gordeau", "Gordeau", 5 }, { "merkava", "Merkava", 6 }, { "vatista", "Vatista", 7 },
	{ "seth", "Seth", 8 }, { "yuzuriha", "Yuzuriha", 9 }, { "hilda", "Hilda", 10 }, { "eltnum", "Eltnum", 11 },
	{ "nanase", "Nanase", 12 }, { "byakuya", "Byakuya", 13 }, { "akatsuki", "Akatsuki", 14 }, { "chaos", "Chaos", 15 },
	{ "wagner", "Wagner", 16 }, { "enkidu", "Enkidu", 17 }, { "londrekia", "Londrekia", 18 }, { "tsurugi", "Tsurugi", 19 },
	{ "uzuki", "Uzuki", 20 }, { "mika", "Mika", 21 }, { "kaguya", "Kaguya", 22 }, { "kuon", "Kuon", 23 },
	{ "phonon", "Phonon", 24 }, { "ogre", "Ogre", 25 }, { "izumi", "Izumi", 26 }, { "zohar", "Zohar", 27 },
};

// The game has 42 stock colours, but 41 and 42 did not show in table matches: only 1-40 are offered.
constexpr int kColourCount = 40;

// UNI2's own custom colours (its colour customiser): 5 slots per character, colours 43-47. They live in the
// player card (card + 0x2800), which is sent to the opponent, so their game builds them like in a normal room.
constexpr int kCustomFirstColour = 43;
constexpr int kCustomColours = 5;

bool IsGameCustomColour(int colour)
{
	return colour >= kCustomFirstColour && colour < kCustomFirstColour + kCustomColours;
}

int ValidColour(int colour)
{
	return (colour >= 1 && colour <= kColourCount) || IsGameCustomColour(colour) ? colour : 1;
}

struct Pop
{
	const char* code;
	const char* city;
};

const Pop kPops[] = {
	{ "gru", "São Paulo" }, { "scl", "Santiago" }, { "lim", "Lima" }, { "eze", "Buenos Aires" }, { "bog", "Bogotá" },
	{ "iad", "Washington" }, { "atl", "Atlanta" }, { "ord", "Chicago" }, { "dfw", "Dallas" }, { "lax", "Los Angeles" },
	{ "sea", "Seattle" }, { "mia", "Miami" }, { "fra", "Frankfurt" }, { "ams", "Amsterdã" }, { "lhr", "Londres" },
	{ "par", "Paris" }, { "mad", "Madri" }, { "sto", "Estocolmo" }, { "sto2", "Estocolmo" }, { "waw", "Varsóvia" },
	{ "vie", "Viena" }, { "hel", "Helsinque" }, { "tyo", "Tóquio" }, { "tyo2", "Tóquio" }, { "hkg", "Hong Kong" },
	{ "sgp", "Singapura" }, { "syd", "Sydney" }, { "bom", "Mumbai" }, { "maa", "Chennai" }, { "dxb", "Dubai" },
	{ "jnb", "Joanesburgo" }, { "seo", "Seul" },
};

struct RawLobby
{
	uint64_t id = 0;
	LobbyView::LobbyRow row;
	std::string country;
};

struct ChatEvent
{
	int type;
	uint64_t lobby;
	uint64_t user;
	int chatId;
	uint32_t change;
};

// Same layout as Steamworks' CCallbackBase.
class CallbackBase
{
public:
	virtual void Run(void* param) = 0;
	virtual void Run(void* param, bool, uint64_t) = 0;
	virtual int GetCallbackSizeBytes() = 0;

	uint8_t flags = 0;
	int id = 0;
};

SRWLOCK g_eventLock = SRWLOCK_INIT;
std::vector<ChatEvent> g_events;

class ChatListener final : public CallbackBase
{
public:
	ChatListener(int callback, int size) : m_size(size) { id = callback; }

	void Run(void* param) override
	{
		if (param == nullptr)
			return;

		const uint8_t* const bytes = static_cast<const uint8_t*>(param);
		ChatEvent event = {};
		event.type = id;
		memcpy(&event.lobby, bytes, sizeof(event.lobby));
		memcpy(&event.user, bytes + 8, sizeof(event.user));

		if (id == SteamLobbyApi::kCallbackLobbyChatMsg)
			memcpy(&event.chatId, bytes + 20, sizeof(event.chatId));
		else
			memcpy(&event.change, bytes + 24, sizeof(event.change));

		AcquireSRWLockExclusive(&g_eventLock);
		g_events.push_back(event);
		ReleaseSRWLockExclusive(&g_eventLock);
	}

	void Run(void* param, bool, uint64_t) override { Run(param); }
	int GetCallbackSizeBytes() override { return m_size; }

private:
	int m_size;
};

// "+great_lobby <id>" from a Steam invite or "Join game", waiting for the next Tick.
SRWLOCK g_connectLock = SRWLOCK_INIT;
std::string g_pendingConnect;

class ConnectListener final : public CallbackBase
{
public:
	ConnectListener() { id = SteamLobbyApi::kCallbackRichPresenceJoinRequested; }

	void Run(void* param) override
	{
		if (param == nullptr)
			return;

		char connect[257] = {};
		memcpy(connect, static_cast<const uint8_t*>(param) + 8, 256);

		AcquireSRWLockExclusive(&g_connectLock);
		g_pendingConnect = connect;
		ReleaseSRWLockExclusive(&g_connectLock);
	}

	void Run(void* param, bool, uint64_t) override { Run(param); }
	int GetCallbackSizeBytes() override { return 8 + 256; }
};

ConnectListener g_connectListener;
ChatListener g_chatListener(SteamLobbyApi::kCallbackLobbyChatMsg, 24);
ChatListener g_memberListener(SteamLobbyApi::kCallbackLobbyChatUpdate, 32);

bool g_initialised = false;
bool g_steam = false;
uint64_t g_self = 0;
int g_publishedWatch = -1;
DWORD g_hudCountedAt = 0;
DWORD g_watchLeaveAt = 0;

// Both players send "done" for a finished set: the owner acts on the first one, the history keeps one line.
struct DoneMark
{
	uint64_t a = 0;
	uint64_t b = 0;
	DWORD at = 0;
};

std::map<int, DoneMark> g_ownerDone;
std::map<int, DoneMark> g_loggedDone;
constexpr DWORD kDoneDedupMs = 90000;

// Auto-ready: seated at a table with an opponent, the player is marked ready after 10 s unless they leave.
constexpr DWORD kAutoReadyMs = 10000;
bool g_autoReady = true;
int g_autoSeat = 0;
uint64_t g_autoOpponent = 0;
DWORD g_autoReadyAt = 0;

// "+great_lobby <id>" from a Steam invite or "Join game" (callback 337, or the launch command line).
constexpr const char* kConnectPrefix = "+great_lobby ";

DWORD g_banCheckAt = 0;
bool g_scoreAnnounced = false;
std::string g_selfName;
std::string g_country;
std::string g_pingLocation;
DWORD g_pingTriedAt = 0;

std::vector<RawLobby> g_found;
uint64_t g_listCall = 0;
uint64_t g_createCall = 0;
uint64_t g_joinCall = 0;
uint64_t g_joinTarget = 0;
uint64_t g_passwordLobby = 0;   // the locked lobby waiting for its password on the on-screen keyboard

// Lobby passwords: only a salted hash goes into the lobby data (anyone can read lobby data).
std::string PasswordHash(uint64_t lobby, const std::string& password)
{
	uint64_t hash = 1469598103934665603ull;
	const std::string text = "ugl|" + std::to_string(lobby) + "|" + password;

	for (unsigned char c : text)
	{
		hash ^= c;
		hash *= 1099511628211ull;
	}

	char out[24] = {};
	sprintf_s(out, "%016llx", static_cast<unsigned long long>(hash));
	return out;
}
DWORD g_pendingUntil = 0;

uint64_t g_lobby = 0;
DWORD g_refreshedAt = 0;
DWORD g_toastAt = 0;
std::string g_myCharacter = "hyde";
int g_myColour = 1;
std::string g_myCustom;   // IM palette file worn over g_myColour in table matches (sent to the opponent by PaletteShare)

// "game:N" is the game's own custom colour N (1-5), rebuilt as a palette before every match.
constexpr const char* kGameCustomPrefix = "game:";

int GameCustomSlot(const std::string& custom)
{
	if (custom.rfind(kGameCustomPrefix, 0) != 0)
		return -1;

	const int slot = atoi(custom.c_str() + 5) - 1;
	return slot >= 0 && slot < GameCustomColour::kSlots ? slot : -1;
}

std::string CustomLabel(const std::string& file)
{
	const int slot = GameCustomSlot(file);

	if (slot >= 0)
		return "custom do jogo " + std::to_string(slot + 1);

	const size_t dot = file.rfind('.');
	return dot == std::string::npos ? file : file.substr(0, dot);
}
std::string g_glyphs = "xbox";
struct Preset
{
	bool saved = false;
	std::string name;
	std::string mode = "queue";
	int tables = 4;
	int capacity = 32;
	std::string ft = "FT2";
	std::string visibility = "public";
};
Preset g_preset;
int g_readyTable = 0;
int g_leavingTable = 0;
DWORD g_leaveSentAt = 0;
constexpr DWORD kLeaveRetryMs = 3000;
uint64_t g_cardSentTo = 0;
int g_pendingTable = 0;
int32_t g_pendingSeed = 0;
int g_pendingStage = 1;
int g_pendingBgm = 6;
DWORD g_pendingAt = 0;
constexpr DWORD kCountdownMs = 3000;
std::map<int, std::vector<uint64_t>> g_readyAt;
bool g_loadedMe = false;

State& S()
{
	return LobbyView::Get();
}

std::string FaceOf(const std::string& id)
{
	return "faces/" + id + ".png";
}

std::string ColourLabel(int colour);
void ApplyGlyphs();
int GameIndexOf(const std::string& id);
void OwnerGo(int table);
void StartMyMatch(int table, int32_t seed, int stage, int bgm);
void ApplyCustomPick();

std::string NameOfCharacter(const std::string& id)
{
	for (const CharacterInfo& info : kCharacters)
	{
		if (id == info.id)
			return info.name;
	}

	return "—";
}

bool IsCharacter(const std::string& id)
{
	for (const CharacterInfo& info : kCharacters)
	{
		if (id == info.id)
			return true;
	}

	return false;
}

std::string AssetFolder()
{
	return GetModDirectory() + UNI2_IM_DATA_FOLDER "\\great-lobby\\";
}

void LoadMe()
{
	std::ifstream file(AssetFolder() + "me.ini");
	std::string line;

	while (std::getline(file, line))
	{
		if (line.rfind("char=", 0) == 0 && IsCharacter(line.substr(5)))
		{
			g_myCharacter = line.substr(5);
			g_loadedMe = true;
		}

		if (line.rfind("colour=", 0) == 0)
			g_myColour = ValidColour(atoi(line.c_str() + 7));

		// Earlier builds wore the game's custom colours as IM palettes ("game:N"): now they are colours 43-47.
		if (line.rfind("custom=game:", 0) == 0)
		{
			const int slot = atoi(line.c_str() + 12);

			if (slot >= 1 && slot <= kCustomColours)
				g_myColour = kCustomFirstColour + slot - 1;
		}

		const size_t equals = line.find('=');

		if (equals == std::string::npos)
			continue;

		const std::string key = line.substr(0, equals);
		const std::string value = line.substr(equals + 1);

		if (key == "glyphs" && (value == "xbox" || value == "ps" || value == "flat"))
			g_glyphs = value;
		else if (key == "autoready") g_autoReady = value != "0";
		else if (key == "room_name") { g_preset.name = value; g_preset.saved = true; }
		else if (key == "room_mode" && (value == "queue" || value == "challenge")) g_preset.mode = value;
		else if (key == "room_tables") g_preset.tables = std::clamp(atoi(value.c_str()), 1, 6);
		else if (key == "room_capacity") g_preset.capacity = std::clamp(atoi(value.c_str()), 2, 250);
		else if (key == "room_ft" && value.size() == 3 && value[0] == 'F') g_preset.ft = value;
		else if (key == "room_visibility" && (value == "public" || value == "friends")) g_preset.visibility = value;
	}
}

void SaveMe()
{
	std::ofstream file(AssetFolder() + "me.ini", std::ios::trunc);
	file << "char=" << g_myCharacter << "\n" << "colour=" << g_myColour << "\n" << "custom=" << g_myCustom << "\n" << "glyphs=" << g_glyphs << "\n" << "autoready=" << (g_autoReady ? 1 : 0) << "\n";

	if (g_preset.saved)
	{
		file << "room_name=" << g_preset.name << "\n" << "room_mode=" << g_preset.mode << "\n"
			<< "room_tables=" << g_preset.tables << "\n" << "room_capacity=" << g_preset.capacity << "\n"
			<< "room_ft=" << g_preset.ft << "\n" << "room_visibility=" << g_preset.visibility << "\n";
	}
}

std::string IdText(uint64_t id)
{
	char text[24] = {};
	sprintf_s(text, "%llu", static_cast<unsigned long long>(id));
	return text;
}

uint64_t ParseId(const std::string& text)
{
	return _strtoui64(text.c_str(), nullptr, 10);
}

std::string RegionOf(const std::string& country)
{
	static const char* const southAmerica[] = { "AR", "CL", "PE", "CO", "UY", "PY", "BO", "EC", "VE" };
	static const char* const northAmerica[] = { "US", "CA", "MX" };
	static const char* const europe[] = { "PT", "ES", "FR", "DE", "IT", "GB", "NL", "BE", "SE", "NO", "FI", "DK", "PL", "AT",
		"CH", "IE", "CZ" };

	if (country == "BR")
		return "br";

	for (const char* code : southAmerica)
		if (country == code)
			return "sa";

	for (const char* code : northAmerica)
		if (country == code)
			return "na";

	for (const char* code : europe)
		if (country == code)
			return "eu";

	return country.empty() ? "" : "other";
}

// The nearest relay in a ping location string such as "gru=12+1/13+0,scl=40+4/...".
std::string NearestPop(const std::string& location)
{
	std::string best;
	int bestPing = 100000;
	size_t at = 0;

	while (at < location.size())
	{
		const size_t end = (std::min)(location.find(',', at), location.size());
		const std::string part = location.substr(at, end - at);
		const size_t equals = part.find('=');

		if (equals != std::string::npos)
		{
			const int ping = atoi(part.c_str() + equals + 1);

			if (ping > 0 && ping < bestPing)
			{
				bestPing = ping;
				best = part.substr(0, equals);
			}
		}

		at = end + 1;
	}

	return best;
}

std::string PlaceText(const std::string& country, const std::string& pop)
{
	std::string city;

	for (const Pop& entry : kPops)
	{
		if (pop == entry.code)
			city = entry.city;
	}

	if (city.empty() && !pop.empty())
	{
		city = pop;
		std::transform(city.begin(), city.end(), city.begin(), ::toupper);
	}

	if (country.empty())
		return city.empty() ? "Região desconhecida" : city;

	return city.empty() ? country : country + " · " + city;
}

void PingText(int ping, std::string& text, std::string& cls)
{
	if (ping < 0)
	{
		text = "? ms";
		cls = "unknown";
		return;
	}

	text = std::to_string(ping) + " ms";
	cls = ping <= kPingGood ? "good" : (ping <= kPingFair ? "fair" : "bad");
}

void AddChat(const std::string& kind, const std::string& author, const std::string& text, const std::string& colour = "#ecebf0")
{
	State& s = S();
	LobbyView::ChatLine line;
	line.kind = kind;
	line.author = author;
	line.text = text;
	line.colour = colour;
	s.chat.push_back(line);

	if (s.chat.size() > kMaxChat)
		s.chat.erase(s.chat.begin());
}

// A stable colour per player, so a conversation is easy to follow.
std::string ColourOf(uint64_t user)
{
	static const char* const kColours[] = { "#60a5fa", "#2dd4bf", "#f472b6", "#b08cf0", "#4ade80", "#fb923c", "#38bdf8", "#e879f9" };

	if (user == g_self)
		return "#cdb8f5";

	return kColours[(user ^ (user >> 17)) % (sizeof(kColours) / sizeof(kColours[0]))];
}

void SetPending(bool pending)
{
	SteamCallbackFilter::SetRequestPending(pending);

	if (!pending)
		g_pendingUntil = GetTickCount() + kPendingGraceMs;
}

// ---------------------------------------------------------------- browser

bool PassesFilters(const LobbyView::LobbyRow& row)
{
	const State& s = S();

	if (s.regionFilter != "all" && row.region != s.regionFilter)
		return false;

	if (s.pingFilter != "all")
	{
		const int limit = atoi(s.pingFilter.c_str());

		if (row.ping < 0 || row.ping > limit)
			return false;
	}

	return !s.freeOnly || !row.full;
}

void RebuildBrowser()
{
	State& s = S();
	s.lobbies.clear();

	std::vector<LobbyView::LobbyRow> rows;

	for (const RawLobby& raw : g_found)
		rows.push_back(raw.row);

	std::stable_sort(rows.begin(), rows.end(), [](const LobbyView::LobbyRow& a, const LobbyView::LobbyRow& b) {
		if (a.demo != b.demo)
			return !a.demo;

		const int pa = a.ping < 0 ? 100000 : a.ping;
		const int pb = b.ping < 0 ? 100000 : b.ping;
		return pa < pb;
	});

	for (const LobbyView::LobbyRow& row : rows)
	{
		if (PassesFilters(row))
			s.lobbies.push_back(row);
	}

	const int real = static_cast<int>(g_found.size());

	if (s.searching)
		s.browserStatus = "Procurando lobbies na Steam…";
	else if (!g_steam)
		s.browserStatus = "Steam indisponível · nenhum lobby pode ser listado";
	else
		s.browserStatus = std::to_string(real) + (real == 1 ? " lobby encontrado" : " lobbies encontrados") + " · " +
			std::to_string(static_cast<int>(s.lobbies.size())) + " na lista com os filtros";

	LobbyView::Dirty();
}

void ReadFoundLobbies(int count)
{
	g_found.clear();

	for (int i = 0; i < count; ++i)
	{
		const uint64_t id = SteamLobbyApi::LobbyAt(i);

		if (id == 0)
			continue;

		RawLobby raw;
		raw.id = id;
		raw.country = SteamLobbyApi::LobbyData(id, "country");

		LobbyView::LobbyRow& row = raw.row;
		row.id = IdText(id);
		row.name = SteamLobbyApi::LobbyData(id, "name");
		row.host = SteamLobbyApi::LobbyData(id, "host");
		row.members = SteamLobbyApi::MemberCount(id);
		row.capacity = SteamLobbyApi::MemberLimit(id);

		if (row.capacity <= 0)
			row.capacity = atoi(SteamLobbyApi::LobbyData(id, "cap").c_str());

		row.tables = std::clamp(atoi(SteamLobbyApi::LobbyData(id, "tables").c_str()), 1, kMaxTables);
		row.ft = SteamLobbyApi::LobbyData(id, "ft");
		row.region = RegionOf(raw.country);
		row.place = PlaceText(raw.country, SteamLobbyApi::LobbyData(id, "pop"));
		row.ping = SteamLobbyApi::EstimatePing(SteamLobbyApi::LobbyData(id, "ping_loc"));
		row.full = row.capacity > 0 && row.members >= row.capacity;
		row.locked = !SteamLobbyApi::LobbyData(id, "pwh").empty();
		PingText(row.ping, row.pingText, row.pingClass);

		if (row.name.empty())
			row.name = "Lobby sem nome";

		g_found.push_back(raw);
	}
}

// ---------------------------------------------------------------- demo lobby

void FillDemo()
{
	State& s = S();
	s.demo = true;
	s.mode = "queue";
	s.inQueue = false;
	s.isHost = false;
	s.roomName = "Noite de Quinta — Casuais BR";
	s.host = "Nyxie";
	s.place = "BR · São Paulo";
	s.ft = "FT2";
	s.members = 50;
	s.capacity = 64;
	s.queueSummary = "14 esperando · próxima luta entra na Mesa 6";
	s.filter = "all";
	s.watching = 1;

	struct Row
	{
		const char* state; const char* label;
		const char* a; const char* ac; int as; int ar;
		const char* b; const char* bc; int bs; int br;
		const char* detail; const char* tag; int viewers; int ping;
	};

	const Row rows[] = {
		{ "live", "Ao vivo", "Rafa", "hyde", 1, 1, "Kenji", "vatista", 1, 0, "Jogo 3 · Round 2", "FT2", 21, 38 },
		{ "live", "Ao vivo", "Sakura", "yuzuriha", 0, 1, "Tetsu", "gordeau", 1, 1, "Jogo 2 · Round 3", "FT2", 9, 61 },
		{ "sel", "Seleção", "Kaito", "waldstein", 0, 0, "Juju", "linne", 0, 0, "Seleção de personagem", "Kaito · 2 seguidas", 6, 44 },
		{ "live", "Ao vivo", "Vini", "akatsuki", 1, 0, "Lara", "phonon", 0, 1, "Jogo 2 · Round 2", "FT2", 14, 29 },
		{ "rem", "Revanche?", "Mori", "chaos", 1, 0, "Pinga", "mika", 2, 0, "Pinga venceu · revanche?", "FT2", 5, 83 },
		{ "free", "Livre", "", "", 0, 0, "", "", 0, 0, "Próximos da fila: Lumi vs Bia", "", 0, 0 },
	};

	s.tables.clear();
	int number = 1;
	int viewers = 0;

	for (const Row& row : rows)
	{
		LobbyView::Table table;
		table.number = number++;
		table.state = row.state;
		table.stateLabel = row.label;
		table.a = { "", row.a, NameOfCharacter(row.ac), FaceOf(row.ac), row.as, row.ar };
		table.b = { "", row.b, NameOfCharacter(row.bc), FaceOf(row.bc), row.bs, row.br };
		table.detail = row.detail;
		table.tag = row.tag;
		table.viewers = row.viewers;
		table.ping = row.ping;
		table.watching = table.number == s.watching;
		viewers += row.viewers;
		s.tables.push_back(table);
	}

	s.summary = "5 lutas ao vivo · 1 mesa livre · " + std::to_string(viewers) + " assistindo";

	const char* const pairs[][2] = { { "Lumi", "Bia" }, { "Dango", "Ryu" }, { "Gabs", "Nina" }, { "Caio", "Zé" }, { "Hana", "Duda" } };
	s.queue.clear();

	for (int i = 0; i < 5; ++i)
		s.queue.push_back({ i + 1, pairs[i][0], pairs[i][1], false, i == 0 });

	const char* const fighting[] = { "Rafa", "Kenji", "Sakura", "Tetsu", "Kaito", "Juju", "Vini", "Lara", "Mori", "Pinga" };
	const char* const fightingChars[] = { "hyde", "vatista", "yuzuriha", "gordeau", "waldstein", "linne", "akatsuki", "phonon",
		"chaos", "mika" };
	const char* const others[] = { "Lumi", "Bia", "Dango", "Ryu", "Gabs", "Nina", "Caio", "Zé", "Hana", "Duda", "Rafinha", "Bruxo",
		"Mafê", "Kuro", "Teco", "Shiro", "Lua", "Babi", "Thiago", "Mel", "Gui", "Alê", "Fefa", "Pedrão", "Vivi", "Neko", "Dudu",
		"Ari", "Kiko", "Lelê", "Bento", "Yumi", "Tati", "Jão", "Sol", "Iori", "Rin", "Leo" };

	auto member = [](const std::string& name, const std::string& character, const char* status, const std::string& label,
					  int ping) {
		LobbyView::Member m;
		m.id = "demo:" + name;
		m.name = name;
		m.character = NameOfCharacter(character);
		m.face = FaceOf(character);
		m.status = status;
		m.statusLabel = label;
		m.pingText = std::to_string(ping) + " ms";
		return m;
	};

	s.groups.clear();
	LobbyView::MemberGroup host{ "host", "Host", {} };
	LobbyView::Member nyxie = member("Nyxie", "carmine", "watch", "Host", 20);
	nyxie.host = true;
	host.members.push_back(nyxie);

	LobbyView::MemberGroup you{ "idle", "Você", {} };
	LobbyView::Member me = member(g_selfName.empty() ? "Você" : g_selfName, g_myCharacter, "idle", "Livre", 0);
	me.id = "self";
	me.me = true;
	me.pingText = "—";
	you.members.push_back(me);

	LobbyView::MemberGroup fight{ "fight", "Lutando", {} };
	for (int i = 0; i < 10; ++i)
		fight.members.push_back(member(fighting[i], fightingChars[i], "fight", "Mesa " + std::to_string(i / 2 + 1), 20 + i * 7));

	LobbyView::MemberGroup rest{ "idle", "Livres e assistindo", {} };
	for (int i = 0; i < static_cast<int>(sizeof(others) / sizeof(others[0])); ++i)
	{
		const char* const status = i < 10 ? "queue" : (i % 6 == 3 ? "afk" : "watch");
		const std::string label = i < 10 ? "Fila " + std::to_string(i / 2 + 1) + "º" : (i % 6 == 3 ? "Ausente" : "Assistindo");
		rest.members.push_back(member(others[i], kCharacters[(i * 7 + 3) % 28].id, status, label, 18 + (i * 13) % 90));
	}

	s.groups = { host, you, fight, rest };
	s.filters = { { "all", "Todos", 50 }, { "fight", "Lutando", 10 }, { "idle", "Livres", 39 } };

	s.chat.clear();
	AddChat("sys", "", "Mesa 3: Kaito venceu Dango por 2–1 e fica na mesa.");
	AddChat("msg", "Rafinha", "aquele shield no último round da mesa 1 foi absurdo", "#60a5fa");
	AddChat("msg", "Tetsu", "alguém pra treino de Gordeau depois?", "#2dd4bf");
	AddChat("host", "♛ Nyxie", "mesa 6 abre agora, Lumi vs Bia", "#fbbf24");
	AddChat("sys", "", "Você entrou na demonstração. Nada aqui vai para a Steam.");

	s.myStatus = "Livre";
	s.myStatusDetail = "demonstração · BR · São Paulo";
}

// ---------------------------------------------------------------- real lobby

struct Seat
{
	uint64_t a = 0;
	uint64_t b = 0;
	std::string state;
};

Seat ReadSeat(int number)
{
	Seat seat;
	char key[8] = {};
	sprintf_s(key, "t%d", number);
	const std::string value = SteamLobbyApi::LobbyData(g_lobby, key);

	if (value.empty())
		return seat;

	const size_t first = value.find(',');
	const size_t second = first == std::string::npos ? std::string::npos : value.find(',', first + 1);

	if (second == std::string::npos)
		return seat;

	seat.a = ParseId(value.substr(0, first));
	seat.b = ParseId(value.substr(first + 1, second - first - 1));
	seat.state = value.substr(second + 1);
	return seat;
}

void WriteSeat(int number, const Seat& seat)
{
	char key[8] = {};
	sprintf_s(key, "t%d", number);
	const std::string value = seat.a == 0 ? std::string() : IdText(seat.a) + "," + IdText(seat.b) + "," + seat.state;
	SteamLobbyApi::SetLobbyData(g_lobby, key, value.c_str());
}

void WriteTableScore(int number, int a, int b)
{
	char key[8] = {};
	sprintf_s(key, "s%d", number);
	const std::string value = std::to_string(a) + "," + std::to_string(b);
	SteamLobbyApi::SetLobbyData(g_lobby, key, value.c_str());
}

int TableCount()
{
	return std::clamp(atoi(SteamLobbyApi::LobbyData(g_lobby, "tables").c_str()), 1, kMaxTables);
}

int SeatOf(uint64_t user)
{
	const int tables = TableCount();

	for (int i = 1; i <= tables; ++i)
	{
		const Seat seat = ReadSeat(i);

		if (seat.a == user || seat.b == user)
			return i;
	}

	return 0;
}

bool IsMember(uint64_t user)
{
	const int count = SteamLobbyApi::MemberCount(g_lobby);

	for (int i = 0; i < count; ++i)
	{
		if (SteamLobbyApi::MemberAt(g_lobby, i) == user)
			return true;
	}

	return false;
}

std::string DisplayName(uint64_t user)
{
	if (user == g_self)
		return g_selfName;

	const std::string name = SteamLobbyApi::NameOf(user);
	return name.empty() ? "Jogador" : name;
}

std::string CharacterOf(uint64_t user)
{
	if (user == g_self)
		return g_myCharacter;

	const std::string id = SteamLobbyApi::MemberData(g_lobby, user, "char");
	return IsCharacter(id) ? id : "hyde";
}

LobbyView::Side SideOf(uint64_t user)
{
	LobbyView::Side side;

	if (user == 0)
		return side;

	const std::string character = CharacterOf(user);
	side.id = IdText(user);
	side.name = DisplayName(user);
	side.character = NameOfCharacter(character);
	side.face = FaceOf(character);
	return side;
}

// Who watches which table: each viewer marks "watch" = table in its member data, and players and viewers
// count the marks for the little spectator badge shown during the match.
bool Fighting();

void UpdateWatchers(DWORD now)
{
	State& s = S();

	if (g_lobby == 0)
	{
		g_publishedWatch = -1;
		return;
	}

	if (g_watchLeaveAt != 0 && static_cast<int>(now - g_watchLeaveAt) >= 0)
	{
		g_watchLeaveAt = 0;
		const int table = s.watching;
		LobbyHub::LeaveWatch();
		LobbyHub::Toast("Mesa " + std::to_string(table) + ": série encerrada, de volta ao lobby.");
	}

	const int watch = TableMatch::IsWatching() ? s.watching : 0;

	if (watch != g_publishedWatch)
	{
		g_publishedWatch = watch;
		SteamLobbyApi::SetMemberData(g_lobby, "watch", watch == 0 ? "" : std::to_string(watch).c_str());
	}

	const DWORD countEvery = Fighting() ? 2000 : 1000;

	if (now - g_hudCountedAt < countEvery)
		return;

	g_hudCountedAt = now;

	const int table = TableMatch::IsWatching() ? s.watching : TableMatch::PlayingTable();
	int count = 0;

	if (table != 0)
	{
		const std::string mark = std::to_string(table);
		const int members = SteamLobbyApi::MemberCount(g_lobby);

		for (int i = 0; i < members; ++i)
		{
			if (SteamLobbyApi::MemberData(g_lobby, SteamLobbyApi::MemberAt(g_lobby, i), "watch") == mark)
				++count;
		}
	}

	if (TableMatch::IsWatching() && s.watching != 0)
	{
		const Seat seat = ReadSeat(s.watching);
		LobbyView::Side a = seat.a != 0 ? SideOf(seat.a) : LobbyView::Side();
		LobbyView::Side b = seat.b != 0 ? SideOf(seat.b) : LobbyView::Side();
		char key[8] = {};
		sprintf_s(key, "s%d", s.watching);
		sscanf_s(SteamLobbyApi::LobbyData(g_lobby, key).c_str(), "%d,%d", &a.score, &b.score);

		if (a.name != s.watchA.name || b.name != s.watchB.name || a.score != s.watchA.score || b.score != s.watchB.score)
		{
			s.watchA = a;
			s.watchB = b;
			LobbyView::Dirty();
		}
	}

	const bool open = table != 0;

	{
		int live = 0;
		const int tables = TableCount();

		for (int i = 1; i <= tables; ++i)
			live += ReadSeat(i).state == "live" ? 1 : 0;

		MatchStats::SetLobbyLoad(count, live);
	}

	if (s.hudOpen != open || s.hudWatchers != count || s.hudTable != table)
	{
		s.hudOpen = open;
		s.hudWatchers = count;
		s.hudTable = table;
		LobbyView::Dirty();
	}
}

void PublishMe()
{
	if (g_lobby == 0)
		return;

	SteamLobbyApi::SetMemberData(g_lobby, "char", g_myCharacter.c_str());
	SteamLobbyApi::SetMemberData(g_lobby, "col", std::to_string(g_myColour).c_str());
	SteamLobbyApi::SetMemberData(g_lobby, "country", g_country.c_str());
	SteamLobbyApi::SetMemberData(g_lobby, "stats", (std::to_string(SessionLog::MyGames()) + "," + std::to_string(SessionLog::MyWins())).c_str());

	if (!g_pingLocation.empty())
		SteamLobbyApi::SetMemberData(g_lobby, "ping_loc", g_pingLocation.c_str());

}

// Queue mode: the owner keeps the queue as "id,id,id" in lobby data.
std::vector<uint64_t> ReadQueue()
{
	std::vector<uint64_t> queue;
	const std::string text = SteamLobbyApi::LobbyData(g_lobby, "queue");
	size_t at = 0;

	while (at < text.size())
	{
		const size_t end = (std::min)(text.find(',', at), text.size());
		const uint64_t id = ParseId(text.substr(at, end - at));

		if (id != 0)
			queue.push_back(id);

		at = end + 1;
	}

	return queue;
}

void WriteQueue(const std::vector<uint64_t>& queue)
{
	std::string text;

	for (uint64_t id : queue)
		text += (text.empty() ? "" : ",") + IdText(id);

	SteamLobbyApi::SetLobbyData(g_lobby, "queue", text.c_str());
}

int QueuePositionOf(uint64_t user)
{
	const std::vector<uint64_t> queue = ReadQueue();

	for (size_t i = 0; i < queue.size(); ++i)
	{
		if (queue[i] == user)
			return static_cast<int>(i) + 1;
	}

	return 0;
}

bool IsQueueMode()
{
	return SteamLobbyApi::LobbyData(g_lobby, "mode") != "challenge";
}

int SeatOf(uint64_t user);
bool IsMember(uint64_t user);

void OwnerQueue(uint64_t user, bool join)
{
	std::vector<uint64_t> queue = ReadQueue();
	const auto found = std::find(queue.begin(), queue.end(), user);

	if (join && found == queue.end() && SeatOf(user) == 0)
		queue.push_back(user);
	else if (!join && found != queue.end())
		queue.erase(found);
	else
		return;

	WriteQueue(queue);
}

// Comma-separated id lists kept in lobby data by the owner ("ban", "mute").
std::vector<uint64_t> ReadIdList(const char* key)
{
	std::vector<uint64_t> ids;
	const std::string text = SteamLobbyApi::LobbyData(g_lobby, key);
	size_t at = 0;

	while (at < text.size())
	{
		const size_t end = (std::min)(text.find(',', at), text.size());
		const uint64_t id = ParseId(text.substr(at, end - at));

		if (id != 0)
			ids.push_back(id);

		at = end + 1;
	}

	return ids;
}

void WriteIdList(const char* key, const std::vector<uint64_t>& ids)
{
	std::string text;

	for (uint64_t id : ids)
		text += (text.empty() ? "" : ",") + IdText(id);

	SteamLobbyApi::SetLobbyData(g_lobby, key, text.c_str());
}

bool InIdList(const char* key, uint64_t id)
{
	const std::vector<uint64_t> ids = ReadIdList(key);
	return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool IsWinnerStays()
{
	return SteamLobbyApi::LobbyData(g_lobby, "rot") == "ws";
}

std::string TourState()
{
	return SteamLobbyApi::LobbyData(g_lobby, "tour_state");
}

Tournament::Bracket LoadBracket()
{
	return Tournament::Decode(SteamLobbyApi::LobbyData(g_lobby, "tour"));
}

void SaveBracket(const Tournament::Bracket& bracket)
{
	SteamLobbyApi::SetLobbyData(g_lobby, "tour", Tournament::Encode(bracket).c_str());
}

// "st<table>" = "<id>,<sets won in a row>": the winner-stays streak of the player holding the table.
void ReadStreak(int table, uint64_t& id, int& count)
{
	char key[8] = {};
	sprintf_s(key, "st%d", table);
	const std::string text = SteamLobbyApi::LobbyData(g_lobby, key);
	const size_t comma = text.find(',');
	id = comma == std::string::npos ? 0 : ParseId(text.substr(0, comma));
	count = comma == std::string::npos ? 0 : atoi(text.c_str() + comma + 1);
}

void WriteStreak(int table, uint64_t id, int count)
{
	char key[8] = {};
	sprintf_s(key, "st%d", table);
	const std::string value = id == 0 ? std::string() : IdText(id) + "," + std::to_string(count);
	SteamLobbyApi::SetLobbyData(g_lobby, key, value.c_str());
}

// Owner: a set ended on a table. winner is 0 when the set did not finish normally.
void OwnerSetDone(int table, uint64_t a, uint64_t b, uint64_t winner)
{
	const uint64_t loser = winner == a ? b : (winner == b ? a : 0);

	if (TourState() == "live")
	{
		Tournament::Bracket bracket = LoadBracket();

		if (winner != 0)
			Tournament::Report(bracket, a, b, winner);
		else
			Tournament::FreeTable(bracket, table);

		Tournament::Advance(bracket);
		SaveBracket(bracket);
		WriteSeat(table, Seat());
		WriteStreak(table, 0, 0);
		return;
	}

	if (IsQueueMode() && IsWinnerStays() && winner != 0)
	{
		std::vector<uint64_t> queue = ReadQueue();
		queue.erase(std::remove_if(queue.begin(), queue.end(), [&](uint64_t id) { return id == a || id == b; }), queue.end());

		if (loser != 0 && IsMember(loser))
			queue.push_back(loser);

		uint64_t holder = 0;
		int streak = 0;
		ReadStreak(table, holder, streak);
		streak = holder == winner ? streak + 1 : 1;

		if (!queue.empty() && IsMember(winner))
		{
			Seat seat;
			seat.a = winner;
			seat.b = queue.front();
			seat.state = "sel";
			queue.erase(queue.begin());
			WriteSeat(table, seat);
			WriteStreak(table, winner, streak);
			SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "seat|" + std::to_string(table));
		}
		else
		{
			// Nobody waiting: the winner keeps the front of the line.
			WriteSeat(table, Seat());
			WriteStreak(table, 0, 0);

			if (IsMember(winner))
				queue.insert(queue.begin(), winner);
		}

		WriteQueue(queue);
		return;
	}

	WriteSeat(table, Seat());
	WriteStreak(table, 0, 0);
}

// Owner: seats the tournament's waiting matches on free tables; a player who left loses by walkover.
void OwnerTournament()
{
	Tournament::Bracket bracket = LoadBracket();

	if (bracket.IsEmpty())
		return;

	const std::string before = Tournament::Encode(bracket);

	for (Tournament::Match& match : bracket.rounds.back())
	{
		if (match.winner != 0)
			continue;

		if (match.a != 0 && match.b != 0 && (!IsMember(match.a) || !IsMember(match.b)))
		{
			match.winner = IsMember(match.a) ? match.a : match.b;
			match.table = 0;
			continue;
		}

		// Seated before, but the table no longer holds them (someone left it): back to waiting.
		if (match.table != 0)
		{
			const Seat seat = ReadSeat(match.table);
			const bool there = (seat.a == match.a && seat.b == match.b) || (seat.a == match.b && seat.b == match.a);

			if (!there)
				match.table = 0;
		}
	}

	Tournament::Advance(bracket);
	const int tables = TableCount();

	for (Tournament::Match* match : Tournament::Waiting(bracket))
	{
		if (SeatOf(match->a) != 0 || SeatOf(match->b) != 0)
			continue;

		for (int i = 1; i <= tables; ++i)
		{
			if (ReadSeat(i).a != 0)
				continue;

			Seat seat;
			seat.a = match->a;
			seat.b = match->b;
			seat.state = "sel";
			WriteSeat(i, seat);
			match->table = i;
			SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "seat|" + std::to_string(i));
			break;
		}
	}

	const uint64_t champion = bracket.Champion();

	if (champion != 0)
	{
		SteamLobbyApi::SetLobbyData(g_lobby, "tour_state", "done");
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "champ|" + IdText(champion));
	}

	const std::string after = Tournament::Encode(bracket);

	if (after != before)
		SaveBracket(bracket);
}

void OwnerDuties()
{
	if (SteamLobbyApi::Owner(g_lobby) != g_self)
		return;

	const int tables = TableCount();

	for (int i = 1; i <= tables; ++i)
	{
		const Seat seat = ReadSeat(i);

		if (seat.a != 0 && (!IsMember(seat.a) || !IsMember(seat.b)))
			WriteSeat(i, Seat());
	}

	const DWORD now = GetTickCount();

	if (now - g_banCheckAt >= 5000)
	{
		g_banCheckAt = now;

		for (uint64_t banned : ReadIdList("ban"))
		{
			if (IsMember(banned))
				SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "kick|" + IdText(banned));
		}
	}

	if (TourState() == "live")
	{
		OwnerTournament();
	}
	else if (IsQueueMode())
	{
		std::vector<uint64_t> queue = ReadQueue();
		const size_t before = queue.size();
		queue.erase(std::remove_if(queue.begin(), queue.end(), [](uint64_t id) { return !IsMember(id) || SeatOf(id) != 0; }),
			queue.end());

		// Fill free tables with the first two in line.
		for (int i = 1; i <= tables && queue.size() >= 2; ++i)
		{
			if (ReadSeat(i).a != 0)
				continue;

			Seat seat;
			seat.a = queue[0];
			seat.b = queue[1];
			seat.state = "sel";
			WriteSeat(i, seat);
			queue.erase(queue.begin(), queue.begin() + 2);
			SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "seat|" + std::to_string(i));
		}

		if (queue.size() != before)
			WriteQueue(queue);
	}

	if (!g_pingLocation.empty() && SteamLobbyApi::LobbyData(g_lobby, "ping_loc").empty())
	{
		SteamLobbyApi::SetLobbyData(g_lobby, "ping_loc", g_pingLocation.c_str());
		SteamLobbyApi::SetLobbyData(g_lobby, "pop", NearestPop(g_pingLocation).c_str());
	}
}

void RebuildTournamentView()
{
	State& s = S();
	s.tourState = TourState();
	s.tourIn = SteamLobbyApi::MemberData(g_lobby, g_self, "tour_in") == "1";
	s.tourCount = 0;
	const int members = SteamLobbyApi::MemberCount(g_lobby);

	for (int i = 0; i < members; ++i)
	{
		if (SteamLobbyApi::MemberData(g_lobby, SteamLobbyApi::MemberAt(g_lobby, i), "tour_in") == "1")
			++s.tourCount;
	}

	const Tournament::Bracket bracket = LoadBracket();
	s.tourRounds.clear();
	s.tourChampion = bracket.Champion() != 0 ? DisplayName(bracket.Champion()) : std::string();
	const int rounds = static_cast<int>(bracket.rounds.size());

	// The last round may not exist yet: name the rounds by how many the bracket will have.
	int total = 0;

	if (!bracket.rounds.empty())
	{
		for (size_t size = bracket.rounds.front().size(); size >= 1; size /= 2)
		{
			++total;

			if (size == 1)
				break;
		}
	}

	for (int r = 0; r < rounds; ++r)
	{
		LobbyView::TourRound round;
		round.name = Tournament::RoundName(r, (std::max)(total, rounds));

		for (const Tournament::Match& match : bracket.rounds[r])
		{
			LobbyView::TourMatch view;
			view.a = match.a != 0 ? DisplayName(match.a) : "—";
			view.b = match.b != 0 ? DisplayName(match.b) : "(passa direto)";
			view.bye = match.a == 0 || match.b == 0;
			view.winner = match.winner == 0 ? 0 : (match.winner == match.a ? 1 : 2);
			view.table = match.table;
			view.mine = match.a == g_self || match.b == g_self;
			round.matches.push_back(view);
		}

		s.tourRounds.push_back(round);
	}
}

void RebuildLobby()
{
	State& s = S();
	const uint64_t owner = SteamLobbyApi::Owner(g_lobby);

	s.demo = false;
	s.isHost = owner == g_self;
	s.roomName = SteamLobbyApi::LobbyData(g_lobby, "name");
	s.host = DisplayName(owner);
	s.ft = SteamLobbyApi::LobbyData(g_lobby, "ft");
	s.place = PlaceText(SteamLobbyApi::LobbyData(g_lobby, "country"), SteamLobbyApi::LobbyData(g_lobby, "pop"));
	s.members = SteamLobbyApi::MemberCount(g_lobby);
	s.capacity = SteamLobbyApi::MemberLimit(g_lobby);
	s.rotation = IsWinnerStays() ? "ws" : "queue";
	s.pinned = SteamLobbyApi::LobbyData(g_lobby, "pin");
	s.myGames = SessionLog::MyGames();
	RebuildTournamentView();

	const int tables = TableCount();
	int busy = 0;
	s.tables.clear();

	for (int i = 1; i <= tables; ++i)
	{
		const Seat seat = ReadSeat(i);
		LobbyView::Table table;
		table.number = i;

		if (seat.a == 0)
		{
			table.state = "free";
			table.stateLabel = "Livre";
			table.detail = "Mesa livre · desafie alguém na lista";
		}
		else
		{
			++busy;
			const bool live = seat.state == "live";
			table.state = live ? "live" : "sel";
			table.stateLabel = live ? "Ao vivo" : "Preparando";
			table.a = SideOf(seat.a);
			table.b = SideOf(seat.b);
			if (live)
			{
				char key[8] = {};
				sprintf_s(key, "s%d", i);
				int scoreA = 0;
				int scoreB = 0;

				if (sscanf_s(SteamLobbyApi::LobbyData(g_lobby, key).c_str(), "%d,%d", &scoreA, &scoreB) == 2)
				{
					table.a.score = scoreA;
					table.b.score = scoreB;
				}
			}

			table.detail = live ? "Partida em andamento" :
				(g_readyTable == i ? "Você está pronto · esperando o outro" : "Os dois apertam Pronto para começar");
			table.watching = TableMatch::IsWatching() && s.watching == i;
			{
				uint64_t holder = 0;
				int streak = 0;
				ReadStreak(i, holder, streak);
				table.streak = holder != 0 && (holder == seat.a || holder == seat.b) && streak >= 2 ? streak : 0;
				table.note = TourState() == "live" ? "Torneio" : "";
			}
			table.tag = s.ft;
			table.mine = seat.a == g_self || seat.b == g_self;
			table.ping = SteamLobbyApi::EstimatePing(SteamLobbyApi::MemberData(g_lobby, seat.a == g_self ? seat.b : seat.a,
				"ping_loc"));
		}

		s.tables.push_back(table);
	}

	s.summary = std::to_string(busy) + (busy == 1 ? " mesa ocupada" : " mesas ocupadas") + " · " +
		std::to_string(tables - busy) + (tables - busy == 1 ? " livre" : " livres");
	s.mode = IsQueueMode() ? "queue" : "challenge";
	s.queue.clear();
	const std::vector<uint64_t> queue = ReadQueue();

	if (s.mode == "queue")
	{
		for (size_t i = 0; i < queue.size(); i += 2)
		{
			LobbyView::QueuePair pair;
			pair.position = static_cast<int>(i / 2) + 1;
			pair.a = DisplayName(queue[i]);
			pair.b = i + 1 < queue.size() ? DisplayName(queue[i + 1]) : "aguardando…";
			pair.mine = queue[i] == g_self || (i + 1 < queue.size() && queue[i + 1] == g_self);
			pair.next = i == 0;
			s.queue.push_back(pair);
		}

		s.queueSummary = queue.empty() ? "Fila vazia · aperte X para entrar" :
			std::to_string(queue.size()) + " na fila · o host coloca os dois primeiros na próxima mesa livre";
	}
	else
	{
		s.queueSummary = "Modo desafio: escolha alguém na lista de membros e aperte A";
	}

	s.queuePosition = QueuePositionOf(g_self);
	s.inQueue = s.queuePosition != 0;

	LobbyView::MemberGroup host{ "host", "Host", {} };
	LobbyView::MemberGroup fight{ "fight", "Lutando", {} };
	LobbyView::MemberGroup idle{ "idle", "Livres", {} };

	const int count = s.members;

	for (int i = 0; i < count; ++i)
	{
		const uint64_t user = SteamLobbyApi::MemberAt(g_lobby, i);

		if (user == 0)
			continue;

		const std::string character = CharacterOf(user);
		const int seat = SeatOf(user);

		LobbyView::Member m;
		m.id = IdText(user);
		m.name = DisplayName(user);
		m.character = NameOfCharacter(character);
		m.face = FaceOf(character);
		m.me = user == g_self;
		m.host = user == owner;
		const int inLine = seat == 0 ? QueuePositionOf(user) : 0;
		m.status = seat != 0 ? "fight" : (inLine != 0 ? "queue" : (m.host ? "watch" : "idle"));
		m.statusLabel = seat != 0 ? "Mesa " + std::to_string(seat) :
			(inLine != 0 ? "Fila " + std::to_string(inLine) + "º" : (m.host ? "Host" : "Livre"));

		if (m.me)
		{
			m.pingText = "você";
		}
		else
		{
			std::string cls;
			PingText(SteamLobbyApi::EstimatePing(SteamLobbyApi::MemberData(g_lobby, user, "ping_loc")), m.pingText, cls);
		}

		if (m.host)
			host.members.push_back(m);
		else if (seat != 0)
			fight.members.push_back(m);
		else
			idle.members.push_back(m);
	}

	s.groups = { host, fight, idle };
	s.filters = {
		{ "all", "Todos", count },
		{ "fight", "Lutando", static_cast<int>(fight.members.size()) },
		{ "idle", "Livres", static_cast<int>(idle.members.size()) },
	};

	const int mySeat = SeatOf(g_self);

	// Seated with someone: they need my player card for the VS screen and the match (nick, rank).
	if (mySeat != 0)
	{
		const Seat seat = ReadSeat(mySeat);
		const uint64_t opponent = seat.a == g_self ? seat.b : seat.a;

		if (opponent != 0 && opponent != g_cardSentTo)
		{
			g_cardSentTo = opponent;
			CardShare::SendTo(opponent);
		}
	}
	else
	{
		g_cardSentTo = 0;
	}

	s.myStatus = mySeat != 0 ? "Na Mesa " + std::to_string(mySeat) :
		(s.inQueue ? "Na fila · " + std::to_string(s.queuePosition) + "º" : "Livre");
	s.myStatusDetail = s.place;

	LobbyView::Dirty();
}

void EnterLobby(uint64_t lobby)
{
	g_lobby = lobby;
	SteamCallbackFilter::AddOwnedLobby(lobby);

	if (InIdList("ban", g_self))
	{
		LOG("GreatLobby: banned from lobby %llu, leaving", static_cast<unsigned long long>(lobby));
		LobbyHub::LeaveLobby();
		LobbyHub::ShowNotice("Lobby fechado para você", "O host deste lobby removeu você antes. Escolha outro lobby.");
		return;
	}

	SessionLog::Clear();
	g_ownerDone.clear();
	g_loggedDone.clear();
	PublishMe();
	SteamLobbyApi::SetRichPresence("connect", (std::string(kConnectPrefix) + IdText(lobby)).c_str());

	State& s = S();
	s.screen = "lobby";
	s.chat.clear();
	s.filter = "all";
	AddChat("sys", "", "Você entrou em " + SteamLobbyApi::LobbyData(lobby, "name") + ".");
	RebuildLobby();
	LOG("GreatLobby: in lobby %llu, %d member(s)", static_cast<unsigned long long>(lobby), SteamLobbyApi::MemberCount(lobby));
}

// ---------------------------------------------------------------- chat protocol

void HandleCommand(uint64_t from, const std::string& text)
{
	if (text.rfind(kChatPrefix, 0) != 0)
	{
		const bool host = SteamLobbyApi::Owner(g_lobby) == from;

		if (!host && InIdList("mute", from))
			return;

		AddChat(host ? "host" : "msg", (host ? "♛ " : "") + DisplayName(from), text, host ? "#e0415a" : ColourOf(from));
		LobbyView::Dirty();
		return;
	}

	const std::string body = text.substr(strlen(kChatPrefix));
	const size_t bar = body.find('|');
	const std::string verb = body.substr(0, bar);
	const std::string arg = bar == std::string::npos ? std::string() : body.substr(bar + 1);
	const uint64_t target = ParseId(arg);
	State& s = S();

	if (verb == "ch")
	{
		if (target == g_self && SeatOf(g_self) == 0)
		{
			const std::string character = CharacterOf(from);
			s.challengeOpen = true;
			s.challengeFromId = IdText(from);
			s.challengeFromName = DisplayName(from);
			s.challengeFromFace = FaceOf(character);
			Notify::Attention();
		}

		AddChat("sys", "", DisplayName(from) + " desafiou " + DisplayName(target) + ".");
	}
	else if (verb == "ok")
	{
		AddChat("sys", "", DisplayName(from) + " aceitou o desafio de " + DisplayName(target) + ".");

		if (target == g_self)
			LobbyHub::Toast(DisplayName(from) + " aceitou! Indo para a mesa.");

		if (SteamLobbyApi::Owner(g_lobby) == g_self && SeatOf(from) == 0 && SeatOf(target) == 0)
		{
			const int tables = TableCount();

			for (int i = 1; i <= tables; ++i)
			{
				if (ReadSeat(i).a != 0)
					continue;

				Seat seat;
				seat.a = target;
				seat.b = from;
				seat.state = "sel";
				WriteSeat(i, seat);
				break;
			}
		}
	}
	else if (verb == "no")
	{
		if (target == g_self)
			LobbyHub::Toast(DisplayName(from) + " recusou o desafio.");

		if (s.pendingChallenge == IdText(from))
			s.pendingChallenge.clear();
	}
	else if (verb == "q+" || verb == "q-")
	{
		if (SteamLobbyApi::Owner(g_lobby) == g_self)
			OwnerQueue(from, verb == "q+");

		AddChat("sys", "", DisplayName(from) + (verb == "q+" ? " entrou na fila." : " saiu da fila."));
	}
	else if (verb == "seat")
	{
		const Seat seat = ReadSeat(atoi(arg.c_str()));

		if (seat.a == g_self || seat.b == g_self)
			LobbyHub::Toast("Sua vez! Você foi para a Mesa " + arg + ".");

		AddChat("sys", "", "Mesa " + arg + ": " + DisplayName(seat.a) + " vs " + DisplayName(seat.b) + ".");
	}
	else if (verb == "ready")
	{
		const int number = atoi(arg.c_str());
		const Seat seat = ReadSeat(number);

		if (SteamLobbyApi::Owner(g_lobby) == g_self && (seat.a == from || seat.b == from) && seat.state != "live")
		{
			std::vector<uint64_t>& ready = g_readyAt[number];

			if (std::find(ready.begin(), ready.end(), from) == ready.end())
				ready.push_back(from);

			if (std::find(ready.begin(), ready.end(), seat.a) != ready.end() &&
				std::find(ready.begin(), ready.end(), seat.b) != ready.end())
			{
				ready.clear();
				OwnerGo(number);
			}
		}

		AddChat("sys", "", DisplayName(from) + " está pronto na Mesa " + arg + ".");
	}
	else if (verb == "go")
	{
		// go|table|seed|stage|bgm
		int number = 0;
		int stage = 1;
		int bgm = 6;
		long long seed = 0;
		sscanf_s(arg.c_str(), "%d|%lld|%d|%d", &number, &seed, &stage, &bgm);
		const Seat seat = ReadSeat(number);
		AddChat("sys", "", "Mesa " + std::to_string(number) + ": a luta começou!");

		if (seat.a == g_self || seat.b == g_self)
		{
			// My card again, in case the first copy was lost: the opponent needs it before the VS screen.
			CardShare::SendTo(seat.a == g_self ? seat.b : seat.a);

			// Show the "match starting" screen first; Tick starts the match when the countdown ends.
			State& view = S();
			view.startingOpen = true;
			view.startingTable = number;
			view.startingCount = 3;
			view.startingA = SideOf(seat.a);
			view.startingB = SideOf(seat.b);
			view.pickerOpen = view.memberOpen = view.kbOpen = view.challengeOpen = false;
			g_pendingTable = number;
			g_pendingSeed = static_cast<int32_t>(seed);
			g_pendingStage = stage;
			g_pendingBgm = bgm;
			g_pendingAt = GetTickCount();
			LobbyView::Dirty();
		}
	}
	else if (verb == "score")
	{
		int number = 0;
		int game = 0;
		int a = 0;
		int b = 0;

		if (sscanf_s(arg.c_str(), "%d|%d|%d|%d", &number, &game, &a, &b) == 4)
		{
			TableMatch::AdoptScore(from, game, a, b);

			if (SteamLobbyApi::Owner(g_lobby) == g_self && number >= 1 && number <= TableCount())
			{
				const Seat seat = ReadSeat(number);

				if (seat.a == from)
					WriteTableScore(number, a, b);
			}

			LobbyView::Dirty();
		}
	}
	else if (verb == "again")
	{
		int number = 0;
		int choice = 0;
		sscanf_s(arg.c_str(), "%d|%d", &number, &choice);
		TableMatch::RemoteChoice(from, choice != 0);

		if (TableMatch::IsWatching() && S().watching == number)
		{
			const Seat seat = ReadSeat(number);
			const std::string label = choice != 0 ? "quer revanche" : "voltou ao lobby";

			if (from == seat.a)
				S().watchChoiceA = label;
			else if (from == seat.b)
				S().watchChoiceB = label;

			LobbyView::Dirty();
		}
	}
	else if (verb == "done")
	{
		const int number = atoi(arg.c_str());

		if (TableMatch::IsWatching() && S().watching == number && !S().watchSetDone)
		{
			S().watchSetDone = true;
			g_watchLeaveAt = GetTickCount() + 6000;
			LobbyView::Dirty();
		}

		int a = 0;
		int b = 0;
		int t = 0;
		unsigned long long idA = 0;
		unsigned long long idB = 0;
		const int parts = sscanf_s(arg.c_str(), "%d|%d|%d|%llu|%llu", &t, &a, &b, &idA, &idB);
		const Seat seat = ReadSeat(number);
		const uint64_t sideA = parts >= 5 ? idA : seat.a;
		const uint64_t sideB = parts >= 5 ? idB : seat.b;
		const bool scored = parts >= 3 && a != b;
		const uint64_t winner = !scored ? 0 : (a > b ? sideA : sideB);
		const DWORD now = GetTickCount();

		auto same = [&](const DoneMark& mark) {
			return mark.a == sideA && mark.b == sideB && now - mark.at < kDoneDedupMs;
		};

		if (SteamLobbyApi::Owner(g_lobby) == g_self && number >= 1 && number <= TableCount() &&
			(seat.a == from || seat.b == from) && !same(g_ownerDone[number]))
		{
			g_ownerDone[number] = { sideA, sideB, now };
			OwnerSetDone(number, sideA, sideB, winner);
		}

		if (parts >= 3 && sideA != 0 && !same(g_loggedDone[number]))
		{
			g_loggedDone[number] = { sideA, sideB, now };
			SYSTEMTIME clock = {};
			GetLocalTime(&clock);
			char time[8] = {};
			sprintf_s(time, "%02u:%02u", clock.wHour, clock.wMinute);

			SessionLog::Entry entry;
			entry.time = time;
			entry.table = number;
			entry.nameA = DisplayName(sideA);
			entry.nameB = DisplayName(sideB);
			entry.scoreA = a;
			entry.scoreB = b;
			entry.mine = sideA == g_self || sideB == g_self;
			entry.note = TourState() == "live" ? "Torneio" : "";
			SessionLog::Add(entry);
			LobbyHub::ShowHistory(S().historyOpen);
		}

		AddChat("sys", "", "Mesa " + std::to_string(t) + ": série encerrada" +
			(parts >= 3 ? " (" + std::to_string(a) + " × " + std::to_string(b) + ")." : "."));
	}
	else if (verb == "kick")
	{
		if (target == g_self && SteamLobbyApi::Owner(g_lobby) == from)
		{
			LobbyHub::LeaveLobby();
			LobbyHub::ShowNotice("Removido do lobby", "O host removeu você deste lobby.");
			return;
		}
	}
	else if (verb == "champ")
	{
		AddChat("sys", "", "Torneio encerrado. Campeão: " + DisplayName(target) + "!");

		if (target == g_self)
			Notify::Attention();
	}
	else if (verb == "free")
	{
		const int number = atoi(arg.c_str());

		if (SteamLobbyApi::Owner(g_lobby) == g_self && number >= 1 && number <= TableCount())
		{
			const Seat seat = ReadSeat(number);

			if (from == g_self || seat.a == from || seat.b == from)
				WriteSeat(number, Seat());
		}

		AddChat("sys", "", "Mesa " + arg + " foi liberada.");
	}

	LobbyView::Dirty();
}

// While the local player fights at a table, lobby events that are not about that table (chat, other tables,
// the queue) wait: they are handled one every kHeldEveryMs during the fight and all at once when it pauses.
// Each one costs a little frame time, and in a lobby with several live tables they add up to rollback.
struct HeldCommand
{
	uint64_t from;
	std::string text;
};

constexpr DWORD kHeldEveryMs = 500;
constexpr size_t kMostHeld = 256;

std::vector<HeldCommand> g_held;
DWORD g_heldServedAt = 0;

bool Fighting()
{
	uint32_t scene = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kSceneId)), scene);
	return TableMatch::PlayingTable() != 0 && !GreatLobby::IsOpen() && scene == GameOffsets::kSceneBattle;
}

// What the fight cannot wait for: anything about the local table or aimed at the local player, and what the
// lobby owner must answer (seating, ready, the queue) so the other tables are not held up.
bool Urgent(uint64_t from, const std::string& text)
{
	if (text.rfind(kChatPrefix, 0) != 0)
		return false;

	const std::string body = text.substr(strlen(kChatPrefix));
	const size_t bar = body.find('|');
	const std::string verb = body.substr(0, bar);
	const std::string arg = bar == std::string::npos ? std::string() : body.substr(bar + 1);
	const int mine = TableMatch::PlayingTable();

	if (ParseId(arg) == g_self || from == g_self)
		return true;

	if ((verb == "score" || verb == "again" || verb == "done" || verb == "go" || verb == "seat" || verb == "ready" ||
		verb == "free") && atoi(arg.c_str()) == mine)
		return true;

	const bool owner = SteamLobbyApi::Owner(g_lobby) == g_self;
	return owner && (verb == "ok" || verb == "ready" || verb == "q+" || verb == "q-" || verb == "free" || verb == "done");
}

void ServeHeld(DWORD now, bool fighting)
{
	if (g_held.empty())
		return;

	if (!fighting)
	{
		std::vector<HeldCommand> held;
		held.swap(g_held);

		for (const HeldCommand& command : held)
			HandleCommand(command.from, command.text);

		return;
	}

	if (now - g_heldServedAt < kHeldEveryMs)
		return;

	g_heldServedAt = now;
	const HeldCommand command = g_held.front();
	g_held.erase(g_held.begin());
	HandleCommand(command.from, command.text);
}

void DrainEvents()
{
	std::vector<ChatEvent> events;
	AcquireSRWLockExclusive(&g_eventLock);
	events.swap(g_events);
	ReleaseSRWLockExclusive(&g_eventLock);

	const bool fighting = Fighting();
	const DWORD now = GetTickCount();

	for (const ChatEvent& event : events)
	{
		if (event.lobby != g_lobby || g_lobby == 0)
			continue;

		if (event.type == SteamLobbyApi::kCallbackLobbyChatMsg)
		{
			uint64_t from = 0;
			std::string text;

			if (!SteamLobbyApi::ReadChat(g_lobby, event.chatId, from, text))
				continue;

			const bool hold = fighting && !Urgent(from, text) && g_held.size() < kMostHeld;
			MatchStats::OnLobbyEvent(hold);

			if (hold)
				g_held.push_back({ from, text });
			else
				HandleCommand(from, text);
		}
		else if (event.type == SteamLobbyApi::kCallbackLobbyChatUpdate)
		{
			const bool entered = (event.change & 1) != 0;
			AddChat("sys", "", DisplayName(event.user) + (entered ? " entrou no lobby." : " saiu do lobby."));
		}
	}

	ServeHeld(now, fighting);
}

// ---------------------------------------------------------------- table matches

void OwnerGo(int table)
{
	Seat seat = ReadSeat(table);

	if (seat.a == 0)
		return;

	std::vector<int> stages;

	for (int stage = 1; stage <= 40; ++stage)
	{
		if (StageLibrary::IsGameStage(stage))
			stages.push_back(stage);
	}

	const DWORD now = GetTickCount();
	const int32_t seed = static_cast<int32_t>((now * 2654435761u) ^ (static_cast<uint32_t>(seat.a) * 40503u) ^ table);
	const int stage = stages.empty() ? 1 : stages[(now / 7) % stages.size()];

	seat.state = "live";
	WriteSeat(table, seat);
	WriteTableScore(table, 0, 0);

	char message[96] = {};
	sprintf_s(message, "%sgo|%d|%d|%d|%d", kChatPrefix, table, seed, stage, 6);
	SteamLobbyApi::SendChat(g_lobby, message);
	LOG("GreatLobby: table %d starts, seed %d, stage %d", table, seed, stage);
}

int ColourOfMember(uint64_t user)
{
	if (user == g_self)
		return g_myColour - 1;

	const int colour = atoi(SteamLobbyApi::MemberData(g_lobby, user, "col").c_str());
	return ValidColour(colour) - 1;
}

void StartMyMatch(int table, int32_t seed, int stage, int bgm)
{
	const Seat seat = ReadSeat(table);
	TableMatch::Plan plan;
	plan.table = table;
	plan.side = seat.a == g_self ? 0 : 1;
	plan.opponent = plan.side == 0 ? seat.b : seat.a;
	plan.seed = seed;
	plan.stage = stage;
	plan.bgm = bgm;
	{
		const std::string ft = SteamLobbyApi::LobbyData(g_lobby, "ft");
		plan.winsNeeded = ft.size() >= 3 ? std::clamp(atoi(ft.c_str() + 2), 1, 9) : 2;
	}
	plan.chara[0] = GameIndexOf(CharacterOf(seat.a));
	plan.chara[1] = GameIndexOf(CharacterOf(seat.b));
	plan.colour[0] = ColourOfMember(seat.a);
	plan.colour[1] = ColourOfMember(seat.b);
	ApplyCustomPick();

	g_readyTable = 0;

	if (plan.chara[0] < 0 || plan.chara[1] < 0 || plan.opponent == 0)
	{
		LobbyHub::Toast("Não deu para montar a partida (personagem ou oponente faltando).");
		return;
	}

	if (!TableMatch::Start(plan))
	{
		LobbyHub::Toast(std::string("A partida não começou: ") + TableMatch::StatusText());
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "done|" + std::to_string(table));
		return;
	}

	GreatLobby::Suspend();
}

// ---------------------------------------------------------------- pending calls

void PollCalls()
{
	State& s = S();

	if (g_listCall != 0)
	{
		bool failed = false;
		int count = 0;

		if (SteamLobbyApi::PollList(g_listCall, failed, count))
		{
			g_listCall = 0;
			s.searching = false;
			SetPending(false);

			if (failed)
				g_found.clear();
			else
				ReadFoundLobbies(count);

			LOG("GreatLobby: lobby search %s, %d found", failed ? "failed" : "answered", count);
			RebuildBrowser();
		}
	}

	if (g_createCall != 0)
	{
		bool failed = false;
		uint64_t lobby = 0;

		if (SteamLobbyApi::PollCreated(g_createCall, failed, lobby))
		{
			g_createCall = 0;
			s.creating = false;
			SetPending(false);

			if (failed)
			{
				s.createStatus = "A Steam não criou o lobby. Tente de novo.";
				LobbyView::Dirty();
				return;
			}

			SteamCallbackFilter::AddOwnedLobby(lobby);
			const std::string name = s.createName.empty() ? "Sala de " + g_selfName : s.createName;
			const std::string tables = std::to_string(s.createTables);
			const std::string cap = std::to_string(s.createCapacity);
			SteamLobbyApi::SetLobbyData(lobby, kHubKey, "1");
			SteamLobbyApi::SetLobbyData(lobby, "ugl_v", kVersion);
			SteamLobbyApi::SetLobbyData(lobby, "name", name.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "host", g_selfName.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "tables", tables.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "ft", s.createFt.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "cap", cap.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "country", g_country.c_str());
			SteamLobbyApi::SetLobbyData(lobby, "mode", s.createMode.c_str());

			SteamLobbyApi::SetLobbyData(lobby, "rot", s.createRotation == "ws" ? "ws" : "queue");

			if (!s.createPassword.empty())
				SteamLobbyApi::SetLobbyData(lobby, "pwh", PasswordHash(lobby, s.createPassword).c_str());

			if (!g_pingLocation.empty())
			{
				SteamLobbyApi::SetLobbyData(lobby, "ping_loc", g_pingLocation.c_str());
				SteamLobbyApi::SetLobbyData(lobby, "pop", NearestPop(g_pingLocation).c_str());
			}

			LOG("GreatLobby: created lobby %llu, %s tables, %s people", static_cast<unsigned long long>(lobby), tables.c_str(),
				cap.c_str());
			EnterLobby(lobby);
		}
	}

	if (g_joinCall != 0)
	{
		bool failed = false;
		uint64_t lobby = 0;

		if (SteamLobbyApi::PollEntered(g_joinCall, failed, lobby))
		{
			g_joinCall = 0;
			SetPending(false);

			if (failed)
			{
				LobbyHub::Toast("Não deu para entrar nesse lobby (cheio ou fechado).");
				return;
			}

			EnterLobby(lobby != 0 ? lobby : g_joinTarget);
		}
	}
}

}

// ---------------------------------------------------------------- LobbyView

namespace LobbyView {

State& Get()
{
	static State state;
	return state;
}

}

// ---------------------------------------------------------------- public

void LobbyHub::Initialize()
{
	if (g_initialised)
		return;

	g_initialised = true;
	LoadMe();

	State& s = S();
	s.regionOptions = { { "all", "Todas" }, { "br", "Brasil" }, { "sa", "Am. do Sul" }, { "na", "Am. do Norte" }, { "eu", "Europa" } };
	s.pingOptions = { { "all", "Qualquer" }, { "60", "até 60" }, { "120", "até 120" }, { "200", "até 200" } };
	s.tableOptions = { 1, 2, 3, 4, 5, 6 };
	s.capacityOptions = { 8, 16, 32, 64, 100 };
	s.ftOptions = { { "FT1", "FT1" }, { "FT2", "FT2" }, { "FT3", "FT3" }, { "FT5", "FT5" } };
	s.quickPhrases = { { "gg", "GG" }, { "boa", "Boa!" }, { "wow", "QUE ISSO!!" }, { "kk", "kkkkk" },
		{ "no", "NÃOOO" }, { "bora", "Bora!" }, { "rev", "Revanche?" }, { "volto", "Já volto" } };
	s.autoReady = g_autoReady;

	for (const CharacterInfo& info : kCharacters)
		s.characters.push_back({ info.id, info.name, FaceOf(info.id), std::string("char-") + info.id, info.id == g_myCharacter });

	if (!g_loadedMe)
	{
		// No saved choice yet: start from the character and colour the game's network profile uses.
		int chara = -1;
		int colour = 0;
		TryReadMemory(&chara, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kNetworkProfile) +
			GameOffsets::kNetworkProfileChara), sizeof(chara));
		TryReadMemory(&colour, reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kNetworkProfile) +
			GameOffsets::kNetworkProfileColour), sizeof(colour));

		for (const CharacterInfo& info : kCharacters)
		{
			if (info.game == chara)
			{
				g_myCharacter = info.id;
				g_myColour = ValidColour(colour + 1);
			}
		}

		LOG("GreatLobby: no saved character, the game's profile says character %d colour %d", chara, colour);
	}

	CardShare::Initialize();
	g_steam = SteamLobbyApi::Initialize();

	if (g_steam)
	{
		g_self = SteamLobbyApi::SelfId();
		g_selfName = SteamLobbyApi::SelfName();
		g_country = SteamLobbyApi::Country();
		SteamLobbyApi::StartRelayNetwork();
		SteamLobbyApi::RegisterCallback(&g_chatListener, SteamLobbyApi::kCallbackLobbyChatMsg);
		SteamLobbyApi::RegisterCallback(&g_memberListener, SteamLobbyApi::kCallbackLobbyChatUpdate);
		SteamLobbyApi::RegisterCallback(&g_connectListener, SteamLobbyApi::kCallbackRichPresenceJoinRequested);

		// Started by Steam from an invite: the connect string is on the command line.
		const std::string line = SteamLobbyApi::LaunchCommandLine();
		const size_t at = line.find(kConnectPrefix);

		if (at != std::string::npos)
		{
			AcquireSRWLockExclusive(&g_connectLock);
			g_pendingConnect = line.substr(at);
			ReleaseSRWLockExclusive(&g_connectLock);
		}
	}

	if (g_selfName.empty())
		g_selfName = "Você";

	s.me = { IdText(g_self), g_selfName, NameOfCharacter(g_myCharacter), FaceOf(g_myCharacter), 0, 0 };
	s.myPlace = PlaceText(g_country, "");
	s.myColourLabel = ColourLabel(g_myColour);
	s.createName = "Sala de " + g_selfName;
	s.glyphs = g_glyphs;

	if (g_preset.saved)
	{
		if (!g_preset.name.empty())
			s.createName = g_preset.name;

		s.createMode = g_preset.mode;
		s.createTables = g_preset.tables;
		s.createCapacity = g_preset.capacity;
		s.createFt = g_preset.ft;
		s.createVisibility = g_preset.visibility;
	}

	ApplyGlyphs();

	LOG("GreatLobby: player %s (%s), character %s", g_selfName.c_str(), g_country.c_str(), g_myCharacter.c_str());
	RebuildBrowser();
}

// Seated with an opponent: a sound, the taskbar flashes, and after 10 s the player is marked ready.
void TickTurn(DWORD now)
{
	State& s = S();
	const int table = g_lobby != 0 ? SeatOf(g_self) : 0;
	const Seat seat = table != 0 ? ReadSeat(table) : Seat();
	const uint64_t opponent = seat.a == g_self ? seat.b : seat.a;
	const bool choosing = table != 0 && opponent != 0 && seat.state == "sel";

	if (!choosing)
	{
		g_autoSeat = 0;
		g_autoOpponent = 0;
		g_autoReadyAt = 0;

		if (s.autoReadyIn != 0)
		{
			s.autoReadyIn = 0;
			LobbyView::Dirty();
		}

		return;
	}

	if (table != g_autoSeat || opponent != g_autoOpponent)
	{
		g_autoSeat = table;
		g_autoOpponent = opponent;
		g_autoReadyAt = g_autoReady ? now + kAutoReadyMs : 0;
		Notify::Attention();
		LobbyHub::Toast("Sua vez na Mesa " + std::to_string(table) + " contra " + DisplayName(opponent) +
			(g_autoReady ? ". Pronto automático em 10 s." : "."));
	}

	// Still coming back from the last set (winner stays): the countdown waits until the game is back here.
	if (TableMatch::IsBusy() && g_autoReadyAt != 0)
		g_autoReadyAt = now + kAutoReadyMs;

	if (g_readyTable == table)
		g_autoReadyAt = 0;

	const int seconds = g_autoReadyAt == 0 ? 0 : static_cast<int>((g_autoReadyAt > now ? g_autoReadyAt - now : 0) / 1000 + 1);

	if (seconds != s.autoReadyIn)
	{
		s.autoReadyIn = seconds;
		LobbyView::Dirty();
	}

	if (g_autoReadyAt != 0 && now >= g_autoReadyAt)
	{
		g_autoReadyAt = 0;
		s.autoReadyIn = 0;
		LobbyHub::Ready(table);
	}
}

// A Steam invite or "Join game" for a Great Lobby lobby: join it (no password prompt: a member invited them).
void TickConnect()
{
	std::string connect;
	AcquireSRWLockExclusive(&g_connectLock);
	connect.swap(g_pendingConnect);
	ReleaseSRWLockExclusive(&g_connectLock);

	if (connect.empty())
		return;

	const size_t at = connect.find(kConnectPrefix);

	if (at == std::string::npos)
		return;

	const uint64_t lobby = ParseId(connect.substr(at + strlen(kConnectPrefix)));

	if (lobby == 0 || lobby == g_lobby)
		return;

	LOG("GreatLobby: invite to lobby %llu accepted", static_cast<unsigned long long>(lobby));

	if (g_lobby != 0)
		LobbyHub::Reset();

	g_passwordLobby = lobby;
	LobbyHub::JoinLobby(IdText(lobby));
	GreatLobby::Open();
}

void LobbyHub::Tick()
{
	if (!g_initialised)
		return;

	const DWORD now = GetTickCount();
	State& s = S();

	if (g_steam && g_pingLocation.empty() && now - g_pingTriedAt >= kPingRetryMs)
	{
		g_pingTriedAt = now;
		g_pingLocation = SteamLobbyApi::LocalPingLocation();

		if (!g_pingLocation.empty())
		{
			s.myPlace = PlaceText(g_country, NearestPop(g_pingLocation));
			PublishMe();
			LobbyView::Dirty();
			LOG("GreatLobby: relay network ready, nearest %s", NearestPop(g_pingLocation).c_str());
		}
	}

	if (g_pendingUntil != 0 && now >= g_pendingUntil && g_listCall == 0 && g_createCall == 0 && g_joinCall == 0)
	{
		g_pendingUntil = 0;
		SteamCallbackFilter::SetRequestPending(false);
	}

	if (g_steam)
	{
		PollCalls();
		DrainEvents();
	}

	UpdateWatchers(now);
	TickConnect();

	// In a match (playing, watching, coming back) the lobby is not on screen: no rebuild. The host still
	// seats the other tables, every 2 s.
	const bool inMatch = TableMatch::IsBusy() && !GreatLobby::IsOpen();

	if (!inMatch)
		TickTurn(now);

	const DWORD ownerEvery = Fighting() ? kFightingOwnerMs : kInMatchOwnerMs;

	if (g_lobby != 0 && s.screen == "lobby" && inMatch && now - g_refreshedAt >= ownerEvery)
	{
		g_refreshedAt = now;
		OwnerDuties();
	}
	else if (g_lobby != 0 && s.screen == "lobby" && !inMatch && now - g_refreshedAt >= kRefreshMs)
	{
		g_refreshedAt = now;
		OwnerDuties();
		RebuildLobby();
	}

	if (g_leavingTable != 0 && g_lobby != 0)
	{
		if (SeatOf(g_self) != g_leavingTable)
		{
			g_leavingTable = 0;
			Toast("Você saiu da mesa.");
		}
		else if (now - g_leaveSentAt >= kLeaveRetryMs)
		{
			g_leaveSentAt = now;
			SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "free|" + std::to_string(g_leavingTable));
		}
	}

	if (g_pendingTable != 0)
	{
		const DWORD elapsed = now - g_pendingAt;
		const int left = elapsed >= kCountdownMs ? 0 : static_cast<int>((kCountdownMs - elapsed + 999) / 1000);

		if (left != s.startingCount)
		{
			s.startingCount = left;
			LobbyView::Dirty();
		}

		if (elapsed >= kCountdownMs)
		{
			const int table = g_pendingTable;
			g_pendingTable = 0;
			StartMyMatch(table, g_pendingSeed, g_pendingStage, g_pendingBgm);
			s.startingOpen = false;
			LobbyView::Dirty();
		}
	}

	if (!s.toast.empty() && now - g_toastAt >= kToastMs)
	{
		s.toast.clear();
		LobbyView::Dirty();
	}
}

void LobbyHub::Refresh()
{
	State& s = S();

	if (!g_steam || g_listCall != 0)
	{
		RebuildBrowser();
		return;
	}

	SetPending(true);
	g_listCall = SteamLobbyApi::RequestLobbyList(kHubKey, "1", kMaxResults);
	s.searching = g_listCall != 0;

	if (g_listCall == 0)
		SetPending(false);

	RebuildBrowser();
}

void LobbyHub::JoinLobby(const std::string& id)
{
	State& s = S();

	if (id == kDemoId)
	{
		FillDemo();
		s.screen = "lobby";
		LobbyView::Dirty();
		return;
	}

	if (!g_steam || g_joinCall != 0)
		return;

	const uint64_t wanted = ParseId(id);

	if (!SteamLobbyApi::LobbyData(wanted, "pwh").empty() && g_passwordLobby != wanted)
	{
		g_passwordLobby = wanted;
		LobbyHub::OpenKeyboard("joinpw");
		return;
	}

	g_passwordLobby = 0;
	g_joinTarget = wanted;
	SteamCallbackFilter::AddOwnedLobby(g_joinTarget);
	SetPending(true);
	g_joinCall = SteamLobbyApi::JoinLobby(g_joinTarget);

	if (g_joinCall == 0)
	{
		SetPending(false);
		Toast("A Steam recusou a entrada.");
		return;
	}

	Toast("Entrando…");
}

void LobbyHub::CreateLobby()
{
	State& s = S();

	if (!g_steam)
	{
		s.createStatus = "Steam indisponível.";
		LobbyView::Dirty();
		return;
	}

	if (g_createCall != 0)
		return;

	const SteamLobbyApi::LobbyType type =
		s.createVisibility == "friends" ? SteamLobbyApi::LobbyType_FriendsOnly : SteamLobbyApi::LobbyType_Public;

	SetPending(true);
	g_createCall = SteamLobbyApi::CreateLobby(type, s.createCapacity);
	s.creating = g_createCall != 0;
	s.createStatus = s.creating ? "Criando o lobby na Steam…" : "A Steam recusou o pedido.";

	if (s.creating)
	{
		g_preset.saved = true;
		g_preset.name = s.createName;
		g_preset.mode = s.createMode;
		g_preset.tables = s.createTables;
		g_preset.capacity = s.createCapacity;
		g_preset.ft = s.createFt;
		g_preset.visibility = s.createVisibility;
		SaveMe();
	}

	if (!s.creating)
		SetPending(false);

	LobbyView::Dirty();
}

void LobbyHub::LeaveLobby()
{
	Reset();
	Refresh();
}

void LobbyHub::Reset()
{
	g_held.clear();
	State& s = S();

	if (g_lobby != 0)
	{
		if (QueuePositionOf(g_self) != 0)
		{
			if (SteamLobbyApi::Owner(g_lobby) == g_self)
				OwnerQueue(g_self, false);
			else
				SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "q-|");
		}

		const int seat = SeatOf(g_self);

		if (seat != 0)
		{
			if (SteamLobbyApi::Owner(g_lobby) == g_self)
				WriteSeat(seat, Seat());
			else
				SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "free|" + std::to_string(seat));
		}

		SteamLobbyApi::LeaveLobby(g_lobby);
		SteamLobbyApi::SetRichPresence("connect", "");
		LOG("GreatLobby: left lobby %llu", static_cast<unsigned long long>(g_lobby));
		g_lobby = 0;
	}

	s.demo = false;
	s.screen = "browser";
	s.challengeOpen = false;
	s.memberOpen = false;
	s.pickerOpen = false;
	s.kbOpen = false;
	s.chat.clear();
	s.tables.clear();
	s.groups.clear();
	s.queue.clear();
	s.historyOpen = false;
	s.tourOpen = false;
	s.history.clear();
	s.tourRounds.clear();
	s.pinned.clear();
	g_autoSeat = 0;
	g_autoReadyAt = 0;
	LobbyView::Dirty();
}

void LobbyHub::ToggleQueue()
{
	State& s = S();

	if (s.demo)
	{
		Toast("Na demonstração a fila é só de enfeite.");
		return;
	}

	if (g_lobby == 0)
		return;

	if (SeatOf(g_self) != 0)
	{
		ReleaseTable(SeatOf(g_self));
		return;
	}

	if (s.mode != "queue")
	{
		Toast("Este lobby é de desafio: escolha alguém na lista.");
		return;
	}

	const bool join = QueuePositionOf(g_self) == 0;

	if (SteamLobbyApi::Owner(g_lobby) == g_self)
	{
		OwnerQueue(g_self, join);
		AddChat("sys", "", g_selfName + (join ? " entrou na fila." : " saiu da fila."));
	}
	else
	{
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + (join ? "q+|" : "q-|"));
	}

	Toast(join ? "Você entrou na fila." : "Você saiu da fila.");
}

void LobbyHub::ShowNotice(const std::string& title, const std::string& text)
{
	State& s = S();
	s.noticeOpen = true;
	s.noticeTitle = title;
	s.noticeText = text;
	s.kbOpen = false;
	s.pickerOpen = false;
	s.memberOpen = false;
	s.challengeOpen = false;
	LobbyView::Dirty();
}

void LobbyHub::OpenMember(const std::string& id)
{
	State& s = S();
	const LobbyView::Member* found = nullptr;

	for (const LobbyView::MemberGroup& group : s.groups)
	{
		for (const LobbyView::Member& member : group.members)
		{
			if (member.id == id)
				found = &member;
		}
	}

	if (found == nullptr)
		return;

	if (found->me)
	{
		OpenPicker();
		return;
	}

	s.memberOpen = true;
	s.memberId = found->id;
	s.memberName = found->name;
	s.memberFace = found->face;
	s.memberCharacter = found->character;
	s.memberIsMe = false;
	s.memberBusy = found->status == "fight";
	{
		const uint64_t user = ParseId(found->id);
		const std::string pingLoc = SteamLobbyApi::MemberData(g_lobby, user, "ping_loc");
		const int ping = pingLoc.empty() ? SteamLobbyApi::kPingUnknown : SteamLobbyApi::EstimatePing(pingLoc);
		constexpr int kHighPing = 120;
		s.memberPing = ping < 0 ? "desconhecido" : std::to_string(ping) + " ms";
		s.memberPingHigh = ping >= kHighPing;
		s.memberPlace = PlaceText(SteamLobbyApi::MemberData(g_lobby, user, "country"), pingLoc.empty() ? "" : NearestPop(pingLoc));
		int games = 0;
		int wins = 0;
		sscanf_s(SteamLobbyApi::MemberData(g_lobby, user, "stats").c_str(), "%d,%d", &games, &wins);
		s.memberGames = games;
		s.memberRecord = games > 0 ? std::to_string(wins) + "V · " + std::to_string(games - wins) + "D" : std::string();
		s.memberCanModerate = g_lobby != 0 && SteamLobbyApi::Owner(g_lobby) == g_self;
		s.memberMuted = InIdList("mute", user);
	}
	LobbyView::Dirty();
}

void LobbyHub::Challenge()
{
	State& s = S();
	s.memberOpen = false;

	if (!s.demo && s.mode == "queue")
	{
		Toast("Este lobby usa fila: aperte X para entrar na fila.");
		return;
	}

	if (s.memberBusy)
	{
		Toast(s.memberName + " já está numa mesa.");
		return;
	}

	if (s.demo)
	{
		Toast("Desafio enviado para " + s.memberName + " (demonstração).");
		return;
	}

	if (g_lobby == 0)
		return;

	if (SeatOf(g_self) != 0)
	{
		Toast("Saia da sua mesa antes de desafiar.");
		return;
	}

	SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "ch|" + s.memberId);
	s.pendingChallenge = s.memberId;
	Toast("Desafio enviado para " + s.memberName + ".");
}

void LobbyHub::Accept()
{
	State& s = S();
	s.challengeOpen = false;

	if (g_lobby != 0)
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "ok|" + s.challengeFromId);

	LobbyView::Dirty();
}

void LobbyHub::Decline()
{
	State& s = S();
	s.challengeOpen = false;

	if (g_lobby != 0)
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "no|" + s.challengeFromId);

	LobbyView::Dirty();
}

void LobbyHub::ReleaseTable(int number)
{
	if (S().demo || g_lobby == 0)
		return;

	if (SteamLobbyApi::Owner(g_lobby) == g_self)
	{
		WriteSeat(number, Seat());
		RebuildLobby();
		return;
	}

	SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "free|" + std::to_string(number));

	// My own seat: keep asking the host until the table is free (the host may be busy in a match).
	if (SeatOf(g_self) == number)
	{
		g_leavingTable = number;
		g_leaveSentAt = GetTickCount();
		Toast("Saindo da mesa…");
	}
}

namespace {

int GameIndexOf(const std::string& id)
{
	for (const CharacterInfo& info : kCharacters)
	{
		if (id == info.id)
			return info.game;
	}

	return -1;
}

std::string HexOf(const uint8_t* rgb)
{
	char text[8] = {};
	sprintf_s(text, "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
	return text;
}

// The game's own colour table: three sample colours per palette, the ones its colour menu draws.
void BuildCustoms(const std::string& id)
{
	State& s = S();
	s.customs.clear();
	const int game = GameIndexOf(id);

	if (game < 0)
		return;

	const int worn = id == g_myCharacter ? g_myColour : 0;
	const bool gameSlots = GameCustomColour::IsAvailable();

	if (!gameSlots)
		return;

	LobbyView::CustomChip none;
	none.label = "Sem cor custom";
	none.domId = "custom-none";
	none.selected = !IsGameCustomColour(worn);
	s.customs.push_back(none);

	for (int slot = 0; gameSlots && slot < GameCustomColour::kSlots; ++slot)
	{
		LobbyView::CustomChip chip;
		chip.file = std::string(kGameCustomPrefix) + std::to_string(slot + 1);
		chip.label = "Custom do jogo " + std::to_string(slot + 1);
		chip.domId = "custom-game-" + std::to_string(slot + 1);
		chip.selected = worn == kCustomFirstColour + slot;
		s.customs.push_back(chip);
	}
}

void BuildColours(const std::string& id)
{
	State& s = S();
	BuildCustoms(id);
	s.colours.clear();
	const int game = GameIndexOf(id);

	for (int colour = 0; colour < kColourCount; ++colour)
	{
		LobbyView::ColourChip chip;
		chip.index = colour + 1;
		char label[8] = {};
		sprintf_s(label, "%02d", colour + 1);
		chip.label = label;
		chip.swatch1 = chip.swatch2 = chip.swatch3 = "#3a3742";

		uint8_t* const entry = game >= 0 ? ColourNameTable::Entry(game, colour) : nullptr;

		if (entry != nullptr)
		{
			uint8_t rgb[3][3] = {};
			bool ok = true;

			for (int swatch = 0; swatch < 3 && ok; ++swatch)
				ok = TryReadMemory(rgb[swatch], ColourNameTable::Swatch(entry, swatch), 3);

			if (ok)
			{
				chip.swatch1 = HexOf(rgb[0]);
				chip.swatch2 = HexOf(rgb[1]);
				chip.swatch3 = HexOf(rgb[2]);
			}
		}

		chip.domId = "colour-" + std::to_string(chip.index);
		chip.selected = chip.index == s.pickerColour;
		s.colours.push_back(chip);
	}
}

void ShowPickerCharacter(const std::string& id)
{
	State& s = S();
	s.pickerChar = id;
	s.pickerCharName = NameOfCharacter(id);
	s.pickerFace = FaceOf(id);

	for (LobbyView::Character& character : s.characters)
		character.selected = character.id == id;
}

std::string ColourLabel(int colour)
{
	if (IsGameCustomColour(colour))
		return "Custom do jogo " + std::to_string(colour - kCustomFirstColour + 1);

	char text[16] = {};
	sprintf_s(text, "Cor %02d", colour);
	return text;
}

// IM wears the network pick in online matches (PaletteChoice -> NetworkPick::FileFor) and PaletteShare sends it
// to the opponent and to viewers. An empty file falls back to the colour slot's own binding.
void ApplyCustomPick()
{
	const int game = GameIndexOf(g_myCharacter);

	if (game < 0)
		return;

	// The colour is the game's own (stock or custom slot): no IM palette is worn over it.
	NetworkPick::Remember(game, g_myColour - 1, "");

	if (IsGameCustomColour(g_myColour))
		LOG("GreatLobby: %s wears the game's custom colour %d (colour %d)", g_myCharacter.c_str(),
			g_myColour - kCustomFirstColour + 1, g_myColour);
}

void ApplyMe()
{
	State& s = S();
	ApplyCustomPick();
	s.myCustomLabel = g_myCustom.empty() ? std::string() : CustomLabel(g_myCustom);
	s.me.character = NameOfCharacter(g_myCharacter);
	s.me.face = FaceOf(g_myCharacter);
	s.myColourLabel = ColourLabel(g_myColour);

	for (LobbyView::MemberGroup& group : s.groups)
	{
		for (LobbyView::Member& member : group.members)
		{
			if (member.me)
			{
				member.character = s.me.character;
				member.face = s.me.face;
			}
		}
	}
}

}

void LobbyHub::OpenPicker()
{
	State& s = S();
	s.pickerOpen = true;
	s.pickerStep = "char";
	s.pickerColour = g_myColour;
	ShowPickerCharacter(g_myCharacter);
	BuildColours(g_myCharacter);
	s.focusRequest = "char-" + g_myCharacter;
	LobbyView::Dirty();
}

void LobbyHub::PickCharacter(const std::string& id)
{
	if (!IsCharacter(id))
		return;

	State& s = S();
	ShowPickerCharacter(id);

	// Same character again keeps the colour; a new one starts on its first colour.
	if (id != g_myCharacter)
		s.pickerColour = 1;
	else
		s.pickerColour = g_myColour;

	BuildColours(id);
	s.pickerStep = "colour";
	s.focusRequest = "colour-" + std::to_string(s.pickerColour);
	LobbyView::Dirty();
}

void LobbyHub::PickColour(int colour)
{
	State& s = S();

	if (s.pickerChar.empty() || colour < 1 || colour > kColourCount)
		return;

	if (s.pickerChar != g_myCharacter)
		g_myCustom.clear();

	g_myCharacter = s.pickerChar;
	g_myColour = colour;
	SaveMe();
	PublishMe();
	ApplyMe();

	s.pickerOpen = false;
	s.pickerStep = "char";
	Toast(s.me.character + " · " + ColourLabel(colour));
}

void LobbyHub::PickCustom(const std::string& file)
{
	State& s = S();

	if (s.pickerChar.empty())
		return;

	const int slot = GameCustomSlot(file);
	g_myCharacter = s.pickerChar;
	g_myColour = slot >= 0 ? kCustomFirstColour + slot : ValidColour(IsGameCustomColour(s.pickerColour) ? 1 : s.pickerColour);
	g_myCustom.clear();
	SaveMe();
	PublishMe();
	ApplyMe();

	s.pickerOpen = false;
	s.pickerStep = "char";
	Toast(s.me.character + " · " + ColourLabel(g_myColour));
}

void LobbyHub::PickerBack()
{
	State& s = S();

	if (s.pickerStep == "colour")
	{
		s.pickerStep = "char";
		s.focusRequest = "char-" + s.pickerChar;
	}
	else
	{
		s.pickerOpen = false;
	}

	LobbyView::Dirty();
}

void LobbyHub::CycleColour(int delta)
{
	State& s = S();

	if (!s.pickerOpen || s.pickerStep != "colour")
		return;

	const int from = IsGameCustomColour(s.pickerColour) ? 1 : s.pickerColour;
	s.pickerColour = (from - 1 + delta + kColourCount) % kColourCount + 1;

	for (LobbyView::ColourChip& chip : s.colours)
		chip.selected = chip.index == s.pickerColour;

	s.focusRequest = "colour-" + std::to_string(s.pickerColour);
	LobbyView::Dirty();
}

void LobbyHub::Watch(int number)
{
	State& s = S();

	if (!s.demo)
	{
		const Seat seat = ReadSeat(number);

		if (seat.a == 0 || seat.state != "live")
		{
			Toast("Essa mesa ainda não começou.");
			return;
		}

		if (TableMatch::IsWatching())
			TableMatch::StopWatching();

		if (!TableMatch::Watch(seat.a, number))
		{
			Toast("Não deu para assistir agora.");
			return;
		}

		TableMatch::SetWatchPlayers(seat.a, seat.b);

		s.watchChoiceA.clear();
		s.watchChoiceB.clear();
		s.watchChat = false;

		s.watching = number;
		s.watchSetDone = false;
		Toast("Entrando na Mesa " + std::to_string(number) + ": a partida aparece quando alcançar o ao vivo.");
		return;
	}

	s.watching = number;

	for (LobbyView::Table& table : s.tables)
		table.watching = table.number == number && table.state != "free";

	LobbyView::Dirty();
}

void LobbyHub::SendChat(const std::string& raw)
{
	constexpr size_t kMaxMessage = 200;
	std::string text = raw.substr(0, kMaxMessage);

	while (!text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\r'))
		text.pop_back();

	while (!text.empty() && text.front() == ' ')
		text.erase(text.begin());

	if (text.empty())
		return;

	// The protocol prefix is reserved for the mod's own commands.
	if (text.rfind(kChatPrefix, 0) == 0)
		text.insert(text.begin(), ' ');

	State& s = S();

	if (s.demo)
	{
		AddChat("msg", g_selfName, text, ColourOf(g_self));
		LobbyView::Dirty();
		return;
	}

	const bool host = g_lobby != 0 && SteamLobbyApi::Owner(g_lobby) == g_self;

	if (host && (text.rfind("/fixar ", 0) == 0 || text == "/desfixar"))
	{
		const std::string pin = text == "/desfixar" ? std::string() : text.substr(7);
		SteamLobbyApi::SetLobbyData(g_lobby, "pin", pin.c_str());
		Toast(pin.empty() ? "Mensagem fixada removida." : "Mensagem fixada no topo do chat.");
		return;
	}

	if (!host && g_lobby != 0 && InIdList("mute", g_self))
	{
		Toast("O host silenciou você neste lobby.");
		return;
	}

	// Steam echoes the line back to the sender too, so it shows up once, through the normal path.
	if (g_lobby == 0 || !SteamLobbyApi::SendChat(g_lobby, text))
		Toast("A mensagem não foi enviada.");
}

void LobbyHub::SendDraft()
{
	State& s = S();
	const std::string text = s.chatDraft;
	s.chatDraft.clear();
	SendChat(text);
	LobbyView::Dirty();
}

// ---------------------------------------------------------------- on-screen keyboard

namespace {

const char* const kKeyRows[] = {
	"1 2 3 4 5 6 7 8 9 0",
	"q w e r t y u i o p",
	"a s d f g h j k l ç",
	"z x c v b n m , . ?",
	"á é í ó ú ã õ â ê ô",
	"! @ # & - _ : ( ) *",
};

// One UTF-8 character to upper case: ASCII and Latin-1 (à-þ).
std::string UpperOf(const std::string& key)
{
	std::string out = key;

	if (out.size() == 1 && out[0] >= 'a' && out[0] <= 'z')
		out[0] = static_cast<char>(out[0] - 'a' + 'A');
	else if (out.size() == 2 && static_cast<unsigned char>(out[0]) == 0xC3)
	{
		const unsigned char second = static_cast<unsigned char>(out[1]);

		if (second >= 0xA0 && second <= 0xBE && second != 0xB7)
			out[1] = static_cast<char>(second - 0x20);
	}

	return out;
}

void RebuildKeys()
{
	State& s = S();
	s.kbRows.clear();

	for (const char* row : kKeyRows)
	{
		LobbyView::KeyRow keys;
		const std::string text = row;
		size_t at = 0;

		while (at < text.size())
		{
			const size_t end = (std::min)(text.find(' ', at), text.size());
			const std::string key = text.substr(at, end - at);
			const std::string shown = s.kbShift ? UpperOf(key) : key;
			keys.keys.push_back({ shown, shown });
			at = end + 1;
		}

		s.kbRows.push_back(keys);
	}
}

size_t Utf8Length(const std::string& text)
{
	size_t count = 0;

	for (unsigned char c : text)
	{
		if ((c & 0xC0) != 0x80)
			++count;
	}

	return count;
}

}

void LobbyHub::OpenKeyboard(const std::string& target)
{
	State& s = S();
	s.kbOpen = true;
	s.kbTarget = target;
	s.kbShift = target == "name";

	if (target == "name")
	{
		s.kbTitle = "Nome do lobby";
		s.kbText = s.createName;
		s.kbMax = 48;
	}
	else if (target == "password")
	{
		s.kbTitle = "Senha do lobby (vazio = sem senha)";
		s.kbText = s.createPassword;
		s.kbMax = 32;
	}
	else if (target == "joinpw")
	{
		s.kbTitle = "Este lobby tem senha";
		s.kbText.clear();
		s.kbMax = 32;
	}
	else
	{
		s.kbTitle = "Mensagem no chat";
		s.kbText = s.chatDraft;
		s.kbMax = 200;
	}

	RebuildKeys();
	LobbyView::Dirty();
}

void LobbyHub::KeyboardType(const std::string& utf8)
{
	State& s = S();

	if (!s.kbOpen || utf8.empty() || static_cast<int>(Utf8Length(s.kbText)) >= s.kbMax)
		return;

	s.kbText += utf8;

	// Like a phone keyboard: one capital, then back to lower case (the name starts capitalised).
	if (s.kbShift && s.kbTarget == "chat")
	{
		s.kbShift = false;
		RebuildKeys();
	}

	LobbyView::Dirty();
}

void LobbyHub::KeyboardTypeCodepoint(unsigned codepoint)
{
	if (codepoint < 32 || codepoint == 127)
		return;

	std::string utf8;

	if (codepoint < 0x80)
	{
		utf8 += static_cast<char>(codepoint);
	}
	else if (codepoint < 0x800)
	{
		utf8 += static_cast<char>(0xC0 | (codepoint >> 6));
		utf8 += static_cast<char>(0x80 | (codepoint & 0x3F));
	}
	else
	{
		utf8 += static_cast<char>(0xE0 | (codepoint >> 12));
		utf8 += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
		utf8 += static_cast<char>(0x80 | (codepoint & 0x3F));
	}

	const bool shift = S().kbShift;
	S().kbShift = false;
	KeyboardType(utf8);
	S().kbShift = shift;
}

void LobbyHub::KeyboardBackspace()
{
	State& s = S();

	if (s.kbText.empty())
		return;

	// Drop the whole last UTF-8 character, not just its last byte.
	size_t cut = s.kbText.size() - 1;

	while (cut > 0 && (static_cast<unsigned char>(s.kbText[cut]) & 0xC0) == 0x80)
		--cut;

	s.kbText.erase(cut);
	LobbyView::Dirty();
}

void LobbyHub::KeyboardShift()
{
	State& s = S();
	s.kbShift = !s.kbShift;
	RebuildKeys();
	LobbyView::Dirty();
}

void LobbyHub::KeyboardConfirm()
{
	State& s = S();

	if (!s.kbOpen)
		return;

	s.kbOpen = false;

	if (s.kbTarget == "name")
	{
		s.createName = s.kbText;
	}
	else if (s.kbTarget == "password")
	{
		s.createPassword = s.kbText;
	}
	else if (s.kbTarget == "joinpw")
	{
		const uint64_t lobby = g_passwordLobby;
		const bool right = lobby != 0 && PasswordHash(lobby, s.kbText) == SteamLobbyApi::LobbyData(lobby, "pwh");
		s.kbText.clear();
		LobbyView::Dirty();

		if (!right)
		{
			g_passwordLobby = 0;
			Toast("Senha incorreta.");
			return;
		}

		LobbyHub::JoinLobby(IdText(lobby));
		return;
	}
	else
	{
		s.chatDraft = s.kbText;
		SendDraft();
	}

	s.kbText.clear();
	LobbyView::Dirty();
}

void LobbyHub::KeyboardCancel()
{
	State& s = S();
	s.kbOpen = false;
	s.kbText.clear();
	LobbyView::Dirty();
}

void LobbyHub::Ready(int table)
{
	State& s = S();

	if (s.demo || g_lobby == 0 || SeatOf(g_self) != table)
		return;

	g_readyTable = table;
	SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "ready|" + std::to_string(table));
	Toast("Pronto! Esperando o oponente.");
}

void LobbyHub::ReadyMyTable()
{
	const int seat = g_lobby != 0 ? SeatOf(g_self) : 0;

	if (seat == 0)
	{
		Toast(S().mode == "queue" ? "Você ainda não está numa mesa (X entra na fila)." : "Você ainda não está numa mesa.");
		return;
	}

	if (ReadSeat(seat).state == "live")
		return;

	Ready(seat);
}

void LobbyHub::PostGameChoice(bool again)
{
	if (!TableMatch::InPostGame())
		return;

	TableMatch::Choose(again);

	if (g_lobby != 0)
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "again|" + std::to_string(TableMatch::CurrentPlan().table) +
			"|" + (again ? "1" : "0"));

	UpdatePostGame();
}

void LobbyHub::UpdatePostGame()
{
	State& s = S();
	const bool open = TableMatch::InPostGame();

	if (!open)
	{
		g_scoreAnnounced = false;

		if (s.postOpen)
		{
			s.postOpen = false;
			LobbyView::Dirty();
		}

		return;
	}

	int a = 0, b = 0, mine = -1, theirs = -1, seconds = 0, ft = 2, game = 1;
	TableMatch::PostGameState(a, b, mine, theirs, seconds, ft, game);
	const TableMatch::Plan& plan = TableMatch::CurrentPlan();
	if (plan.side == 0 && g_lobby != 0 && !g_scoreAnnounced)
	{
		g_scoreAnnounced = true;

		if (SteamLobbyApi::Owner(g_lobby) == g_self)
			WriteTableScore(plan.table, a, b);

		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "score|" + std::to_string(plan.table) + "|" +
			std::to_string(game) + "|" + std::to_string(a) + "|" + std::to_string(b));
	}
	const uint64_t sideA = plan.side == 0 ? g_self : plan.opponent;
	const uint64_t sideB = plan.side == 0 ? plan.opponent : g_self;

	auto label = [](int choice) {
		return choice < 0 ? std::string("escolhendo…") : (choice == 1 ? std::string("quer revanche") : std::string("voltou ao lobby"));
	};

	const bool changed = !s.postOpen || s.postScoreA != a || s.postScoreB != b || s.postSeconds != seconds ||
		s.postMine != label(mine) || s.postTheirs != label(theirs);

	if (!changed)
		return;

	s.postOpen = true;
	s.postA = SideOf(sideA);
	s.postB = SideOf(sideB);
	s.postScoreA = a;
	s.postScoreB = b;
	s.postFt = ft;
	s.postGame = game;
	s.postSeconds = seconds;
	s.postMine = label(mine);
	s.postTheirs = label(theirs);
	s.postSetDone = a >= ft || b >= ft;
	LobbyView::Dirty();
}

void LobbyHub::OnMatchFinished(int table)
{
	if (g_lobby == 0 || table == 0)
		return;

	int a = 0;
	int b = 0;
	TableMatch::LastScore(a, b);
	const TableMatch::Plan& plan = TableMatch::CurrentPlan();
	const uint64_t sideA = plan.side == 0 ? g_self : plan.opponent;
	const uint64_t sideB = plan.side == 0 ? plan.opponent : g_self;

	if (SeatOf(g_self) == table)
		SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "done|" + std::to_string(table) + "|" +
			std::to_string(a) + "|" + std::to_string(b) + "|" + IdText(sideA) + "|" + IdText(sideB));

	if (a != b && plan.opponent != 0)
	{
		const int mine = plan.side == 0 ? a : b;
		const int theirs = plan.side == 0 ? b : a;
		SessionLog::CountMine(mine > theirs);
		PublishMe();
	}

	S().screen = "lobby";
	Toast("Série encerrada: " + std::to_string(a) + " × " + std::to_string(b) + ". De volta ao lobby.");
}

void LobbyHub::ToggleWatchChat()
{
	State& s = S();

	if (!TableMatch::IsWatching())
		return;

	s.watchChat = !s.watchChat;

	if (!s.watchChat && s.kbOpen)
		LobbyHub::KeyboardCancel();

	LobbyView::Dirty();
}

void LobbyHub::LeaveWatch()
{
	State& s = S();

	if (!TableMatch::IsWatching())
		return;

	TableMatch::LeaveWatch(s.watching);
	s.watching = 0;
	s.watchStage = 0;
	s.watchSetDone = false;
	s.watchChat = false;
	g_watchLeaveAt = 0;

	for (LobbyView::Table& table : s.tables)
		table.watching = false;

	LobbyView::Dirty();
}

void LobbyHub::QuickMatch()
{
	State& s = S();

	if (g_lobby == 0 || s.demo)
		return;

	if (SeatOf(g_self) != 0)
	{
		Toast("Você já está numa mesa.");
		return;
	}

	if (IsQueueMode())
	{
		if (QueuePositionOf(g_self) != 0)
			Toast("Você já está na fila: posição " + std::to_string(QueuePositionOf(g_self)) + ".");
		else
			ToggleQueue();

		return;
	}

	uint64_t best = 0;
	int bestPing = 100000;
	const int members = SteamLobbyApi::MemberCount(g_lobby);

	for (int i = 0; i < members; ++i)
	{
		const uint64_t user = SteamLobbyApi::MemberAt(g_lobby, i);

		if (user == 0 || user == g_self || SeatOf(user) != 0)
			continue;

		const std::string pingLoc = SteamLobbyApi::MemberData(g_lobby, user, "ping_loc");
		int ping = pingLoc.empty() ? -1 : SteamLobbyApi::EstimatePing(pingLoc);
		ping = ping < 0 ? 5000 : ping;

		if (ping < bestPing)
		{
			bestPing = ping;
			best = user;
		}
	}

	if (best == 0)
	{
		Toast("Ninguém livre agora. Tente de novo em instantes.");
		return;
	}

	SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "ch|" + IdText(best));
	s.pendingChallenge = IdText(best);
	Toast("Partida rápida: desafio enviado para " + DisplayName(best) +
		(bestPing < 5000 ? " (" + std::to_string(bestPing) + " ms)." : "."));
}

void LobbyHub::Invite()
{
	if (g_lobby == 0)
		return;

	if (!SteamLobbyApi::OpenInviteDialog((std::string(kConnectPrefix) + IdText(g_lobby)).c_str()))
		Toast("A janela de convite da Steam não abriu (overlay da Steam desligado?).");
}

void LobbyHub::ShowHistory(bool open)
{
	State& s = S();
	s.historyOpen = open;
	s.history.clear();

	for (const SessionLog::Entry& entry : SessionLog::Entries())
	{
		LobbyView::HistoryRow row;
		row.time = entry.time;
		row.table = entry.table;
		row.a = entry.nameA;
		row.b = entry.nameB;
		row.scoreA = entry.scoreA;
		row.scoreB = entry.scoreB;
		row.mine = entry.mine;
		row.note = entry.note;
		s.history.push_back(row);
	}

	LobbyView::Dirty();
}

void LobbyHub::ShowTournament(bool open)
{
	S().tourOpen = open;

	if (open && g_lobby != 0)
		RebuildTournamentView();

	LobbyView::Dirty();
}

void LobbyHub::TournamentSignup()
{
	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self)
		return;

	SteamLobbyApi::SetLobbyData(g_lobby, "tour", "");
	SteamLobbyApi::SetLobbyData(g_lobby, "tour_state", "open");
	SteamLobbyApi::SendChat(g_lobby, "Inscrições do torneio abertas! Abra \"Torneio\" e aperte Participar.");
	RebuildTournamentView();
	LobbyView::Dirty();
}

void LobbyHub::TournamentJoin()
{
	if (g_lobby == 0 || TourState() != "open")
		return;

	const bool in = SteamLobbyApi::MemberData(g_lobby, g_self, "tour_in") == "1";
	SteamLobbyApi::SetMemberData(g_lobby, "tour_in", in ? "" : "1");
	Toast(in ? "Você saiu do torneio." : "Inscrito no torneio!");
	RebuildTournamentView();
	S().tourIn = !in;
	LobbyView::Dirty();
}

void LobbyHub::TournamentStart()
{
	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self || TourState() != "open")
		return;

	std::vector<uint64_t> players;
	const int members = SteamLobbyApi::MemberCount(g_lobby);

	for (int i = 0; i < members; ++i)
	{
		const uint64_t user = SteamLobbyApi::MemberAt(g_lobby, i);

		if (SteamLobbyApi::MemberData(g_lobby, user, "tour_in") == "1")
			players.push_back(user);
	}

	if (players.size() < 2)
	{
		Toast("O torneio precisa de pelo menos 2 inscritos.");
		return;
	}

	const Tournament::Bracket bracket = Tournament::Build(players, GetTickCount());
	SaveBracket(bracket);
	SteamLobbyApi::SetLobbyData(g_lobby, "tour_state", "live");
	SteamLobbyApi::SendChat(g_lobby, "Torneio começando com " + std::to_string(players.size()) +
		" jogadores! As partidas vão para as mesas sozinhas.");
	RebuildTournamentView();
	LobbyView::Dirty();
}

void LobbyHub::TournamentCancel()
{
	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self)
		return;

	SteamLobbyApi::SetLobbyData(g_lobby, "tour_state", "");
	SteamLobbyApi::SetLobbyData(g_lobby, "tour", "");
	SteamLobbyApi::SendChat(g_lobby, "O torneio foi encerrado pelo host.");
	RebuildTournamentView();
	LobbyView::Dirty();
}

void LobbyHub::KickMember()
{
	State& s = S();
	const uint64_t user = ParseId(s.memberId);

	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self || user == 0 || user == g_self)
		return;

	std::vector<uint64_t> bans = ReadIdList("ban");

	if (std::find(bans.begin(), bans.end(), user) == bans.end())
		bans.push_back(user);

	WriteIdList("ban", bans);
	SteamLobbyApi::SendChat(g_lobby, std::string(kChatPrefix) + "kick|" + IdText(user));
	s.memberOpen = false;
	Toast(s.memberName + " foi removido do lobby.");
}

void LobbyHub::MuteMember()
{
	State& s = S();
	const uint64_t user = ParseId(s.memberId);

	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self || user == 0 || user == g_self)
		return;

	std::vector<uint64_t> mutes = ReadIdList("mute");
	const auto found = std::find(mutes.begin(), mutes.end(), user);
	const bool muting = found == mutes.end();

	if (muting)
		mutes.push_back(user);
	else
		mutes.erase(found);

	WriteIdList("mute", mutes);
	s.memberMuted = muting;
	Toast(s.memberName + (muting ? " foi silenciado no chat." : " pode falar no chat de novo."));
	LobbyView::Dirty();
}

void LobbyHub::GiveHost()
{
	State& s = S();
	const uint64_t user = ParseId(s.memberId);

	if (g_lobby == 0 || SteamLobbyApi::Owner(g_lobby) != g_self || user == 0 || user == g_self)
		return;

	if (!SteamLobbyApi::SetOwner(g_lobby, user))
	{
		Toast("A Steam não passou o host.");
		return;
	}

	SteamLobbyApi::SendChat(g_lobby, "Passei o host para " + s.memberName + ".");
	s.memberOpen = false;
	LobbyView::Dirty();
}

void LobbyHub::ToggleAutoReady()
{
	State& s = S();
	g_autoReady = !g_autoReady;
	s.autoReady = g_autoReady;

	if (!g_autoReady)
		g_autoReadyAt = 0;

	SaveMe();
	LobbyView::Dirty();
}

void LobbyHub::CycleReaction(int delta)
{
	State& s = S();
	const int count = static_cast<int>(s.quickPhrases.size());

	if (count == 0)
		return;

	s.reaction = ((s.reaction + delta) % count + count) % count;
	LobbyView::Dirty();
}

void LobbyHub::SendReaction()
{
	State& s = S();

	if (s.reaction >= 0 && s.reaction < static_cast<int>(s.quickPhrases.size()))
		SendChat(s.quickPhrases[s.reaction].label);
}

bool LobbyHub::InLobby()
{
	return g_lobby != 0;
}

namespace {

void ApplyGlyphs()
{
	State& s = S();
	s.glyphs = g_glyphs;

	if (g_glyphs == "ps")
	{
		s.gA = "✕"; s.gB = "○"; s.gX = "□"; s.gY = "△"; s.gLB = "L1"; s.gRB = "R1"; s.gStart = "Options"; s.gBack = "Share";
	}
	else if (g_glyphs == "flat")
	{
		s.gA = "A"; s.gB = "B"; s.gX = "C"; s.gY = "D"; s.gLB = "L"; s.gRB = "R"; s.gStart = "Start"; s.gBack = "Select";
	}
	else
	{
		s.gA = "A"; s.gB = "B"; s.gX = "X"; s.gY = "Y"; s.gLB = "LB"; s.gRB = "RB"; s.gStart = "Start"; s.gBack = "Back";
	}
}

}

void LobbyHub::SetGlyphs(const std::string& style)
{
	if (style != "xbox" && style != "ps" && style != "flat")
		return;

	g_glyphs = style;
	ApplyGlyphs();
	SaveMe();
	LobbyView::Dirty();
}

void LobbyHub::Toast(const std::string& text)
{
	S().toast = text;
	g_toastAt = GetTickCount();
	LobbyView::Dirty();
}
