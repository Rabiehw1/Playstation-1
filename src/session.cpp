// See session.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "session.h"
#include "log.h"
#include "version.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <exception>
#include <fstream>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <process.h>
#define scarab_getpid _getpid
#else
#include <unistd.h>
#define scarab_getpid getpid
#endif

namespace fs = std::filesystem;

namespace scarab::session
{
namespace
{
std::mutex g_lock;
fs::path g_dir;
std::string g_started, g_state, g_detail, g_game;
bool g_hung = false;

std::string now()
{
	const std::time_t t = std::time(nullptr);
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	char buf[32];
	std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
	return buf;
}

std::string utf8(const fs::path &p)
{
	const auto u = p.u8string();
	return std::string(u.begin(), u.end());
}

std::string quote(const std::string &v)
{
	std::string out = "\"";
	for (const unsigned char c : v)
	{
		if (c == '"' || c == '\\')
		{
			out += '\\';
			out += char(c);
		}
		else if (c < 0x20)
		{
			char b[8];
			std::snprintf(b, sizeof(b), "\\u%04x", c);
			out += b;
		}
		else
			out += char(c);
	}
	return out + "\"";
}

void write(const std::string &ended)
{
	if (g_dir.empty())
		return;
	const std::string body = "{\n  \"schema\": 1,\n  \"version\": " + quote(SCARAB_VERSION) +
	                         ",\n  \"commit\": " + quote(SCARAB_COMMIT) +
	                         ",\n  \"pid\": " + std::to_string(scarab_getpid()) +
	                         ",\n  \"started\": " + quote(g_started) +
	                         ",\n  \"ended\": " + (ended.empty() ? std::string("null") : quote(ended)) +
	                         ",\n  \"state\": " + quote(g_state) + ",\n  \"detail\": " + quote(g_detail) +
	                         ",\n  \"game\": " + quote(g_game) + ",\n  \"log\": \"scarab.log\"\n}\n";
	const fs::path tmp = g_dir / "last-session.json.new";
	{
		std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
		if (!f)
			return;
		f.write(body.data(), std::streamsize(body.size()));
	}
	std::error_code ec;
	fs::rename(tmp, g_dir / "last-session.json", ec);
}

void rotate(const char *name, const char *prev)
{
	std::error_code ec;
	if (!fs::exists(g_dir / name, ec))
		return;
	fs::remove(g_dir / prev, ec);
	fs::rename(g_dir / name, g_dir / prev, ec);
}

#ifdef _WIN32
LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter = nullptr;
LONG WINAPI crash_filter(EXCEPTION_POINTERS *info)
{
	char buf[128];
	std::snprintf(buf, sizeof(buf), "exception %08lx at %p", (unsigned long)info->ExceptionRecord->ExceptionCode,
	              info->ExceptionRecord->ExceptionAddress);
	// scarab-crash.dmp, with the crashing thread's context, for reading with the symbols.
	if (!g_dir.empty())
	{
		HANDLE h = CreateFileW((g_dir / "scarab-crash.dmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		                       FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h != INVALID_HANDLE_VALUE)
		{
			MINIDUMP_EXCEPTION_INFORMATION mei{GetCurrentThreadId(), info, FALSE};
			const auto type = MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory |
			                                MiniDumpWithUnloadedModules);
			if (MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), h, type, &mei, nullptr, nullptr))
				std::strncat(buf, "; scarab-crash.dmp written", sizeof(buf) - std::strlen(buf) - 1);
			CloseHandle(h);
		}
	}
	fail("crashed", buf);
	return g_previous_filter ? g_previous_filter(info) : EXCEPTION_CONTINUE_SEARCH;
}
#endif

std::terminate_handler g_previous_terminate = nullptr;
void on_terminate()
{
	fail("crashed", "unhandled C++ exception");
	if (g_previous_terminate)
		g_previous_terminate();
	std::abort();
}
} // namespace

fs::path hang_dump_path()
{
	return g_dir.empty() ? fs::path() : g_dir / "scarab-hang.dmp";
}

