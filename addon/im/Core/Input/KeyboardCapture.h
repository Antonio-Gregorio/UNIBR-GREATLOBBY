#pragma once

namespace KeyboardCapture
{
	// A full-screen screen owns the keyboard until it closes: IM's hotkeys stay off.
	void SetModalScreen(bool active);
}
