#pragma once

#include <RmlUi/Core/DataModelHandle.h>

namespace Rml
{
	class Context;
}

// Binds LobbyView::State to the "gl" data model every Great Lobby page uses, and routes the pages'
// clicks to LobbyHub.
namespace LobbyModel
{
	bool Bind(Rml::Context* context);

	using CloseFn = void (*)();
	void SetCloseHandler(CloseFn close);

	void NextFilter(int delta);

	Rml::DataModelHandle Handle();
}