void hung(const std::string &detail)
{
	std::lock_guard lk(g_lock);
	if (g_dir.empty() || g_state != "running")
		return;
	g_hung = true;
	g_state = "crashed";
	g_detail = detail;
	write("");
}

void recovered()
{
	std::lock_guard lk(g_lock);
	if (g_dir.empty() || !g_hung)
		return;
	g_hung = false;
	g_state = "running";
	g_detail.clear();
	write("");
}

fs::path start(const fs::path &dir)
{
	std::error_code ec;
	fs::create_directories(dir, ec);
	if (!fs::is_directory(dir, ec))
		return {};
	g_dir = dir;
	rotate("scarab.log", "scarab.prev.log");
	rotate("last-session.json", "last-session.prev.json");
	g_started = now();
	g_state = "running";
	write("");
#ifdef _WIN32
	g_previous_filter = SetUnhandledExceptionFilter(crash_filter);
#endif
	g_previous_terminate = std::set_terminate(on_terminate);
	return dir / "scarab.log";
}

void set_game(const fs::path &game)
{
	std::lock_guard lk(g_lock);
	g_game = utf8(game);
	if (g_state == "running")
		write("");
}

void fail(const char *state, const std::string &detail)
{
	std::unique_lock lk(g_lock, std::try_to_lock);
	if (g_dir.empty() || g_state != "running")
		return;
	g_state = state;
	g_detail = detail;
	write(now());
}

void finish()
{
	std::lock_guard lk(g_lock);
	if (g_dir.empty() || (g_state != "running" && !g_hung))
		return;
	g_state = "exited";
	write(now());
}
} // namespace scarab::session

namespace scarab::session
{
fs::path hang_dump_path();
void hung(const std::string &detail);
void recovered();
} // namespace scarab::session

namespace scarab::watchdog
{
namespace
{
std::atomic<bool> g_stop{false};
std::thread g_thread;
constexpr auto kLimit = std::chrono::seconds(10);

bool write_dump(const fs::path &file)
{
#ifdef _WIN32
	HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	const auto type = MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory |
	                                MiniDumpWithUnloadedModules | MiniDumpWithProcessThreadData);
	const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), h, type, nullptr, nullptr, nullptr);
	CloseHandle(h);
	return ok != FALSE;
#else
	(void)file;
	return false;
#endif
}

void run(Probe probe)
{
	using clock = std::chrono::steady_clock;
	unsigned last_frames = 0;
	auto last_progress = clock::now();
	bool reported = false;
	while (!g_stop.load())
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(250));
		const unsigned frames = probe.frames();
		const auto now = clock::now();
		const bool moved = frames != last_frames;
		if (moved || frames == 0 || probe.idle())
		{
			if (reported && moved)
			{
				const auto secs = std::chrono::duration_cast<std::chrono::seconds>(now - last_progress).count();
				logf("Scarab is responding again after %lld s", static_cast<long long>(secs));
				session::recovered();
				reported = false;
			}
			last_frames = frames;
			last_progress = now;
			continue;
		}
		if (reported || now - last_progress < kLimit)
			continue;
		reported = true;
		logf("Scarab has stopped responding: no new frame for 10 s, after %u frames", frames);
		logf("  %s", probe.describe ? probe.describe().c_str() : "");
		const fs::path dump = session::hang_dump_path();
		const bool dumped = !dump.empty() && write_dump(dump);
		if (dumped)
		{
			const auto u = dump.u8string();
			logf("  saved a dump of every thread: %s", std::string(u.begin(), u.end()).c_str());
		}
		session::hung("stopped responding: no new frame for 10 s. scarab.log has the details" +
		              std::string(dumped ? ", and scarab-hang.dmp the threads." : "."));
	}
}
} // namespace

void start(Probe probe)
{
	if (!probe.frames || g_thread.joinable())
		return;
	if (!probe.idle)
		probe.idle = [] { return false; };
	g_stop.store(false);
	g_thread = std::thread(run, std::move(probe));
}

void stop()
{
	g_stop.store(true);
	if (g_thread.joinable())
		g_thread.join();
}
} // namespace scarab::watchdog
