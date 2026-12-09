#include "Core.h"
#include "Settings.h"

#include <psapi.h>
#include <shellapi.h>

namespace NSIM
{
	namespace
	{
		std::mutex g_logLock;
		std::deque<LogEntry> g_log;
		std::filesystem::path g_logFile;
		thread_local bool t_inLog = false;  // no notification loops

		std::mutex g_noteLock;
		long long g_noteLast = 0;
		int g_noteHeld = 0;

		const char* LevelTag(Level a_level)
		{
			switch (a_level) {
			case Level::Debug: return "debug";
			case Level::Detail: return "detail";
			case Level::Warn: return "warning";
			case Level::Error: return "error";
			default: return "info";
			}
		}

		std::mutex g_workLock;
		std::condition_variable g_workCv;
		std::deque<std::function<void()>> g_work;
		std::atomic<bool> g_workerStarted{ false };
		std::atomic<int> g_busy{ 0 };

		void WorkerLoop()
		{
			for (;;) {
				std::function<void()> job;
				{
					std::unique_lock l(g_workLock);
					g_workCv.wait(l, [] { return !g_work.empty(); });
					job = std::move(g_work.front());
					g_work.pop_front();
					++g_busy;
				}
				try {
					job();
				} catch (const std::exception& e) {
					Log(Level::Error, std::string("worker job failed: ") + e.what());
				} catch (...) {
					Log(Level::Error, "worker job failed (unknown error)");
				}
				--g_busy;
			}
		}
	}

	void SetupLog()
	{
		auto dir = logger::log_directory();
		if (!dir) {
			return;
		}
		g_logFile = *dir / "NSIM.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(g_logFile.string(), true);
		auto log = std::make_shared<spdlog::logger>("NSIM", std::move(sink));
		log->set_level(spdlog::level::trace);  // NSIM decides itself what is written (log level setting)
		log->flush_on(spdlog::level::trace);
		log->set_pattern("[%H:%M:%S.%e] [%t] %v");
		spdlog::set_default_logger(std::move(log));
		// the game-independent code (files, archives, analysis) logs through here
		SetTraceSink([](int a_level, const std::string& a_text) {
			Log(a_level >= 3 ? Level::Debug : a_level == 2 ? Level::Detail : Level::Info, a_text);
		});
	}

	std::filesystem::path LogFile() { return g_logFile; }

	bool LogOn(Level a_level)
	{
		const int lvl = GetSettings().logLevel;
		switch (a_level) {
		case Level::Debug: return lvl >= 3;
		case Level::Detail: return lvl >= 2;
		case Level::Info: return lvl >= 1;
		default: return true;
		}
	}

	std::string TimeNow()
	{
		auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::tm tm{};
		localtime_s(&tm, &t);
		char buf[16]{};
		std::strftime(buf, sizeof(buf), "%H:%M:%S", &tm);
		return buf;
	}

	long long NowMs()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	void Log(Level a_level, const std::string& a_text)
	{
		if (!LogOn(a_level)) {
			return;
		}
		const std::string line = std::format("[{}] {}", LevelTag(a_level), a_text);
		switch (a_level) {
		case Level::Warn:
			logger::warn("{}", line);
			break;
		case Level::Error:
			logger::error("{}", line);
			break;
		default:
			logger::info("{}", line);
			break;
		}
		{
			std::lock_guard g(g_logLock);
			g_log.push_back({ TimeNow(), a_level, a_text });
			while (g_log.size() > 800) {
				g_log.pop_front();
			}
		}
		if (t_inLog) {
			return;
		}
		t_inLog = true;
		const auto st = GetSettings();
		if (st.logToConsole && a_level >= Level::Info) {
			GameTask([line]() {
				if (auto console = RE::ConsoleLog::GetSingleton()) {
					console->Print("NSIM %s", line.c_str());
				}
			});
		}
		if (a_level == Level::Error) {
			Notify(Note::Error, "error: " + a_text);
		}
		t_inLog = false;
	}

	void ClearRecentLog()
	{
		std::lock_guard g(g_logLock);
		g_log.clear();
	}

	std::vector<LogEntry> RecentLog()
	{
		std::lock_guard g(g_logLock);
		return { g_log.begin(), g_log.end() };
	}

