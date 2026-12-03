#pragma once

// Mutes the game's own audio session (Windows' per-application volume, also present under Wine/Proton) while
// a watched match fast-forwards to the live frame, so the viewer never hears it sped up.
namespace ProcessMute
{
	void Set(bool mute);
}
