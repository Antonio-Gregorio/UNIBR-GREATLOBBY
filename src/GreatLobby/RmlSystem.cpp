#include "GreatLobby/RmlSystem.h"

#include "Core/logger.h"

RmlSystem::RmlSystem()
{
	QueryPerformanceFrequency(&m_frequency);
	QueryPerformanceCounter(&m_start);
}

double RmlSystem::GetElapsedTime()
{
	LARGE_INTEGER now = {};
	QueryPerformanceCounter(&now);

	return static_cast<double>(now.QuadPart - m_start.QuadPart) / static_cast<double>(m_frequency.QuadPart);
}

bool RmlSystem::LogMessage(Rml::Log::Type type, const Rml::String& message)
{
	if (type <= Rml::Log::LT_WARNING)
		LOG("GreatLobby/RmlUi: %s", message.c_str());

	return true;
}

Rml::Input::KeyIdentifier RmlKeys::FromVirtualKey(WPARAM key)
{
	using namespace Rml::Input;

	switch (key)
	{
	case VK_UP: return KI_UP;
	case VK_DOWN: return KI_DOWN;
	case VK_LEFT: return KI_LEFT;
	case VK_RIGHT: return KI_RIGHT;
	case VK_RETURN: return KI_RETURN;
	case VK_SPACE: return KI_SPACE;
	case VK_ESCAPE: return KI_ESCAPE;
	case VK_BACK: return KI_BACK;
	case VK_TAB: return KI_TAB;
	case VK_DELETE: return KI_DELETE;
	case VK_HOME: return KI_HOME;
	case VK_END: return KI_END;
	case VK_PRIOR: return KI_PRIOR;
	case VK_NEXT: return KI_NEXT;
	default: break;
	}

	if (key >= 'A' && key <= 'Z')
		return static_cast<KeyIdentifier>(KI_A + (key - 'A'));

	if (key >= '0' && key <= '9')
		return static_cast<KeyIdentifier>(KI_0 + (key - '0'));

	return KI_UNKNOWN;
}

int RmlKeys::Modifiers()
{
	int state = 0;

	if (GetKeyState(VK_CONTROL) & 0x8000)
		state |= Rml::Input::KM_CTRL;

	if (GetKeyState(VK_SHIFT) & 0x8000)
		state |= Rml::Input::KM_SHIFT;

	if (GetKeyState(VK_MENU) & 0x8000)
		state |= Rml::Input::KM_ALT;

	return state;
}
