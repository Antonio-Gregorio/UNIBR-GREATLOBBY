#pragma once

// Logging through IM's log (addon API). Same macros as IM.
enum class LogLevel
{
	Info,
	Warn,
	Error,
	Debug
};

void WriteLog(const char* format, ...);
void WriteLogAt(LogLevel level, const char* format, ...);

#define LOG(...) WriteLog(__VA_ARGS__)
#define LOG_DEBUG(...) WriteLogAt(LogLevel::Debug, __VA_ARGS__)
#define LOG_WARN(...) WriteLogAt(LogLevel::Warn, __VA_ARGS__)
#define LOG_ERROR(...) WriteLogAt(LogLevel::Error, __VA_ARGS__)
