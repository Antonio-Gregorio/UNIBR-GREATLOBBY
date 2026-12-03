#pragma once

#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/SystemInterface.h>

#include <Windows.h>

class RmlSystem final : public Rml::SystemInterface
{
public:
	RmlSystem();

	double GetElapsedTime() override;
	bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;

private:
	LARGE_INTEGER m_frequency = {};
	LARGE_INTEGER m_start = {};
};

namespace RmlKeys
{
	Rml::Input::KeyIdentifier FromVirtualKey(WPARAM key);
	int Modifiers();
}
