#include "GreatLobby/GreatLobby.h"

#include "Core/Boot/Compat.h"
#include "Core/Config/Features.h"
#include "Core/Input/KeyboardCapture.h"
#include "Core/info.h"
#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Game/Engine/SceneWatch.h"
#include "GreatLobby/GameInputGate.h"
#include "GreatLobby/LobbyHub.h"
#include "GreatLobby/LobbyModel.h"
#include "GreatLobby/LobbyView.h"
#include "GreatLobby/MatchStats.h"
#include "GreatLobby/TableMatch.h"
#include "GreatLobby/ProcessMute.h"
#include "GreatLobby/Notify.h"
#include "GreatLobby/RmlRenderD3D9.h"
#include "GreatLobby/RmlSystem.h"
#include "GreatLobby/SteamCallbackFilter.h"
#include "Network/ModChannel.h"
#include "Network/NetLink.h"

#include <RmlUi/Core.h>

#include <atomic>
#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

namespace {

constexpr float kReferenceHeight = 1080.0f;
constexpr UINT kOpenKey = VK_F9;
constexpr DWORD kRepeatDelayMs = 320;
constexpr DWORD kRepeatIntervalMs = 90;
constexpr DWORD kDeadSlotRetryMs = 1000;
constexpr DWORD kLeaveConfirmMs = 1600;
constexpr int kStickThreshold = 16000;
constexpr int kPadSlots = 4;

// XInput button bits.
constexpr unsigned short kDpadUp = 0x0001;
constexpr unsigned short kDpadDown = 0x0002;
constexpr unsigned short kDpadLeft = 0x0004;
constexpr unsigned short kDpadRight = 0x0008;
constexpr unsigned short kStart = 0x0010;
constexpr unsigned short kBack = 0x0020;
constexpr unsigned short kLB = 0x0100;
constexpr unsigned short kRB = 0x0200;
constexpr unsigned short kA = 0x1000;
constexpr unsigned short kB = 0x2000;
constexpr unsigned short kX = 0x4000;
constexpr unsigned short kY = 0x8000;

enum Button
{
	Button_Up,
	Button_Down,
	Button_Left,
	Button_Right,
	Button_A,
	Button_B,
	Button_X,
	Button_Y,
	Button_LB,
	Button_RB,
	Button_Start,
	Button_Back,
	Button_Count,
};

enum class Event
{
	MouseMove,
	MouseDown,
	MouseUp,
	Wheel,
	KeyDown,
	KeyUp,
	Text,
	Open,
};

struct QueuedEvent
{
	Event type;
	int x;
	int y;
	int value;
};

struct Font
{
	const char* file;
	const char* family;
	int weight;
};

const Font kFonts[] = {
	{ "BarlowCondensed-Medium.ttf", "Barlow Condensed", 500 },
	{ "BarlowCondensed-SemiBold.ttf", "Barlow Condensed", 600 },
	{ "BarlowCondensed-Bold.ttf", "Barlow Condensed", 700 },
	{ "BarlowCondensed-ExtraBold.ttf", "Barlow Condensed", 800 },
	{ "Barlow-Regular.ttf", "Barlow", 400 },
	{ "Barlow-Medium.ttf", "Barlow", 500 },
	{ "Barlow-SemiBold.ttf", "Barlow", 600 },
};

enum Page
{
	Page_Browser,
	Page_Create,
	Page_Lobby,
	Page_Picker,
	Page_Member,
	Page_Challenge,
	Page_Keyboard,
	Page_Notice,
	Page_Starting,
	Page_Settings,
	Page_PostGame,
	Page_Entry,
	Page_Returning,
	Page_Hud,
	Page_Watch,
	Page_WatchChat,
	Page_History,
	Page_Tournament,
	Page_Count,
};

const char* const kPageFiles[Page_Count] = {
	"browser.rml", "create.rml", "lobby.rml", "picker.rml", "member.rml", "challenge.rml", "keyboard.rml", "notice.rml", "starting.rml", "settings.rml", "postgame.rml", "entry.rml", "returning.rml", "hud.rml", "watch.rml", "watchchat.rml", "history.rml", "tournament.rml",
};

RmlRenderD3D9 g_render;
std::unique_ptr<RmlSystem> g_system;
Rml::Context* g_context = nullptr;
Rml::ElementDocument* g_pages[Page_Count] = {};

// The set ended and the game is hopping back to Network: a loading screen covers the hops until the lobby
// reopens (or, if something goes wrong, until the cap runs out and the game's own screen shows).
constexpr DWORD kReturningCapMs = 30000;
bool g_returning = false;

// The spectator badge drawn over the match (players and viewers of a lobby table).
bool g_hud = false;

// The IM module switch, read when the game hooks go in.
bool g_enabled = false;

// The spectator screen: between the set's games and while the watched match syncs to the live frame.
bool g_watchPage = false;
bool g_watchSyncing = false;
// Watching with the chat panel open and its on-screen keyboard up: the lobby UI takes the input.
bool g_watchTyping = false;
unsigned g_skipCounter = 0;
DWORD g_returningSince = 0;
std::vector<std::vector<uint8_t>> g_fontData;

bool g_initialised = false;
bool g_failed = false;
std::atomic<bool> g_open{ false };
std::atomic<bool> g_atMenu{ false };
// The Network menu has settled (its sub scene stopped changing): only then the lobby may open.
std::atomic<bool> g_menuReady{ false };
uint32_t g_subSeen = 0xFFFFFFFF;
DWORD g_subSince = 0;
constexpr DWORD kMenuSettleMs = 800;
std::atomic<bool> g_closeRequested{ false };
bool g_openedOnce = false;
int g_width = 0;
int g_height = 0;
HWND g_window = nullptr;

SRWLOCK g_queueLock = SRWLOCK_INIT;
std::vector<QueuedEvent> g_queue;

bool g_down[Button_Count] = {};
bool g_wasDown[Button_Count] = {};
DWORD g_downSince[Button_Count] = {};
DWORD g_repeatedAt[Button_Count] = {};
bool g_slotLive[kPadSlots] = {};
DWORD g_slotRetryAt[kPadSlots] = {};
DWORD g_leaveArmedAt = 0;
uint32_t g_openSub = 0;
bool g_suspended = false;
bool g_postHeld = false;

char g_status[200] = "not started";
uint32_t g_loggedSub = 0xFFFFFFFF;
uint32_t g_loggedTask = 0xFFFFFFFF;

std::string AssetFolder()
{
	// The screens ship inside the addon (UNI2-IM\Addons\GreatLobby\great-lobby); data stays in UNI2-IM\great-lobby.
	std::string folder = GetAddonDirectory() + "great-lobby/";

	for (char& c : folder)
	{
		if (c == '\\')
			c = '/';
	}

	return folder;
}

void Push(const QueuedEvent& event)
{
	AcquireSRWLockExclusive(&g_queueLock);
	g_queue.push_back(event);
	ReleaseSRWLockExclusive(&g_queueLock);
}

uint32_t ReadGame(uintptr_t rva)
{
	uint32_t value = 0;
	TryReadDword(reinterpret_cast<const void*>(RvaToAddress(rva)), value);
	return value;
}

void LogNetworkMenu()
{
	const uint32_t sub = ReadGame(GameOffsets::kNetworkSubScene);
	const uint32_t task = ReadGame(GameOffsets::kNetworkSubTask);

	if (sub == g_loggedSub && task == g_loggedTask)
		return;

	g_loggedSub = sub;
	g_loggedTask = task;
	LOG("GreatLobby: network menu sub scene %u, sub task %u", sub, task);
}

bool AtNetworkMenu()
{
	if (SceneWatch::Current() != GameOffsets::kSceneNetwork)
		return false;

	LogNetworkMenu();
	return NetLink::Lobby() == 0 && ReadGame(GameOffsets::kGgpoSession) == 0;
}

bool LoadFonts(const std::string& folder)
{
	bool any = false;
	g_fontData.reserve(sizeof(kFonts) / sizeof(kFonts[0]));

	for (const Font& font : kFonts)
	{
		std::ifstream file(folder + "fonts/" + font.file, std::ios::binary);

		if (!file)
		{
			LOG("GreatLobby: font %s is missing", font.file);
			continue;
		}

		g_fontData.emplace_back((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		const std::vector<uint8_t>& data = g_fontData.back();

		any |= Rml::LoadFontFace({ reinterpret_cast<const Rml::byte*>(data.data()), data.size() }, font.family,
			Rml::Style::FontStyle::Normal, static_cast<Rml::Style::FontWeight>(font.weight));
	}

	// Symbols Barlow lacks (crown, arrows) come from Windows' own symbol font.
	char windows[MAX_PATH] = {};

	if (GetWindowsDirectoryA(windows, MAX_PATH) != 0)
	{
		const std::string symbols = std::string(windows) + "/Fonts/seguisym.ttf";

		if (GetFileAttributesA(symbols.c_str()) != INVALID_FILE_ATTRIBUTES)
			Rml::LoadFontFace(symbols, true);
	}

	return any;
}

void ApplyDensity()
{
	if (g_context == nullptr)
		return;

	g_context->SetDimensions({ g_width, g_height });
	g_context->SetDensityIndependentPixelRatio(static_cast<float>(g_height) / kReferenceHeight);
}

bool Fail(const char* format, const std::string& detail)
{
	g_failed = true;
	sprintf_s(g_status, format, detail.c_str());
	LOG("GreatLobby: %s", g_status);
	return false;
}

bool Initialise(IDirect3DDevice9* device)
{
	if (g_initialised || g_failed)
		return g_initialised;

	const std::string folder = AssetFolder();
	g_system = std::make_unique<RmlSystem>();
	g_render.SetDevice(device);

	Rml::SetRenderInterface(&g_render);
	Rml::SetSystemInterface(g_system.get());

	if (!Rml::Initialise())
		return Fail("RmlUi could not start%s", "");

	if (!LoadFonts(folder))
		return Fail("no fonts under %sfonts", folder);

	g_context = Rml::CreateContext("great-lobby", { g_width, g_height });

	if (g_context == nullptr || !LobbyModel::Bind(g_context))
		return Fail("the lobby context could not be created%s", "");

	ApplyDensity();
	LobbyModel::SetCloseHandler([] { g_closeRequested = true; });
	LobbyHub::Initialize();

	for (int page = 0; page < Page_Count; ++page)
	{
		g_pages[page] = g_context->LoadDocument(folder + kPageFiles[page]);

		if (g_pages[page] == nullptr)
			return Fail("%s could not be loaded", folder + kPageFiles[page]);
	}

	g_initialised = true;
	strcpy_s(g_status, "ready");
	LOG("GreatLobby: RmlUi %s ready, assets in %s, running on %s", Rml::GetVersion().c_str(), folder.c_str(),
		Compat::IsWine() ? Compat::Describe() : "Windows");
	return true;
}

bool ReadTargetSize(IDirect3DDevice9* device, int& width, int& height)
{
	IDirect3DSurface9* target = nullptr;

	if (FAILED(device->GetRenderTarget(0, &target)) || target == nullptr)
		return false;

	D3DSURFACE_DESC desc = {};
	const HRESULT result = target->GetDesc(&desc);
	target->Release();

	if (FAILED(result))
		return false;

	width = static_cast<int>(desc.Width);
	height = static_cast<int>(desc.Height);
	return width > 0 && height > 0;
}

// ---------------------------------------------------------------- pages

bool PageWanted(int page)
{
	const LobbyView::State& s = LobbyView::Get();

	if (page == Page_PostGame)
		return s.postOpen;

	if (page == Page_Returning)
		return g_returning && !s.postOpen;

	if (page == Page_Hud)
		return g_hud;

	if (page == Page_Watch)
		return g_watchPage;

	if (page == Page_WatchChat)
		return TableMatch::IsWatching() && !g_open;

	if (page == Page_Keyboard && g_watchTyping)
		return true;

	if (g_returning)
		return false;

	if (s.postOpen)
		return false;

	if (page == Page_Entry)
		return !g_open && g_menuReady;

	if (!g_open)
		return false;

	switch (page)
	{
	case Page_Browser: return s.screen == "browser";
	case Page_Create: return s.screen == "create";
	case Page_Lobby: return s.screen == "lobby";
	case Page_Picker: return s.pickerOpen;
	case Page_Member: return s.memberOpen && s.screen == "lobby";
	case Page_Challenge: return s.challengeOpen && s.screen == "lobby";
	case Page_Keyboard: return s.kbOpen && !s.noticeOpen;
	case Page_Notice: return s.noticeOpen;
	case Page_Starting: return s.startingOpen && !s.noticeOpen;
	case Page_Settings: return s.settingsOpen && !s.startingOpen && !s.noticeOpen;
	case Page_History: return s.historyOpen && s.screen == "lobby" && !s.startingOpen && !s.noticeOpen;
	case Page_Tournament: return s.tourOpen && s.screen == "lobby" && !s.startingOpen && !s.noticeOpen && !s.kbOpen;
	default: return false;
	}
}

bool IsModal(int page)
{
	return page == Page_Picker || page == Page_Member || page == Page_Challenge || page == Page_Keyboard || page == Page_Notice || page == Page_Starting || page == Page_Settings || page == Page_PostGame || page == Page_History || page == Page_Tournament;
}

void ShowPages()
{
	// Hide first, so a modal closing hands focus back to the page under it.
	for (int page = 0; page < Page_Count; ++page)
	{
		Rml::ElementDocument* const document = g_pages[page];

		if (document != nullptr && !PageWanted(page) && document->IsVisible())
			document->Hide();
	}

	for (int page = 0; page < Page_Count; ++page)
	{
		Rml::ElementDocument* const document = g_pages[page];

		if (document == nullptr || !PageWanted(page) || document->IsVisible())
			continue;

		if (page == Page_Entry || page == Page_Returning || page == Page_Hud || page == Page_Watch || page == Page_WatchChat)
			document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
		else
			document->Show(IsModal(page) ? Rml::ModalFlag::Modal : Rml::ModalFlag::None, Rml::FocusFlag::Auto);
	}
}

Rml::ElementDocument* TopPage()
{
	const int order[] = { Page_PostGame, Page_Notice, Page_Starting, Page_Settings, Page_Keyboard, Page_History, Page_Tournament, Page_Challenge, Page_Member, Page_Picker, Page_Lobby, Page_Create, Page_Browser };

	for (int page : order)
	{
		if (g_pages[page] != nullptr && g_pages[page]->IsVisible())
			return g_pages[page];
	}

	return nullptr;
}

// ---------------------------------------------------------------- input

void ClickFocused()
{
	Rml::Element* const focus = g_context->GetFocusElement();

	if (focus == nullptr || focus == focus->GetOwnerDocument())
	{
		// Nothing focused yet: the first press lands on the page's first control.
		if (Rml::ElementDocument* const page = TopPage())
			g_context->ProcessKeyDown(Rml::Input::KI_TAB, 0);

		return;
	}

	focus->Click();
}

void Navigate(Rml::Input::KeyIdentifier key)
{
	Rml::Element* const focus = g_context->GetFocusElement();

	if (focus == nullptr || focus == focus->GetOwnerDocument())
	{
		g_context->ProcessKeyDown(Rml::Input::KI_TAB, 0);
		return;
	}

	g_context->ProcessKeyDown(key, 0);
	g_context->ProcessKeyUp(key, 0);

	if (Rml::Element* const now = g_context->GetFocusElement())
		now->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
}

void Back()
{
	LobbyView::State& s = LobbyView::Get();

	if (s.startingOpen)
		return;

	if (s.noticeOpen)
	{
		s.noticeOpen = false;
		GreatLobby::Close();
		return;
	}

	if (s.settingsOpen)
	{
		s.settingsOpen = false;
		LobbyView::Dirty();
		return;
	}

	if (s.historyOpen)
	{
		LobbyHub::ShowHistory(false);
		return;
	}

	if (s.tourOpen && !s.kbOpen)
	{
		LobbyHub::ShowTournament(false);
		return;
	}

	if (s.kbOpen)
	{
		LobbyHub::KeyboardCancel();
		return;
	}

	if (s.pickerOpen)
	{
		LobbyHub::PickerBack();
		return;
	}

	if (s.challengeOpen)
	{
		LobbyHub::Decline();
		return;
	}

	if (s.pickerOpen || s.memberOpen)
	{
		s.pickerOpen = false;
		s.memberOpen = false;
		LobbyView::Dirty();
		return;
	}

	if (s.screen == "create")
	{
		s.screen = "browser";
		LobbyView::Dirty();
		return;
	}

	if (s.screen == "lobby")
	{
		const DWORD now = GetTickCount();

		if (g_leaveArmedAt != 0 && now - g_leaveArmedAt <= kLeaveConfirmMs)
		{
			g_leaveArmedAt = 0;
			LobbyHub::LeaveLobby();
			return;
		}

		g_leaveArmedAt = now;
		LobbyHub::Toast(s.demo ? "Aperte B de novo para sair da demonstração" : "Aperte B de novo para sair do lobby");
		return;
	}

	GreatLobby::Close();
}

void CycleBrowserRegion(int delta)
{
	LobbyView::State& s = LobbyView::Get();
	const int count = static_cast<int>(s.regionOptions.size());
	int index = 0;

	for (int i = 0; i < count; ++i)
	{
		if (s.regionOptions[static_cast<size_t>(i)].key == s.regionFilter)
			index = i;
	}

	s.regionFilter = s.regionOptions[static_cast<size_t>((index + delta + count) % count)].key;
	LobbyHub::Refresh();
}

void ReadPadState(DWORD now)
{
	memcpy(g_wasDown, g_down, sizeof(g_down));
	memset(g_down, 0, sizeof(g_down));

	for (int slot = 0; slot < kPadSlots; ++slot)
	{
		if (!g_slotLive[slot] && now - g_slotRetryAt[slot] < kDeadSlotRetryMs)
			continue;

		GameInputGate::Pad pad = {};

		if (!GameInputGate::ReadPad(slot, pad))
		{
			g_slotLive[slot] = false;
			g_slotRetryAt[slot] = now;
			continue;
		}

		g_slotLive[slot] = true;
		g_down[Button_Up] |= (pad.buttons & kDpadUp) != 0 || pad.leftY > kStickThreshold;
		g_down[Button_Down] |= (pad.buttons & kDpadDown) != 0 || pad.leftY < -kStickThreshold;
		g_down[Button_Left] |= (pad.buttons & kDpadLeft) != 0 || pad.leftX < -kStickThreshold;
		g_down[Button_Right] |= (pad.buttons & kDpadRight) != 0 || pad.leftX > kStickThreshold;
		g_down[Button_A] |= (pad.buttons & kA) != 0;
		g_down[Button_B] |= (pad.buttons & kB) != 0;
		g_down[Button_X] |= (pad.buttons & kX) != 0;
		g_down[Button_Y] |= (pad.buttons & kY) != 0;
		g_down[Button_LB] |= (pad.buttons & kLB) != 0;
		g_down[Button_RB] |= (pad.buttons & kRB) != 0;
		g_down[Button_Start] |= (pad.buttons & kStart) != 0;
		g_down[Button_Back] |= (pad.buttons & kBack) != 0;
	}

	for (int button = 0; button < Button_Count; ++button)
	{
		if (g_down[button] && !g_wasDown[button])
			g_downSince[button] = now;
	}
}

bool Pressed(Button button)
{
	return g_down[button] && !g_wasDown[button];
}

bool Repeating(Button button, DWORD now)
{
	if (!g_down[button])
		return false;

	if (!g_wasDown[button])
	{
		g_repeatedAt[button] = now;
		return true;
	}

	if (now - g_downSince[button] < kRepeatDelayMs || now - g_repeatedAt[button] < kRepeatIntervalMs)
		return false;

	g_repeatedAt[button] = now;
	return true;
}

void ReadPad()
{
	const DWORD now = GetTickCount();
	ReadPadState(now);

	if (TableMatch::IsWatching() && !g_open && !g_watchTyping && g_down[Button_Down] && Pressed(Button_Start))
	{
		LobbyHub::LeaveWatch();
		return;
	}

	if (TableMatch::IsWatching() && !g_open && g_down[Button_Right] && Pressed(Button_Start))
	{
		LobbyHub::ToggleWatchChat();
		return;
	}

	if (TableMatch::IsWatching() && !g_open && !g_watchTyping && LobbyView::Get().watchChat && Pressed(Button_A))
	{
		LobbyHub::OpenKeyboard("chat");
		return;
	}

	if (TableMatch::IsWatching() && !g_open && !g_watchTyping && LobbyView::Get().watchChat)
	{
		if (Pressed(Button_LB))
			LobbyHub::CycleReaction(-1);
		else if (Pressed(Button_RB))
			LobbyHub::CycleReaction(1);
		else if (Pressed(Button_X))
			LobbyHub::SendReaction();
	}

	if (LobbyView::Get().postOpen)
	{
		if (Pressed(Button_A))
			LobbyHub::PostGameChoice(true);
		else if (Pressed(Button_B))
			LobbyHub::PostGameChoice(false);
		else if (Repeating(Button_Left, now) || Repeating(Button_Right, now))
			Navigate(g_down[Button_Left] ? Rml::Input::KI_LEFT : Rml::Input::KI_RIGHT);

		return;
	}

	if (g_watchPage && !g_watchTyping)
	{
		if (Pressed(Button_B))
			LobbyHub::LeaveWatch();

		return;
	}

	if (!g_open && !g_watchTyping)
	{
		if (g_menuReady && ((g_down[Button_Up] && Pressed(Button_Start)) || (g_down[Button_Back] && Pressed(Button_RB))))
			GreatLobby::Open();

		return;
	}

	if (Pressed(Button_B))
	{
		Back();
		return;
	}

	if (Repeating(Button_Up, now))
		Navigate(Rml::Input::KI_UP);

	if (Repeating(Button_Down, now))
		Navigate(Rml::Input::KI_DOWN);

	if (Repeating(Button_Left, now))
		Navigate(Rml::Input::KI_LEFT);

	if (Repeating(Button_Right, now))
		Navigate(Rml::Input::KI_RIGHT);

	if (Pressed(Button_A))
		ClickFocused();

	const LobbyView::State& s = LobbyView::Get();

	if (s.kbOpen)
	{
		if (Repeating(Button_X, now))
			LobbyHub::KeyboardBackspace();

		if (Pressed(Button_Y))
			LobbyHub::KeyboardType(" ");

		if (Pressed(Button_LB) || Pressed(Button_RB))
			LobbyHub::KeyboardShift();

		if (Pressed(Button_Start) || Pressed(Button_Back))
			LobbyHub::KeyboardConfirm();

		return;
	}

	if (Pressed(Button_Y) && !(s.pickerOpen || s.memberOpen || s.challengeOpen))
	{
		if (s.screen == "lobby")
			LobbyHub::OpenKeyboard("chat");
		else if (s.screen == "create")
			LobbyHub::OpenKeyboard("name");
	}

	if (s.screen == "create" && !s.settingsOpen && !s.noticeOpen && Pressed(Button_Start))
	{
		LobbyHub::CreateLobby();
		return;
	}
	const bool modal = s.pickerOpen || s.memberOpen || s.challengeOpen || s.noticeOpen || s.startingOpen || s.settingsOpen;

	if (s.pickerOpen && s.pickerStep == "colour")
	{
		if (Repeating(Button_LB, now))
			LobbyHub::CycleColour(-1);

		if (Repeating(Button_RB, now))
			LobbyHub::CycleColour(1);
	}

	if (!modal && s.screen == "lobby" && Pressed(Button_X))
		LobbyHub::ToggleQueue();

	if (!modal && !s.startingOpen && s.screen == "lobby" && Pressed(Button_Start))
		LobbyHub::ReadyMyTable();

	if (!modal && Pressed(Button_LB))
		s.screen == "browser" ? CycleBrowserRegion(-1) : LobbyModel::NextFilter(-1);

	if (!modal && Pressed(Button_RB))
		s.screen == "browser" ? CycleBrowserRegion(1) : LobbyModel::NextFilter(1);
}

void Drain()
{
	std::vector<QueuedEvent> events;

	AcquireSRWLockExclusive(&g_queueLock);
	events.swap(g_queue);
	ReleaseSRWLockExclusive(&g_queueLock);

	for (const QueuedEvent& event : events)
	{
		if (event.type == Event::Open)
		{
			if (g_menuReady)
				GreatLobby::Open();

			continue;
		}

		if ((!g_open && !LobbyView::Get().postOpen && !g_watchTyping) || g_context == nullptr)
			continue;

		if (LobbyView::Get().postOpen && event.type == Event::KeyDown &&
			(event.value == VK_RETURN || event.value == VK_ESCAPE))
		{
			LobbyHub::PostGameChoice(event.value == VK_RETURN);
			continue;
		}

		const int modifiers = RmlKeys::Modifiers();

		switch (event.type)
		{
		case Event::MouseMove:
			g_context->ProcessMouseMove(event.x, event.y, modifiers);
			break;
		case Event::MouseDown:
			g_context->ProcessMouseMove(event.x, event.y, modifiers);
			g_context->ProcessMouseButtonDown(event.value, modifiers);
			break;
		case Event::MouseUp:
			g_context->ProcessMouseMove(event.x, event.y, modifiers);
			g_context->ProcessMouseButtonUp(event.value, modifiers);
			break;
		case Event::Wheel:
			g_context->ProcessMouseWheel(static_cast<float>(-event.value) / WHEEL_DELTA, modifiers);
			break;
		case Event::KeyDown:
		{
			if (LobbyView::Get().kbOpen)
			{
				if (event.value == VK_BACK)
					LobbyHub::KeyboardBackspace();
				else if (event.value == VK_RETURN)
					LobbyHub::KeyboardConfirm();
				else if (event.value == VK_ESCAPE)
					LobbyHub::KeyboardCancel();
				else if (event.value == VK_UP || event.value == VK_DOWN || event.value == VK_LEFT || event.value == VK_RIGHT)
					Navigate(RmlKeys::FromVirtualKey(static_cast<WPARAM>(event.value)));

				break;
			}

			Rml::Element* const focus = g_context->GetFocusElement();
			const bool typing = focus != nullptr && focus->GetTagName() == "input";

			if (typing && (event.value == VK_RETURN || event.value == VK_ESCAPE))
			{
				// The bound draft only updates on the field's change event; make sure it has the latest text.
				if (event.value == VK_RETURN && focus->IsClassSet("chatinput"))
				{
					LobbyView::Get().chatDraft = focus->GetAttribute<Rml::String>("value", "");
					LobbyHub::SendDraft();
					focus->SetAttribute("value", "");
					break;
				}

				focus->Blur();
				break;
			}

			if (event.value == VK_ESCAPE)
			{
				Back();
				break;
			}

			if (!typing && (event.value == VK_BACK))
			{
				Back();
				break;
			}

			if (!typing && (event.value == VK_RETURN || event.value == VK_SPACE))
			{
				ClickFocused();
				break;
			}

			if (!typing && (event.value == VK_UP || event.value == VK_DOWN || event.value == VK_LEFT || event.value == VK_RIGHT))
			{
				Navigate(RmlKeys::FromVirtualKey(static_cast<WPARAM>(event.value)));
				break;
			}

			g_context->ProcessKeyDown(RmlKeys::FromVirtualKey(static_cast<WPARAM>(event.value)), modifiers);
			break;
		}
		case Event::KeyUp:
			g_context->ProcessKeyUp(RmlKeys::FromVirtualKey(static_cast<WPARAM>(event.value)), modifiers);
			break;
		case Event::Text:
			if (LobbyView::Get().kbOpen)
			{
				LobbyHub::KeyboardTypeCodepoint(static_cast<unsigned>(event.value));
				break;
			}

			if (event.value >= 32)
				g_context->ProcessTextInput(static_cast<Rml::Character>(event.value));
			break;
		default:
			break;
		}
	}
}

void HoldGameInput(bool hold)
{
	KeyboardCapture::SetModalScreen(hold);
	GameInputGate::SetClosed(hold);
}

POINT ToTarget(LPARAM lParam)
{
	POINT point = { static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
	RECT client = {};

	if (g_window != nullptr && GetClientRect(g_window, &client) && client.right > 0 && client.bottom > 0 && g_width > 0)
	{
		point.x = point.x * g_width / client.right;
		point.y = point.y * g_height / client.bottom;
	}

	return point;
}

bool IsMouseMessage(UINT message)
{
	return message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
}

}

void GreatLobby::InstallGameHooks()
{
	g_enabled = Features::IsLoaded(FeatureCatalog::Id_GreatLobby);

	if (!g_enabled)
	{
		LOG("GreatLobby: the module is off in [Modules], nothing of it runs");
		return;
	}

	SteamCallbackFilter::Install();
	MatchStats::Install();
	TableMatch::Install();
	GameInputGate::Install();
}

void GreatLobby::Open()
{
	if (!g_enabled || g_open.exchange(true))
		return;

	HoldGameInput(true);
	g_openSub = ReadGame(GameOffsets::kNetworkSubScene);
	LOG("GreatLobby: opened (network sub scene %u)", g_openSub);

	LobbyView::Get().screen = "browser";
	LobbyHub::Refresh();
	g_openedOnce = true;
}

void GreatLobby::OnDeviceLost()
{
	if (g_enabled)
		g_render.OnDeviceLost();
}

void GreatLobby::Suspend()
{
	if (!g_open.exchange(false))
		return;

	HoldGameInput(false);
	g_suspended = true;
	LOG("GreatLobby: suspended for a match, still in the lobby");
}

void GreatLobby::Close()
{
	if (!g_open.exchange(false))
		return;

	HoldGameInput(false);
	LobbyView::Get().noticeOpen = false;
	LobbyHub::Reset();
	LOG("GreatLobby: closed");
}

bool GreatLobby::SkipPresent()
{
	constexpr unsigned kShowOneIn = 15;

	if (!g_enabled || !g_watchSyncing)
	{
		g_skipCounter = 0;
		return false;
	}

	return ++g_skipCounter % kShowOneIn != 0;
}

bool GreatLobby::CanOpen()
{
	return g_enabled && g_menuReady && !g_open;
}

bool GreatLobby::IsOpen()
{
	return g_open;
}

DWORD g_lobbyTickedAt = 0;

// Great Lobby's own cost per frame during a match, in the log when it is high (to check it against rollback).
LARGE_INTEGER g_costStart = {};
double g_costTick = 0.0;
DWORD g_costLoggedAt = 0;

double MillisecondsSince(const LARGE_INTEGER& start)
{
	static LARGE_INTEGER frequency = {};

	if (frequency.QuadPart == 0)
		QueryPerformanceFrequency(&frequency);

	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);
	return static_cast<double>(now.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
}

void ReportCost(bool inMatch)
{
	constexpr double kSlowMs = 3.0;
	constexpr DWORD kEveryMs = 2000;
	const double total = MillisecondsSince(g_costStart);

	if (!inMatch || total < kSlowMs)
		return;

	const DWORD now = GetTickCount();

	if (g_costLoggedAt != 0 && now - g_costLoggedAt < kEveryMs)
		return;

	g_costLoggedAt = now;
	LOG("GreatLobby: slow frame during a match: %.2f ms (lobby logic %.2f ms, screens %.2f ms)", total, g_costTick,
		total - g_costTick);
}

void GreatLobby::Render(IDirect3DDevice9* device)
{
	if (!g_enabled)
		return;

	QueryPerformanceCounter(&g_costStart);
	g_costTick = 0.0;
	const bool inMatch = TableMatch::IsBusy() && !g_open;
	LobbyView::SetLight(inMatch);
	struct CostReport
	{
		bool inMatch;
		~CostReport()
		{
			MatchStats::OnFrame(MillisecondsSince(g_costStart));
			ReportCost(inMatch);
		}
	} costReport{ inMatch };

	ModChannel::Pump();
	TableMatch::Update();

	int finishedTable = 0;

	if (TableMatch::TakeFinished(finishedTable))
		LobbyHub::OnMatchFinished(finishedTable);

	if (device == nullptr || g_failed)
		return;

	g_atMenu = AtNetworkMenu();

	{
		const uint32_t sub = g_atMenu ? ReadGame(GameOffsets::kNetworkSubScene) : 0xFFFFFFFF;
		const DWORD now = GetTickCount();

		if (sub != g_subSeen)
		{
			g_subSeen = sub;
			g_subSince = now;
		}

		// 12 is the Network menu itself; 1/2/5/10 are the way in (login), others are the game's own screens.
		g_menuReady = g_atMenu && sub == 12 && now - g_subSince >= kMenuSettleMs;
	}

	if (g_closeRequested.exchange(false))
		Close();

	// Leaving the Network menu behind the lobby closes it, unless a table match (or a watched one) took the
	// game to battle: then it only hides and comes back afterwards.
	if (g_open && !g_atMenu)
	{
		if (TableMatch::IsBusy())
			Suspend();
		else
			Close();
	}

	// Back on the Network menu after a match: reopen straight on the lobby.
	if (g_suspended && g_menuReady && !g_open && (!TableMatch::IsBusy() || TableMatch::IsWatching()))
	{
		g_suspended = false;

		if (LobbyHub::InLobby())
		{
			g_open = true;
			HoldGameInput(true);
			g_openSub = ReadGame(GameOffsets::kNetworkSubScene);
			LobbyView::Get().screen = "lobby";
			LOG("GreatLobby: back on the Network menu, lobby reopened");
		}
	}

	const bool postgame = TableMatch::InPostGame();

	{
		const DWORD now = GetTickCount();
		const bool wanted = !g_open && !postgame && LobbyHub::InLobby() &&
			(TableMatch::IsReturning() || (g_suspended && !TableMatch::IsBusy()));

		if (wanted && !g_returning && (g_returningSince == 0 || now - g_returningSince < kReturningCapMs))
		{
			g_returning = true;

			if (g_returningSince == 0)
				g_returningSince = now;

			LOG("GreatLobby: back-to-lobby loading screen shown");
		}
		else if (g_returning && (!wanted || now - g_returningSince >= kReturningCapMs))
		{
			g_returning = false;
			LOG("GreatLobby: back-to-lobby loading screen hidden (%s)", wanted ? "took too long" : "lobby open");
		}

		if (!wanted)
			g_returningSince = 0;
	}

	// In battle the lobby screen is hidden, but its chat still carries the rematch choices.
	// In a fight the lobby behind it is ticked 10 times a second, not every frame.
	if (!g_open && !g_atMenu && g_initialised)
	{
		constexpr DWORD kFightTickMs = 100;
		const bool fighting = TableMatch::PlayingTable() != 0 &&
			ReadGame(GameOffsets::kSceneId) == GameOffsets::kSceneBattle;
		const DWORD now = GetTickCount();
		LARGE_INTEGER tickStart = {};
		QueryPerformanceCounter(&tickStart);

		if (!fighting || now - g_lobbyTickedAt >= kFightTickMs)
		{
			g_lobbyTickedAt = now;
			LobbyHub::Tick();
		}

		LobbyHub::UpdatePostGame();
		g_costTick = MillisecondsSince(tickStart);
	}

	if (postgame != g_postHeld)
	{
		g_postHeld = postgame;
		HoldGameInput(postgame || g_open || g_watchPage);
	}

	{
		LobbyView::State& view = LobbyView::Get();
		const int stage = static_cast<int>(TableMatch::CurrentWatchStage());

		if (view.watchStage != stage)
		{
			view.watchStage = stage;
			LobbyView::Dirty();
		}

		const bool watchPage = !g_open && (stage == TableMatch::Watch_Waiting || stage == TableMatch::Watch_Syncing ||
			(stage != TableMatch::Watch_None && view.watchSetDone));
		g_watchSyncing = stage == TableMatch::Watch_Syncing;

		const bool typing = stage != TableMatch::Watch_None && !g_open && view.watchChat && view.kbOpen;

		if (typing != g_watchTyping)
		{
			g_watchTyping = typing;
			HoldGameInput(typing || g_watchPage || g_open || postgame);
		}
		ProcessMute::Set(stage == TableMatch::Watch_Waiting || stage == TableMatch::Watch_Syncing);

		if (watchPage != g_watchPage)
		{
			g_watchPage = watchPage;
			HoldGameInput(watchPage || g_open || postgame);
		}

		const bool watcherLive = stage == TableMatch::Watch_Live;
		g_hud = view.hudOpen && !g_open && !postgame && !g_returning && !view.postOpen && !g_watchPage &&
			(stage == TableMatch::Watch_None || watcherLive) &&
			ReadGame(GameOffsets::kSceneId) == GameOffsets::kSceneBattle;
	}

	if (!g_open && !g_atMenu && !postgame && !g_returning && !g_hud && !g_watchPage && !TableMatch::IsWatching())
		return;

	// The Network menu moved on its own behind the lobby (the game's input is held, so this is the game
	// itself: a disconnect or a server message). Tell the player, and close on OK so they can answer it.
	if (g_open && g_initialised && !LobbyView::Get().noticeOpen)
	{
		const uint32_t sub = ReadGame(GameOffsets::kNetworkSubScene);

		// The normal way into the menu (1, 2, 5, 10, 12) is not a warning; anything else is the game talking.
		const bool entering = sub == 1 || sub == 2 || sub == 5 || sub == 10 || sub == 12;

		if (sub != g_openSub && entering)
		{
			g_openSub = sub;
		}
		else if (sub != g_openSub)
		{
			LOG("GreatLobby: network menu changed under the lobby (sub scene %u -> %u)", g_openSub, sub);
			g_openSub = sub;
			LobbyHub::ShowNotice("Conexão com o modo Network",
				"O jogo saiu do menu Network ou mostrou um aviso (provavelmente uma desconexão). "
				"Aperte OK para fechar o Great Lobby e ver a mensagem do jogo.");
		}
	}

	int width = 0;
	int height = 0;

	if (!ReadTargetSize(device, width, height))
		return;

	if (width != g_width || height != g_height)
	{
		g_width = width;
		g_height = height;
		ApplyDensity();
	}

	if (!Initialise(device))
		return;

	Drain();
	ReadPad();

	if (g_open || g_atMenu)
		LobbyHub::Tick();

	LobbyHub::UpdatePostGame();
	ShowPages();

	g_context->Update();

	LobbyView::State& view = LobbyView::Get();

	if (!view.focusRequest.empty())
	{
		Rml::ElementDocument* const top = TopPage();
		Rml::Element* const target = top != nullptr ? top->GetElementById(view.focusRequest) : nullptr;

		if (target != nullptr)
		{
			target->Focus();
			target->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
			view.focusRequest.clear();
		}
	}

	if (!g_render.Begin(device, g_width, g_height))
		return;

	g_context->Render();
	g_render.End();
}

bool GreatLobby::HandleWindowMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (!g_enabled)
		return false;

	g_window = window;
	Notify::SetWindow(window);

	if (TableMatch::IsWatching() && !g_open && !g_watchTyping)
	{
		if (message == WM_KEYDOWN && LobbyView::Get().watchChat && wParam == VK_RETURN)
		{
			LobbyHub::OpenKeyboard("chat");
			return true;
		}

		if (message == WM_KEYDOWN && (wParam == VK_ESCAPE || (g_watchPage && wParam == VK_BACK)))
		{
			LobbyHub::LeaveWatch();
			return true;
		}

		return false;
	}

	if (!g_open && !LobbyView::Get().postOpen && !g_watchTyping)
	{
		if (message == WM_KEYDOWN && wParam == kOpenKey && g_menuReady && (lParam & (1 << 30)) == 0)
		{
			Push({ Event::Open, 0, 0, 0 });
			return true;
		}

		return false;
	}

	// F1 still reaches the mod overlay above the lobby.
	if ((message == WM_KEYDOWN || message == WM_KEYUP) && wParam == VK_F1)
		return false;

	switch (message)
	{
	case WM_MOUSEMOVE:
	{
		const POINT point = ToTarget(lParam);
		Push({ Event::MouseMove, point.x, point.y, 0 });
		return true;
	}
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	{
		const POINT point = ToTarget(lParam);
		Push({ Event::MouseDown, point.x, point.y, message == WM_LBUTTONDOWN ? 0 : 1 });
		return true;
	}
	case WM_LBUTTONUP:
	case WM_RBUTTONUP:
	{
		const POINT point = ToTarget(lParam);
		Push({ Event::MouseUp, point.x, point.y, message == WM_LBUTTONUP ? 0 : 1 });
		return true;
	}
	case WM_MOUSEWHEEL:
		Push({ Event::Wheel, 0, 0, GET_WHEEL_DELTA_WPARAM(wParam) });
		return true;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (wParam == kOpenKey)
		{
			if ((lParam & (1 << 30)) == 0)
				g_closeRequested = true;

			return true;
		}

		Push({ Event::KeyDown, 0, 0, static_cast<int>(wParam) });
		return true;
	case WM_KEYUP:
	case WM_SYSKEYUP:
		Push({ Event::KeyUp, 0, 0, static_cast<int>(wParam) });
		return true;
	case WM_CHAR:
		Push({ Event::Text, 0, 0, static_cast<int>(wParam) });
		return true;
	default:
		return IsMouseMessage(message);
	}
}

const char* GreatLobby::StatusText()
{
	return g_status;
}
