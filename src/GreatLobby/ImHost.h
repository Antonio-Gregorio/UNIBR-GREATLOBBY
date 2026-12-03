#pragma once

#include "AddonApi.h"

#include <string>

// Great Lobby runs as an IM addon: everything it needs from IM goes through the host table IM hands to
// UNI2_AddonInit (AddonApi.h, version 3 or newer). The IM-shaped headers in addon/im are implemented on top of it
// (ImHost.cpp), so the rest of the code keeps calling SpectateViewer::Watch, NetLink::Current and so on.
namespace ImHost
{
	constexpr uint32_t kNeededApi = 3;

	// Keeps the host table and hooks IM's game events. False when IM is too old for this addon.
	bool Attach(const Uni2AddonHost* host, const char* addonDir);
	void Detach();

	const Uni2AddonHost& Get();

	// UNI2-IM\Addons\<folder>\ with a trailing backslash.
}