	void GameTask(std::function<void()> a_fn)
	{
		if (auto task = SKSE::GetTaskInterface()) {
			task->AddTask([fn = std::move(a_fn)]() {
				NSIM_TRY_BEGIN
				fn();
				NSIM_TRY_END("game task")
			});
		}
	}

	void WorkerTask(std::function<void()> a_fn)
	{
		if (!g_workerStarted.exchange(true)) {
			std::thread(WorkerLoop).detach();
		}
		{
			std::lock_guard l(g_workLock);
			g_work.push_back(std::move(a_fn));
		}
		g_workCv.notify_one();
	}

	bool WorkerBusy()
	{
		std::lock_guard l(g_workLock);
		return g_busy.load() > 0 || !g_work.empty();
	}

	void Notify(Note a_kind, const std::string& a_text, bool a_hasProblems)
	{
		const auto st = GetSettings();
		bool on = st.notifications;
		switch (a_kind) {
		case Note::Inspect: on = on && st.notifyInspect && (a_hasProblems || !st.notifyProblemsOnly); break;
		case Note::Scan: on = on && st.notifyScan; break;
		case Note::Report: on = on && st.notifyReport; break;
		case Note::Setup: on = on && st.notifySetup; break;
		case Note::Error: on = on && st.notifyErrors; break;
		}
		if (!on) {
			return;
		}
		int held = 0;
		{
			std::lock_guard l(g_noteLock);
			const auto now = NowMs();
			if (st.notifyCooldownMs > 0 && now - g_noteLast < st.notifyCooldownMs) {
				++g_noteHeld;  // bundled into the next message that gets through
				return;
			}
			g_noteLast = now;
			held = std::exchange(g_noteHeld, 0);
		}
		auto text = "NSIM: " + a_text;
		if (text.size() > 100) {
			text = text.substr(0, 97) + "...";
		}
		if (held > 0) {
			text += std::format(" (+{} more)", held);
		}
		if (!t_inLog) {
			t_inLog = true;
			Log(Level::Detail, "notification: " + text);
			t_inLog = false;
		}
		GameTask([text]() { RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false); });
	}

	bool IsDllLoaded(const wchar_t* a_name)
	{
		return ::GetModuleHandleW(a_name) != nullptr;
	}

	bool SksePluginLoaded(const std::function<bool(const std::string&)>& a_match)
	{
		HMODULE mods[1024];
		DWORD needed = 0;
		if (!::K32EnumProcessModules(::GetCurrentProcess(), mods, sizeof(mods), &needed)) {
			return false;
		}
		const auto count = std::min<std::size_t>(needed / sizeof(HMODULE), std::size(mods));
		for (std::size_t i = 0; i < count; ++i) {
			wchar_t buf[1024]{};
			const auto n = ::GetModuleFileNameW(mods[i], buf, 1024);
			if (n == 0) {
				continue;
			}
			const std::filesystem::path p(std::wstring(buf, n));
			const auto full = Lower(Str(p));
			if (full.find("skse\\plugins\\") == std::string::npos && full.find("skse/plugins/") == std::string::npos) {
				continue;
			}
			if (a_match(Lower(Str(p.filename())))) {
				return true;
			}
		}
		return false;
	}

	bool OpenInExplorer(const std::string& a_utf8Path)
	{
		auto path = a_utf8Path;
		if (auto cut = path.find(" > "); cut != std::string::npos) {
			path.erase(cut);  // "archive.bsa > inner\\path": select the archive
		}
		std::error_code ec;
		auto p = std::filesystem::absolute(U8(path), ec);
		if (ec) {
			p = U8(path);
		}
		std::wstring args;
		if (std::filesystem::exists(p, ec)) {
			args = L"/select,\"" + p.wstring() + L"\"";
		} else {
			auto dir = p.parent_path();
			while (!dir.empty() && !std::filesystem::exists(dir, ec) && dir != dir.parent_path()) {
				dir = dir.parent_path();
			}
			if (dir.empty()) {
				return false;
			}
			args = L"\"" + dir.wstring() + L"\"";
		}
		const auto r = reinterpret_cast<std::intptr_t>(::ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL));
		return r > 32;
	}

	std::filesystem::path OutputDir()
	{
		std::filesystem::path dir;
		if (auto d = logger::log_directory()) {
			dir = *d / "NSIM";
		} else {
			dir = "Data/SKSE/Plugins/NSIM_Reports";
		}
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		return dir;
	}
}
