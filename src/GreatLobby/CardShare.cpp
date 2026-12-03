#include "GreatLobby/CardShare.h"

#include "Core/logger.h"
#include "Core/utils.h"
#include "Game/Engine/GameOffsets.h"
#include "Network/ModChannel.h"

#include <Windows.h>

#include <cstring>
#include <map>
#include <vector>

namespace {

constexpr uintptr_t kPlayerInfo = 0x1d5a550;
constexpr size_t kPlayerInfoStride = 0x41a0;
constexpr size_t kPlayerInfoCard = 0x28;
constexpr size_t kCardSize = GameOffsets::kPlayerCardBlockSize;
constexpr uint16_t kVersion = 2;
constexpr uint8_t kTypeCard = 1;
constexpr DWORD kTtlMs = 15000;

// A card is ~16 KB but mostly zeros (~1.5 KB of data): it travels as one message of
// [offset u16][length u16][bytes] runs. Several messages to the same player could lose a part under the
// channel's per-second budget, so one message it is.
#pragma pack(push, 1)
struct CardHeader
{
	ModChannel::Header header;
	uint8_t type;
	uint8_t reserved;
	uint16_t runs;
	uint32_t total;
};
#pragma pack(pop)

constexpr size_t kMaxPayload = ModChannel::kMaxBytes - sizeof(CardHeader);

SRWLOCK g_lock = SRWLOCK_INIT;
std::map<uint64_t, std::vector<uint8_t>> g_cards;
bool g_registered = false;

bool Encode(const std::vector<uint8_t>& card, std::vector<uint8_t>& out, uint16_t& runs)
{
	out.clear();
	runs = 0;
	size_t i = 0;

	while (i < card.size())
	{
		if (card[i] == 0)
		{
			++i;
			continue;
		}

		// A run ends at two zeros in a row, so single zeros inside data do not cost a new run.
		size_t end = i;

		while (end < card.size() && (card[end] != 0 || (end + 1 < card.size() && card[end + 1] != 0)))
			++end;

		const uint16_t offset = static_cast<uint16_t>(i);
		const uint16_t length = static_cast<uint16_t>(end - i);

		if (out.size() + 4 + length > kMaxPayload)
			return false;

		out.push_back(static_cast<uint8_t>(offset & 0xff));
		out.push_back(static_cast<uint8_t>(offset >> 8));
		out.push_back(static_cast<uint8_t>(length & 0xff));
		out.push_back(static_cast<uint8_t>(length >> 8));
		out.insert(out.end(), card.begin() + static_cast<ptrdiff_t>(i), card.begin() + static_cast<ptrdiff_t>(end));
		++runs;
		i = end;
	}

	return true;
}

bool Decode(const uint8_t* data, size_t size, uint16_t runs, std::vector<uint8_t>& card)
{
	card.assign(kCardSize, 0);
	size_t at = 0;

	for (uint16_t run = 0; run < runs; ++run)
	{
		if (at + 4 > size)
			return false;

		const size_t offset = data[at] | (data[at + 1] << 8);
		const size_t length = data[at + 2] | (data[at + 3] << 8);
		at += 4;

		if (at + length > size || offset + length > kCardSize)
			return false;

		memcpy(card.data() + offset, data + at, length);
		at += length;
	}

	return true;
}

void OnMessage(const uint8_t* data, int size, uint64_t from)
{
	if (size < static_cast<int>(sizeof(CardHeader)) || from == 0)
		return;

	CardHeader header = {};
	memcpy(&header, data, sizeof(header));

	if (header.header.version != kVersion || header.type != kTypeCard || header.total != kCardSize)
		return;

	std::vector<uint8_t> card;

	if (!Decode(data + sizeof(header), static_cast<size_t>(size) - sizeof(header), header.runs, card))
	{
		LOG("GreatLobby cards: the card of %llu did not decode", static_cast<unsigned long long>(from));
		return;
	}

	AcquireSRWLockExclusive(&g_lock);
	g_cards[from] = card;
	ReleaseSRWLockExclusive(&g_lock);

	LOG("GreatLobby cards: card of %llu arrived (%d runs)", static_cast<unsigned long long>(from), header.runs);
}

void* InfoCard(int side)
{
	return reinterpret_cast<void*>(RvaToAddress(kPlayerInfo) + static_cast<size_t>(side) * kPlayerInfoStride + kPlayerInfoCard);
}

}

void CardShare::Initialize()
{
	if (g_registered)
		return;

	g_registered = true;
	ModChannel::Register(ModChannel::kKindGreatLobby, &OnMessage);
}

void CardShare::SendTo(uint64_t player)
{
	if (player == 0)
		return;

	std::vector<uint8_t> card(kCardSize);

	if (!TryReadMemory(card.data(), reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kPlayerCardBlock)), kCardSize))
		return;

	std::vector<uint8_t> payload;
	uint16_t runs = 0;

	if (!Encode(card, payload, runs))
	{
		LOG("GreatLobby cards: the local card does not fit one message, not sent");
		return;
	}

	CardHeader header = {};
	header.header.magic = ModChannel::kMagic;
	header.header.version = kVersion;
	header.header.kind = ModChannel::kKindGreatLobby;
	header.type = kTypeCard;
	header.runs = runs;
	header.total = static_cast<uint32_t>(kCardSize);

	std::vector<uint8_t> message(sizeof(header) + payload.size());
	memcpy(message.data(), &header, sizeof(header));
	memcpy(message.data() + sizeof(header), payload.data(), payload.size());
	ModChannel::SendTo(player, message.data(), static_cast<int>(message.size()), kTtlMs, "great lobby card");

	LOG("GreatLobby cards: sent the local card to %llu (%d B, %d runs)", static_cast<unsigned long long>(player),
		static_cast<int>(message.size()), runs);
}

void CardShare::ApplyToMatch(int mySide, uint64_t opponent)
{
	if (mySide < 0 || mySide > 1)
		return;

	std::vector<uint8_t> mine(kCardSize);

	if (TryReadMemory(mine.data(), reinterpret_cast<const void*>(RvaToAddress(GameOffsets::kPlayerCardBlock)), kCardSize))
		TryWriteMemory(InfoCard(mySide), mine.data(), kCardSize);

	std::vector<uint8_t> theirs;
	AcquireSRWLockShared(&g_lock);
	const auto found = g_cards.find(opponent);

	if (found != g_cards.end())
		theirs = found->second;

	ReleaseSRWLockShared(&g_lock);

	if (!theirs.empty())
		TryWriteMemory(InfoCard(1 - mySide), theirs.data(), kCardSize);

	LOG("GreatLobby cards: match cards written (mine at side %d, opponent's %s)", mySide,
		theirs.empty() ? "MISSING" : "written");
}
