#pragma once

#include <cstdint>

namespace SpectateViewer
{
	enum State
	{
		State_Idle,
		State_Asking,
		State_Pending,
		State_Waiting,
		State_Entering,
		State_Watching,
		State_Refused,
		State_Kicked
	};

	bool Watch(uint64_t host);
	void Leave();
	// Leaves the host and, when a spectated match is running here, ends it and goes back to the main menu.
	void LeaveToMenu();
	State GetState();

	// Builds the netplay session when the game asks for one. Return true when it did.
	using SessionOverrideFn = bool (*)(void* holder);
	void SetSessionOverride(SessionOverrideFn fn);
}
