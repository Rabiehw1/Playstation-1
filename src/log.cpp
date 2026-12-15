// See log.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "log.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace scarab
{
bool g_verbose = false;

namespace
{
std::mutex g_lock;
FILE *g_file = nullptr;

struct Repeats
{
	std::string last, last_prefix;
	unsigned seen = 0, hidden = 0;
	std::chrono::steady_clock::time_point counted;
} g_repeats;

void write_locked(const char *prefix, const char *text)
{
	std::fprintf(stderr, "%s%s\n", prefix, text);
	if (g_file)
	{
		std::fprintf(g_file, "%s%s\n", prefix, text);
		std::fflush(g_file);
	}
}

void flush_locked()
{
	if (g_repeats.hidden)
	{
		char text[96];
		std::snprintf(text, sizeof(text), "(the message above repeated %u more times)", g_repeats.hidden);
		write_locked(g_repeats.last_prefix.c_str(), text);
		g_repeats.hidden = 0;
	}
	g_repeats.counted = std::chrono::steady_clock::now();
}
} // namespace

void log_open(const std::filesystem::path &file)
{
	std::lock_guard lk(g_lock);
	if (g_file)
		std::fclose(g_file);
#ifdef _WIN32
	g_file = _wfopen(file.c_str(), L"w");
#else
	g_file = std::fopen(file.c_str(), "w");
#endif
}

void log_close()
{
	std::lock_guard lk(g_lock);
	flush_locked();
	if (g_file)
		std::fclose(g_file);
	g_file = nullptr;
}

void log_line(const char *prefix, const char *text)
{
	std::lock_guard lk(g_lock);
	write_locked(prefix, text);
}

void logf(const char *fmt, ...)
{
	char buffer[2048];
	va_list args;
	va_start(args, fmt);
	std::vsnprintf(buffer, sizeof(buffer), fmt, args);
	va_end(args);
	log_line("", buffer);
}

void log_from(const char *who, int level, const char *text)
{
	if (level <= 0 && !g_verbose)
		return;
	std::string message = text ? text : "";
	while (!message.empty() && (message.back() == '\n' || message.back() == '\r'))
		message.pop_back();
	char prefix[48];
	const char *kind = level >= 3 ? "error: " : level == 2 ? "warning: " : "";
	std::snprintf(prefix, sizeof(prefix), "[%s] %s", who, kind);

	std::lock_guard lk(g_lock);
	const std::string full = std::string(prefix) + message;
	if (full == g_repeats.last)
	{
		if (++g_repeats.seen <= 3)
			write_locked(prefix, message.c_str());
		else
		{
			g_repeats.hidden++;
			if (std::chrono::steady_clock::now() - g_repeats.counted >= std::chrono::seconds(10))
				flush_locked();
		}
		return;
	}
	flush_locked();
	g_repeats.last = full;
	g_repeats.last_prefix = std::string("[") + who + "] ";
	g_repeats.seen = 1;
	write_locked(prefix, message.c_str());
}

void log_flush_repeats()
{
	std::lock_guard lk(g_lock);
	flush_locked();
}
} // namespace scarab
