// Logging to stderr and scarab.log. A message repeated over and over is logged three
// times, then counted, with a count line every 10 seconds and when another arrives.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <cstdarg>
#include <filesystem>

namespace scarab
{
extern bool g_verbose;
void log_open(const std::filesystem::path &file);
void log_close();
void log_line(const char *prefix, const char *text);
void logf(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
// A message from a component ("core", ...), with repeats collapsed. level: 0 debug,
// 1 info, 2 warning, 3 error (libretro's levels).
void log_from(const char *who, int level, const char *text);
void log_flush_repeats();
} // namespace scarab
