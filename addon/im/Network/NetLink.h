#pragma once

#include <cstdint>

// IM's view of the netplay session (addon API getNetStatus).
namespace NetLink
{
	enum Backend
	{
		Backend_None,
		Backend_Players,
		Backend_Spectator,
		Backend_Unknown
	};

	struct Endpoint
	{
		uint64_t id;
		uint32_t state;
		int pending;
		int ping;
	};

	struct Snapshot
	{
		uint32_t session;
		Backend backend;
		bool synchronizing;
		int players;
		int spectators;
		bool hasPeer;
		Endpoint peer;
		uint64_t lobby;
		bool netplayActive;
		int netplayFrame;
		int rollbacks;
	};

	// Refreshed at most once per frame.
	const Snapshot& Current();
	uint64_t Lobby();
}
