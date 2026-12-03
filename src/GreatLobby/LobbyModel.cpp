#include "GreatLobby/LobbyModel.h"

#include "GreatLobby/LobbyHub.h"
#include "GreatLobby/LobbyView.h"
#include "GreatLobby/TableMatch.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>

namespace {

using namespace LobbyView;

Rml::DataModelHandle g_handle;
LobbyModel::CloseFn g_close = nullptr;

Rml::String Arg(const Rml::VariantList& arguments, size_t index = 0)
{
	return index < arguments.size() ? arguments[index].Get<Rml::String>() : Rml::String();
}

int IntArg(const Rml::VariantList& arguments, size_t index = 0)
{
	return index < arguments.size() ? arguments[index].Get<int>() : 0;
}

template <typename Fn>
void Event(Rml::DataModelConstructor& constructor, const char* name, Fn fn)
{
	constructor.BindEventCallback(name, [fn](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
		fn(arguments);
		LobbyView::Dirty();
	});
}

}

namespace {

bool g_light = false;
bool g_fullPending = false;

// What the pages shown during a match read (hud, postgame, watch, watchchat, keyboard, starting, returning).
const char* const kMatchVariables[] = {
	"ft", "glyphs", "g_a", "g_b", "g_x", "g_y", "g_lb", "g_rb", "g_start",
	"hud_watchers", "hud_table",
	"post_a", "post_b", "post_ft", "post_game", "post_mine", "post_theirs", "post_score_a", "post_score_b",
	"post_seconds", "post_set_done",
	"starting_a", "starting_b", "starting_count", "starting_table",
	"watching", "watch_a", "watch_b", "watch_chat", "watch_choice_a", "watch_choice_b", "watch_set_done", "watch_stage",
	"chat", "quick_phrases", "reaction", "toast",
	"kb_open", "kb_rows", "kb_text", "kb_title", "kb_shift", "kb_max",
};

}

void LobbyView::Dirty()
{
	if (!g_handle)
		return;

	if (!g_light)
	{
		g_handle.DirtyAllVariables();
		return;
	}

	g_fullPending = true;

	for (const char* name : kMatchVariables)
		g_handle.DirtyVariable(name);
}

void LobbyView::SetLight(bool light)
{
	if (light == g_light)
		return;

	g_light = light;

	if (!light && g_fullPending && g_handle)
	{
		g_fullPending = false;
		g_handle.DirtyAllVariables();
	}
}

