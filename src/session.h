// last-session.json for Arcadia (running, then exited / failed / crashed), the crash
// handler, and the freeze detector.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace scarab::session
{
// Starts a session in `dir`, keeping the previous run's files as *.prev; returns the
// log file to use there (empty if the folder can't be used).
std::filesystem::path start(const std::filesystem::path &dir);
void set_game(const std::filesystem::path &game);
// Ends the session as "failed" or "crashed" (first call wins). Safe in a crash handler.
void fail(const char *state, const std::string &detail);
void finish();
} // namespace scarab::session

namespace scarab::watchdog
{
// The emulation runs on the thread that also runs the window, so if anything there
// gets stuck the window stops responding and Windows offers to close it, which leaves
// no reason in the log. This thread watches `frames`; if it stops for 10 seconds while
// `idle` is false, it logs `describe`, saves a dump of every thread and marks the
// session. If frames resume, it says so and marks the session running again.
struct Probe
{
	std::function<unsigned()> frames;
	std::function<bool()> idle; // paused, menu open, minimised...
	std::function<std::string()> describe;
};
void start(Probe probe);
void stop();
} // namespace scarab::watchdog
