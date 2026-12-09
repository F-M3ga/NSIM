#pragma once

#include "Pure.h"

// Logging, threads and small game helpers shared by the game side of NSIM.
namespace NSIM
{
	enum class Level
	{
		Debug,   // only with log level 3 (every file lookup, timings)
		Detail,  // log level 2+ (every finding, every config file, MO2 steps)
		Info,    // log level 1+ (default)
		Warn,    // always
		Error    // always (and a notification when "errors" notifications are on)
	};

	void SetupLog();
	void Log(Level a_level, const std::string& a_text);
	bool LogOn(Level a_level);  // check first when building the text is expensive
	std::filesystem::path LogFile();
	void ClearRecentLog();
	std::string TimeNow();  // HH:MM:SS
	long long NowMs();

	struct LogEntry
	{
		std::string time;
		Level level{ Level::Info };
		std::string text;
	};
	std::vector<LogEntry> RecentLog();  // newest last, max 800

	// Runs on the game's main thread (next frame).
	void GameTask(std::function<void()> a_fn);
	// Runs on NSIM's own worker thread (file reading + analysis), one job after the other.
	void WorkerTask(std::function<void()> a_fn);
	bool WorkerBusy();

	// Top-left message in the game. Each kind has its own switch; the master switch is off by default.
	// Messages closer together than the cooldown are bundled ("... (+2 more)").
	enum class Note
	{
		Inspect,
		Scan,
		Report,
		Setup,
		Error
	};
	void Notify(Note a_kind, const std::string& a_text, bool a_hasProblems = true);

	bool IsDllLoaded(const wchar_t* a_name);
	// Any loaded DLL from Data\SKSE\Plugins whose lower-case file name matches (for renamed / alternative builds).
	bool SksePluginLoaded(const std::function<bool(const std::string&)>& a_match);

	// Opens Windows Explorer with the file selected (or the folder when the file does not exist). The game stays open.
	bool OpenInExplorer(const std::string& a_utf8Path);

	// <Documents>\My Games\Skyrim Special Edition\SKSE\NSIM (created on first use)
	std::filesystem::path OutputDir();
}

#define NSIM_TRY_BEGIN try {
#define NSIM_TRY_END(where)                                                                   \
	}                                                                                         \
	catch (const std::exception& e)                                                           \
	{                                                                                         \
		NSIM::Log(NSIM::Level::Error, std::string(where) + " failed: " + e.what());           \
	}                                                                                         \
	catch (...)                                                                               \
	{                                                                                         \
		NSIM::Log(NSIM::Level::Error, std::string(where) + " failed (unknown error)");        \
	}
