#pragma once

// As an addon, Great Lobby runs whenever it is loaded: IM's add-on list turns it on and off.
namespace FeatureCatalog
{
	enum Id
	{
		Id_GreatLobby
	};
}

namespace Features
{
	inline bool IsLoaded(FeatureCatalog::Id) { return true; }
}
