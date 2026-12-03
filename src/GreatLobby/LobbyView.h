#pragma once

#include <string>
#include <vector>

// Everything the Great Lobby pages show. LobbyHub fills it, LobbyModel binds it to RmlUi.
namespace LobbyView
{
	struct Side
	{
		std::string id;
		std::string name;
		std::string character;
		std::string face;
		int score = 0;
		int rounds = 0;
	};

	struct Table
	{
		int number = 0;
		std::string state;
		std::string stateLabel;
		Side a;
		Side b;
		std::string detail;
		std::string tag;
		int viewers = 0;
		int ping = 0;
		bool watching = false;
		bool mine = false;
		int streak = 0;          // "quem ganha fica": sets the player on side a has won in a row
		std::string note;        // "Torneio · Semifinal" when it is a tournament match
	};

struct HistoryRow
	{
		std::string time;
		int table = 0;
		std::string a;
		std::string b;
		int scoreA = 0;
		int scoreB = 0;
		bool mine = false;
		std::string note;
	};

	struct TourMatch
	{
		std::string a;
		std::string b;
		int winner = 0;          // 0 open, 1 = a, 2 = b
		int table = 0;
		bool mine = false;
		bool bye = false;
	};

	struct TourRound
	{
		std::string name;
		std::vector<TourMatch> matches;
	};

	struct QueuePair
	{
		int position = 0;
		std::string a;
		std::string b;
		bool mine = false;
		bool next = false;
	};

	struct Member
	{
		std::string id;
		std::string name;
		std::string character;
		std::string face;
		std::string status;
		std::string statusLabel;
		std::string pingText;
		bool me = false;
		bool host = false;
	};

	struct MemberGroup
	{
		std::string key;
		std::string title;
		std::vector<Member> members;
	};

	struct Filter
	{
		std::string key;
		std::string label;
		int count = 0;
	};

	struct ChatLine
	{
		std::string kind;
		std::string author;
		std::string colour = "#e8e9f6";
		std::string text;
	};

	struct LobbyRow
	{
		std::string id;
		std::string name;
		std::string host;
		int members = 0;
		int capacity = 0;
		int tables = 0;
		std::string ft;
		std::string region;
		std::string place;
		int ping = -1;
		std::string pingText;
		std::string pingClass;
		bool demo = false;
		bool full = false;
		bool locked = false;   // needs a password
	};

	struct Character
	{
		std::string id;
		std::string name;
		std::string face;
		std::string domId;
		bool selected = false;
	};

	struct Option
	{
		std::string key;
		std::string label;
	};

	// One of the game's 42 colours for a character, with the three sample colours the game shows.
	struct ColourChip
	{
		int index = 0;
		std::string label;
		std::string swatch1;
		std::string swatch2;
		std::string swatch3;
		std::string domId;
		bool selected = false;
	};

	struct CustomChip
	{
		std::string file;     // empty = the game's colour, no custom palette
		std::string label;
		std::string domId;
		bool selected = false;
	};

	struct KeyCap
	{
		std::string label;
		std::string value;
	};

	struct KeyRow
	{
		std::vector<KeyCap> keys;
	};

	struct State
	{
		std::string screen = "browser";

		Side me;
		std::string myPlace;

		// Lobby browser
		std::vector<LobbyRow> lobbies;
		std::string browserStatus = "Procurando lobbies…";
		std::string regionFilter = "all";
		std::string pingFilter = "all";
		bool freeOnly = false;
		bool searching = false;
		std::vector<Option> regionOptions;
		std::vector<Option> pingOptions;

		// Create
		std::string createName;
		std::string createPassword;
		int createTables = 4;
		int createCapacity = 32;
		std::string createFt = "FT2";
		std::string createVisibility = "public";
		std::string createStatus;
		bool creating = false;
		std::vector<int> tableOptions;
		std::vector<int> capacityOptions;
		std::vector<Option> ftOptions;

		// Inside a lobby
		bool demo = false;
		bool isHost = false;
		std::string roomName;
		std::string host;
		std::string place;
		std::string ft;
		int members = 0;
		int capacity = 0;
		std::string summary;
		std::string queueSummary;
		std::string filter = "all";
		int watching = 0;
		std::vector<Table> tables;
		std::vector<QueuePair> queue;
		std::vector<MemberGroup> groups;
		std::vector<Filter> filters;
		std::vector<ChatLine> chat;
		std::string myStatus;
		std::string myStatusDetail;
		std::string chatDraft;
		std::vector<Option> quickPhrases;

