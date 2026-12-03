#pragma once

namespace FrameStepper
{
	// Asked after every normal game update: true runs one more update in the same tick.
	using CatchUpFn = bool (*)();
	void SetCatchUp(CatchUpFn fn);
}