bool LobbyModel::Bind(Rml::Context* context)
{
	Rml::DataModelConstructor constructor = context->CreateDataModel("gl");

	if (!constructor)
		return false;

	if (auto side = constructor.RegisterStruct<Side>())
	{
		side.RegisterMember("id", &Side::id);
		side.RegisterMember("name", &Side::name);
		side.RegisterMember("character", &Side::character);
		side.RegisterMember("face", &Side::face);
		side.RegisterMember("score", &Side::score);
		side.RegisterMember("rounds", &Side::rounds);
	}

	if (auto table = constructor.RegisterStruct<Table>())
	{
		table.RegisterMember("number", &Table::number);
		table.RegisterMember("state", &Table::state);
		table.RegisterMember("state_label", &Table::stateLabel);
		table.RegisterMember("a", &Table::a);
		table.RegisterMember("b", &Table::b);
		table.RegisterMember("detail", &Table::detail);
		table.RegisterMember("tag", &Table::tag);
		table.RegisterMember("viewers", &Table::viewers);
		table.RegisterMember("ping", &Table::ping);
		table.RegisterMember("watching", &Table::watching);
		table.RegisterMember("streak", &Table::streak);
		table.RegisterMember("note", &Table::note);
		table.RegisterMember("mine", &Table::mine);
	}

	if (auto pair = constructor.RegisterStruct<QueuePair>())
	{
		pair.RegisterMember("position", &QueuePair::position);
		pair.RegisterMember("a", &QueuePair::a);
		pair.RegisterMember("b", &QueuePair::b);
		pair.RegisterMember("mine", &QueuePair::mine);
		pair.RegisterMember("next", &QueuePair::next);
	}

	if (auto member = constructor.RegisterStruct<Member>())
	{
		member.RegisterMember("id", &Member::id);
		member.RegisterMember("name", &Member::name);
		member.RegisterMember("character", &Member::character);
		member.RegisterMember("face", &Member::face);
		member.RegisterMember("status", &Member::status);
		member.RegisterMember("status_label", &Member::statusLabel);
		member.RegisterMember("ping", &Member::pingText);
		member.RegisterMember("me", &Member::me);
		member.RegisterMember("host", &Member::host);
	}

	constructor.RegisterArray<std::vector<Member>>();

	if (auto group = constructor.RegisterStruct<MemberGroup>())
	{
		group.RegisterMember("key", &MemberGroup::key);
		group.RegisterMember("title", &MemberGroup::title);
		group.RegisterMember("members", &MemberGroup::members);
	}

	if (auto filter = constructor.RegisterStruct<Filter>())
	{
		filter.RegisterMember("key", &Filter::key);
		filter.RegisterMember("label", &Filter::label);
		filter.RegisterMember("count", &Filter::count);
	}

	if (auto line = constructor.RegisterStruct<ChatLine>())
	{
		line.RegisterMember("kind", &ChatLine::kind);
		line.RegisterMember("author", &ChatLine::author);
		line.RegisterMember("colour", &ChatLine::colour);
		line.RegisterMember("text", &ChatLine::text);
	}

	if (auto row = constructor.RegisterStruct<LobbyRow>())
	{
		row.RegisterMember("id", &LobbyRow::id);
		row.RegisterMember("name", &LobbyRow::name);
		row.RegisterMember("host", &LobbyRow::host);
		row.RegisterMember("members", &LobbyRow::members);
		row.RegisterMember("capacity", &LobbyRow::capacity);
		row.RegisterMember("tables", &LobbyRow::tables);
		row.RegisterMember("ft", &LobbyRow::ft);
		row.RegisterMember("region", &LobbyRow::region);
		row.RegisterMember("place", &LobbyRow::place);
		row.RegisterMember("ping", &LobbyRow::pingText);
		row.RegisterMember("ping_class", &LobbyRow::pingClass);
		row.RegisterMember("demo", &LobbyRow::demo);
		row.RegisterMember("locked", &LobbyRow::locked);
		row.RegisterMember("full", &LobbyRow::full);
	}

	if (auto character = constructor.RegisterStruct<Character>())
	{
		character.RegisterMember("id", &Character::id);
		character.RegisterMember("name", &Character::name);
		character.RegisterMember("face", &Character::face);
		character.RegisterMember("dom_id", &Character::domId);
		character.RegisterMember("selected", &Character::selected);
	}

	if (auto option = constructor.RegisterStruct<Option>())
	{
		option.RegisterMember("key", &Option::key);
		option.RegisterMember("label", &Option::label);
	}

	if (auto chip = constructor.RegisterStruct<ColourChip>())
	{
		chip.RegisterMember("index", &ColourChip::index);
		chip.RegisterMember("label", &ColourChip::label);
		chip.RegisterMember("s1", &ColourChip::swatch1);
		chip.RegisterMember("s2", &ColourChip::swatch2);
		chip.RegisterMember("s3", &ColourChip::swatch3);
		chip.RegisterMember("dom_id", &ColourChip::domId);
		chip.RegisterMember("selected", &ColourChip::selected);
	}

	constructor.RegisterArray<std::vector<ColourChip>>();

	if (auto custom = constructor.RegisterStruct<CustomChip>())
	{
		custom.RegisterMember("file", &CustomChip::file);
		custom.RegisterMember("label", &CustomChip::label);
		custom.RegisterMember("dom_id", &CustomChip::domId);
		custom.RegisterMember("selected", &CustomChip::selected);
	}

	constructor.RegisterArray<std::vector<CustomChip>>();

	if (auto row = constructor.RegisterStruct<HistoryRow>())
	{
		row.RegisterMember("time", &HistoryRow::time);
		row.RegisterMember("table", &HistoryRow::table);
		row.RegisterMember("a", &HistoryRow::a);
		row.RegisterMember("b", &HistoryRow::b);
		row.RegisterMember("sa", &HistoryRow::scoreA);
		row.RegisterMember("sb", &HistoryRow::scoreB);
		row.RegisterMember("mine", &HistoryRow::mine);
		row.RegisterMember("note", &HistoryRow::note);
	}

	constructor.RegisterArray<std::vector<HistoryRow>>();

	if (auto match = constructor.RegisterStruct<TourMatch>())
	{
		match.RegisterMember("a", &TourMatch::a);
		match.RegisterMember("b", &TourMatch::b);
		match.RegisterMember("winner", &TourMatch::winner);
		match.RegisterMember("table", &TourMatch::table);
		match.RegisterMember("mine", &TourMatch::mine);
		match.RegisterMember("bye", &TourMatch::bye);
	}

	constructor.RegisterArray<std::vector<TourMatch>>();

	if (auto round = constructor.RegisterStruct<TourRound>())
	{
		round.RegisterMember("name", &TourRound::name);
		round.RegisterMember("matches", &TourRound::matches);
	}

	constructor.RegisterArray<std::vector<TourRound>>();

	if (auto key = constructor.RegisterStruct<KeyCap>())
	{
		key.RegisterMember("label", &KeyCap::label);
		key.RegisterMember("value", &KeyCap::value);
	}

	constructor.RegisterArray<std::vector<KeyCap>>();

	if (auto row = constructor.RegisterStruct<KeyRow>())
		row.RegisterMember("keys", &KeyRow::keys);

	constructor.RegisterArray<std::vector<KeyRow>>();
	constructor.RegisterArray<std::vector<Table>>();
	constructor.RegisterArray<std::vector<QueuePair>>();
	constructor.RegisterArray<std::vector<MemberGroup>>();
	constructor.RegisterArray<std::vector<Filter>>();
	constructor.RegisterArray<std::vector<ChatLine>>();
	constructor.RegisterArray<std::vector<LobbyRow>>();
	constructor.RegisterArray<std::vector<Character>>();
	constructor.RegisterArray<std::vector<Option>>();
	constructor.RegisterArray<std::vector<int>>();

	State& s = LobbyView::Get();

	constructor.Bind("screen", &s.screen);
	constructor.Bind("me", &s.me);
	constructor.Bind("my_place", &s.myPlace);

	constructor.Bind("lobbies", &s.lobbies);
	constructor.Bind("browser_status", &s.browserStatus);
	constructor.Bind("region_filter", &s.regionFilter);
	constructor.Bind("ping_filter", &s.pingFilter);
	constructor.Bind("free_only", &s.freeOnly);
	constructor.Bind("searching", &s.searching);
	constructor.Bind("region_options", &s.regionOptions);
	constructor.Bind("ping_options", &s.pingOptions);

	constructor.Bind("create_name", &s.createName);
	constructor.Bind("create_password", &s.createPassword);
	constructor.Bind("create_tables", &s.createTables);
	constructor.Bind("create_capacity", &s.createCapacity);
	constructor.Bind("create_ft", &s.createFt);
	constructor.Bind("create_visibility", &s.createVisibility);
	constructor.Bind("create_status", &s.createStatus);
	constructor.Bind("creating", &s.creating);
	constructor.Bind("table_options", &s.tableOptions);
	constructor.Bind("capacity_options", &s.capacityOptions);
	constructor.Bind("ft_options", &s.ftOptions);

	constructor.Bind("demo", &s.demo);
	constructor.Bind("is_host", &s.isHost);
	constructor.Bind("room_name", &s.roomName);
	constructor.Bind("host", &s.host);
	constructor.Bind("place", &s.place);
	constructor.Bind("ft", &s.ft);
	constructor.Bind("members", &s.members);
	constructor.Bind("capacity", &s.capacity);
	constructor.Bind("summary", &s.summary);
	constructor.Bind("queue_summary", &s.queueSummary);
	constructor.Bind("filter", &s.filter);
	constructor.Bind("watching", &s.watching);
	constructor.Bind("tables", &s.tables);
	constructor.Bind("queue", &s.queue);
	constructor.Bind("groups", &s.groups);
	constructor.Bind("filters", &s.filters);
	constructor.Bind("chat", &s.chat);
	constructor.Bind("my_status", &s.myStatus);
	constructor.Bind("my_status_detail", &s.myStatusDetail);
	constructor.Bind("chat_draft", &s.chatDraft);
	constructor.Bind("quick_phrases", &s.quickPhrases);

	constructor.Bind("characters", &s.characters);
	constructor.Bind("picker_open", &s.pickerOpen);
	constructor.Bind("member_open", &s.memberOpen);
	constructor.Bind("member_name", &s.memberName);
	constructor.Bind("member_face", &s.memberFace);
	constructor.Bind("member_character", &s.memberCharacter);
	constructor.Bind("member_busy", &s.memberBusy);
	constructor.Bind("challenge_open", &s.challengeOpen);
	constructor.Bind("challenge_name", &s.challengeFromName);
	constructor.Bind("challenge_face", &s.challengeFromFace);
	constructor.Bind("toast", &s.toast);
	constructor.Bind("picker_step", &s.pickerStep);
	constructor.Bind("picker_char_name", &s.pickerCharName);
	constructor.Bind("picker_face", &s.pickerFace);
	constructor.Bind("picker_colour", &s.pickerColour);
	constructor.Bind("colours", &s.colours);
	constructor.Bind("customs", &s.customs);
	constructor.Bind("my_custom", &s.myCustomLabel);
	constructor.Bind("my_colour", &s.myColourLabel);
	constructor.Bind("create_mode", &s.createMode);
	constructor.Bind("mode", &s.mode);
	constructor.Bind("in_queue", &s.inQueue);
	constructor.Bind("queue_position", &s.queuePosition);
	constructor.Bind("starting_open", &s.startingOpen);
	constructor.Bind("starting_table", &s.startingTable);
	constructor.Bind("starting_count", &s.startingCount);
	constructor.Bind("starting_a", &s.startingA);
	constructor.Bind("starting_b", &s.startingB);
	constructor.Bind("notice_open", &s.noticeOpen);
	constructor.Bind("notice_title", &s.noticeTitle);
	constructor.Bind("notice_text", &s.noticeText);

	Event(constructor, "pick_colour", [](const Rml::VariantList& a) { LobbyHub::PickColour(IntArg(a)); });
	Event(constructor, "pick_custom", [](const Rml::VariantList& a) { LobbyHub::PickCustom(a.empty() ? std::string() : a[0].Get<Rml::String>()); });
	Event(constructor, "picker_back", [](const Rml::VariantList&) { LobbyHub::PickerBack(); });
	Event(constructor, "set_mode", [](const Rml::VariantList& a) { LobbyView::Get().createMode = Arg(a); });
	Event(constructor, "ready", [](const Rml::VariantList& a) { LobbyHub::Ready(IntArg(a)); });
	Event(constructor, "stop_watch", [](const Rml::VariantList&) {
		TableMatch::StopWatching();
		LobbyView::Get().watching = 0;
		LobbyHub::Toast("Você parou de assistir.");
	});
	Event(constructor, "toggle_queue", [](const Rml::VariantList&) { LobbyHub::ToggleQueue(); });
	Event(constructor, "notice_ok", [](const Rml::VariantList&) {
		LobbyView::Get().noticeOpen = false;

		if (g_close != nullptr)
			g_close();
	});

	constructor.Bind("post_open", &s.postOpen);
	constructor.Bind("post_a", &s.postA);
	constructor.Bind("post_b", &s.postB);
	constructor.Bind("post_score_a", &s.postScoreA);
	constructor.Bind("post_score_b", &s.postScoreB);
	constructor.Bind("post_ft", &s.postFt);
	constructor.Bind("post_game", &s.postGame);
	constructor.Bind("hud_watchers", &s.hudWatchers);
	constructor.Bind("watch_stage", &s.watchStage);
	constructor.Bind("watch_set_done", &s.watchSetDone);
	constructor.Bind("watch_choice_a", &s.watchChoiceA);
	constructor.Bind("watch_choice_b", &s.watchChoiceB);
	constructor.Bind("watch_chat", &s.watchChat);
	constructor.Bind("member_place", &s.memberPlace);
	constructor.Bind("member_ping", &s.memberPing);
	constructor.Bind("member_ping_high", &s.memberPingHigh);
	constructor.Bind("member_games", &s.memberGames);
	constructor.Bind("member_record", &s.memberRecord);
	constructor.Bind("member_mod", &s.memberCanModerate);
	constructor.Bind("member_muted", &s.memberMuted);
	constructor.Bind("auto_ready", &s.autoReady);
	constructor.Bind("auto_ready_in", &s.autoReadyIn);
	constructor.Bind("rotation", &s.rotation);
	constructor.Bind("create_rotation", &s.createRotation);
	constructor.Bind("pinned", &s.pinned);
	constructor.Bind("my_games", &s.myGames);
	constructor.Bind("history_open", &s.historyOpen);
	constructor.Bind("history", &s.history);
	constructor.Bind("tour_open", &s.tourOpen);
	constructor.Bind("tour_state", &s.tourState);
	constructor.Bind("tour_in", &s.tourIn);
	constructor.Bind("tour_count", &s.tourCount);
	constructor.Bind("tour_champion", &s.tourChampion);
	constructor.Bind("tour_rounds", &s.tourRounds);
	constructor.Bind("reaction", &s.reaction);
	constructor.Bind("watch_a", &s.watchA);
	constructor.Bind("watch_b", &s.watchB);
	constructor.Bind("hud_table", &s.hudTable);
	constructor.Bind("post_seconds", &s.postSeconds);
	constructor.Bind("post_mine", &s.postMine);
	constructor.Bind("post_theirs", &s.postTheirs);
	constructor.Bind("post_set_done", &s.postSetDone);
	Event(constructor, "rematch", [](const Rml::VariantList& a) { LobbyHub::PostGameChoice(IntArg(a) != 0); });

	constructor.Bind("settings_open", &s.settingsOpen);
	constructor.Bind("glyphs", &s.glyphs);
	constructor.Bind("g_a", &s.gA);
	constructor.Bind("g_b", &s.gB);
	constructor.Bind("g_x", &s.gX);
	constructor.Bind("g_y", &s.gY);
	constructor.Bind("g_lb", &s.gLB);
	constructor.Bind("g_rb", &s.gRB);
	constructor.Bind("g_start", &s.gStart);
	constructor.Bind("g_back", &s.gBack);

	Event(constructor, "open_settings", [](const Rml::VariantList&) { LobbyView::Get().settingsOpen = true; });
	Event(constructor, "close_settings", [](const Rml::VariantList&) { LobbyView::Get().settingsOpen = false; });
	Event(constructor, "set_glyphs", [](const Rml::VariantList& a) { LobbyHub::SetGlyphs(Arg(a)); });

	constructor.Bind("kb_open", &s.kbOpen);
	constructor.Bind("kb_title", &s.kbTitle);
	constructor.Bind("kb_text", &s.kbText);
	constructor.Bind("kb_shift", &s.kbShift);
	constructor.Bind("kb_max", &s.kbMax);
	constructor.Bind("kb_rows", &s.kbRows);

	Event(constructor, "open_kb", [](const Rml::VariantList& a) { LobbyHub::OpenKeyboard(Arg(a)); });
	Event(constructor, "kb_key", [](const Rml::VariantList& a) { LobbyHub::KeyboardType(Arg(a)); });
	Event(constructor, "kb_space", [](const Rml::VariantList&) { LobbyHub::KeyboardType(" "); });
	Event(constructor, "kb_back", [](const Rml::VariantList&) { LobbyHub::KeyboardBackspace(); });
	Event(constructor, "kb_shift", [](const Rml::VariantList&) { LobbyHub::KeyboardShift(); });
	Event(constructor, "kb_ok", [](const Rml::VariantList&) { LobbyHub::KeyboardConfirm(); });
	Event(constructor, "kb_cancel", [](const Rml::VariantList&) { LobbyHub::KeyboardCancel(); });

	Event(constructor, "refresh", [](const Rml::VariantList&) { LobbyHub::Refresh(); });
	Event(constructor, "join", [](const Rml::VariantList& a) { LobbyHub::JoinLobby(Arg(a)); });
	Event(constructor, "set_region", [](const Rml::VariantList& a) {
		LobbyView::Get().regionFilter = Arg(a);
		LobbyHub::Refresh();
	});
	Event(constructor, "set_ping", [](const Rml::VariantList& a) {
		LobbyView::Get().pingFilter = Arg(a);
		LobbyHub::Refresh();
	});
	Event(constructor, "toggle_free", [](const Rml::VariantList&) {
		LobbyView::Get().freeOnly = !LobbyView::Get().freeOnly;
		LobbyHub::Refresh();
	});

	Event(constructor, "open_create", [](const Rml::VariantList&) {
		LobbyView::Get().screen = "create";
		LobbyView::Get().createStatus.clear();
	});
	Event(constructor, "set_tables", [](const Rml::VariantList& a) { LobbyView::Get().createTables = IntArg(a); });
	Event(constructor, "set_capacity", [](const Rml::VariantList& a) { LobbyView::Get().createCapacity = IntArg(a); });
	Event(constructor, "set_ft", [](const Rml::VariantList& a) { LobbyView::Get().createFt = Arg(a); });
	Event(constructor, "set_visibility", [](const Rml::VariantList& a) { LobbyView::Get().createVisibility = Arg(a); });
	Event(constructor, "create", [](const Rml::VariantList&) { LobbyHub::CreateLobby(); });
	Event(constructor, "to_browser", [](const Rml::VariantList&) { LobbyView::Get().screen = "browser"; });
	Event(constructor, "leave", [](const Rml::VariantList&) { LobbyHub::LeaveLobby(); });

	Event(constructor, "send_chat", [](const Rml::VariantList&) { LobbyHub::SendDraft(); });
	Event(constructor, "quick", [](const Rml::VariantList& a) { LobbyHub::SendChat(Arg(a)); });
	Event(constructor, "watch",[](const Rml::VariantList& a) { LobbyHub::Watch(IntArg(a)); });
	Event(constructor, "release", [](const Rml::VariantList& a) { LobbyHub::ReleaseTable(IntArg(a)); });
	Event(constructor, "set_filter", [](const Rml::VariantList& a) { LobbyView::Get().filter = Arg(a); });
	Event(constructor, "member", [](const Rml::VariantList& a) { LobbyHub::OpenMember(Arg(a)); });
	Event(constructor, "challenge", [](const Rml::VariantList&) { LobbyHub::Challenge(); });
	Event(constructor, "close_member", [](const Rml::VariantList&) { LobbyView::Get().memberOpen = false; });
	Event(constructor, "quick_match", [](const Rml::VariantList&) { LobbyHub::QuickMatch(); });
	Event(constructor, "invite", [](const Rml::VariantList&) { LobbyHub::Invite(); });
	Event(constructor, "open_history", [](const Rml::VariantList&) { LobbyHub::ShowHistory(true); });
	Event(constructor, "close_history", [](const Rml::VariantList&) { LobbyHub::ShowHistory(false); });
	Event(constructor, "open_tour", [](const Rml::VariantList&) { LobbyHub::ShowTournament(true); });
	Event(constructor, "close_tour", [](const Rml::VariantList&) { LobbyHub::ShowTournament(false); });
	Event(constructor, "tour_signup", [](const Rml::VariantList&) { LobbyHub::TournamentSignup(); });
	Event(constructor, "tour_join", [](const Rml::VariantList&) { LobbyHub::TournamentJoin(); });
	Event(constructor, "tour_start", [](const Rml::VariantList&) { LobbyHub::TournamentStart(); });
	Event(constructor, "tour_cancel", [](const Rml::VariantList&) { LobbyHub::TournamentCancel(); });
	Event(constructor, "kick", [](const Rml::VariantList&) { LobbyHub::KickMember(); });
	Event(constructor, "mute", [](const Rml::VariantList&) { LobbyHub::MuteMember(); });
	Event(constructor, "give_host", [](const Rml::VariantList&) { LobbyHub::GiveHost(); });
	Event(constructor, "toggle_auto_ready", [](const Rml::VariantList&) { LobbyHub::ToggleAutoReady(); });
	Event(constructor, "set_rotation", [](const Rml::VariantList& a) { LobbyView::Get().createRotation = Arg(a); LobbyView::Dirty(); });
	Event(constructor, "accept", [](const Rml::VariantList&) { LobbyHub::Accept(); });
	Event(constructor, "decline", [](const Rml::VariantList&) { LobbyHub::Decline(); });
	Event(constructor, "open_picker", [](const Rml::VariantList&) { LobbyHub::OpenPicker(); });
	Event(constructor, "pick", [](const Rml::VariantList& a) { LobbyHub::PickCharacter(Arg(a)); });
	Event(constructor, "close_picker", [](const Rml::VariantList&) { LobbyView::Get().pickerOpen = false; });
	Event(constructor, "close", [](const Rml::VariantList&) {
		if (g_close != nullptr)
			g_close();
	});

	g_handle = constructor.GetModelHandle();
	return true;
}

void LobbyModel::SetCloseHandler(CloseFn close)
{
	g_close = close;
}

void LobbyModel::NextFilter(int delta)
{
	State& s = LobbyView::Get();
	const int count = static_cast<int>(s.filters.size());

	if (count == 0)
		return;

	int index = 0;

	for (int i = 0; i < count; ++i)
	{
		if (s.filters[static_cast<size_t>(i)].key == s.filter)
			index = i;
	}

	s.filter = s.filters[static_cast<size_t>((index + delta + count) % count)].key;
	LobbyView::Dirty();
}

Rml::DataModelHandle LobbyModel::Handle()
{
	return g_handle;
}