		// Modals
		std::vector<Character> characters;
		bool pickerOpen = false;
		bool memberOpen = false;
		std::string memberId;
		std::string memberName;
		std::string memberFace;
		std::string memberCharacter;
		bool memberIsMe = false;
		bool memberBusy = false;
		std::string memberPlace;
		std::string memberPing;      // ping between you and them
		bool memberPingHigh = false;
		int memberGames = 0;         // sets played in this lobby tonight
		std::string memberRecord;    // shown small and muted on purpose
		bool memberCanModerate = false;
		bool memberMuted = false;
		bool challengeOpen = false;
		std::string challengeFromId;
		std::string challengeFromName;
		std::string challengeFromFace;
		std::string pendingChallenge;

		// Character and colour select.
		std::string pickerStep = "char";
		std::string pickerChar;
		std::string pickerCharName;
		std::string pickerFace;
		int pickerColour = 1;
		std::vector<ColourChip> colours;
		std::vector<CustomChip> customs;     // IM palettes of the picked character
		std::string myCustomLabel;
		std::string myColourLabel;

		// Lobby mode: "queue" (the host seats people from the queue) or "challenge".
		std::string createMode = "queue";
		std::string mode = "queue";
		bool inQueue = false;
		int queuePosition = 0;

		// "Match starting" screen shown to the two players of a table before the game takes over.
		bool startingOpen = false;
		int startingTable = 0;
		int startingCount = 0;
		Side startingA;
		Side startingB;

		// Score screen after each table game: rematch or back to the lobby.
		bool hudOpen = false;
		int watchStage = 0;      // TableMatch::WatchStage
		bool watchSetDone = false;
		std::string watchChoiceA;
		std::string watchChoiceB;
		bool watchChat = false;   // the chat panel over the watched match
		Side watchA;
		Side watchB;
		int hudWatchers = 0;
		int hudTable = 0;
		bool postOpen = false;
		Side postA;
		Side postB;
		int postScoreA = 0;
		int postScoreB = 0;
		int postFt = 2;
		int postGame = 1;
		int postSeconds = 0;
		std::string postMine;
		std::string postTheirs;
		bool postSetDone = false;

		// A message the player must acknowledge (disconnect from Network mode).
		bool noticeOpen = false;
		std::string noticeTitle;
		std::string noticeText;

		// Element to focus after the next layout (id), set by the hub.
		std::string focusRequest;

		// Settings: button glyph style ("xbox", "ps", "flat") and the labels it gives each button.
		bool settingsOpen = false;
		std::string glyphs = "xbox";
		std::string gA = "A";
		std::string gB = "B";
		std::string gX = "X";
		std::string gY = "Y";
		std::string gLB = "LB";
		std::string gRB = "RB";
		std::string gStart = "Start";
		std::string gBack = "Back";

		// On-screen keyboard (pad / hitbox typing), TV style.
		bool kbOpen = false;
		std::string kbTarget;
		std::string kbTitle;
		std::string kbText;
		bool kbShift = false;
		int kbMax = 0;
		std::vector<KeyRow> kbRows;

		std::string toast;

		// Turn: auto-ready countdown on your table, the rotation of the lobby, the pinned message.
		bool autoReady = true;
		int autoReadyIn = 0;
		std::string rotation = "queue";        // "queue" or "ws" (quem ganha fica)
		std::string createRotation = "queue";
		std::string pinned;
		int myGames = 0;

		// Session history (every finished set in the lobby tonight).
		bool historyOpen = false;
		std::vector<HistoryRow> history;

		// Tournament.
		bool tourOpen = false;
		std::string tourState;                 // "", "open" (sign-up), "live", "done"
		bool tourIn = false;
		int tourCount = 0;
		std::string tourChampion;
		std::vector<TourRound> tourRounds;

		// Reactions sent from the watch chat panel (LB/RB choose, X sends).
		int reaction = 0;
	};

	State& Get();

	// Marks bound variables as changed so RmlUi redraws them.
	void Dirty();

	// During a match the lobby pages are hidden: Dirty() then refreshes only what the match screens show
	// (spectator badge, post-game, watch screens, chat), and the whole model once the lobby shows again.
	// A full refresh of every page in the middle of a fight costs frames, and rollback.
	void SetLight(bool light);
}
