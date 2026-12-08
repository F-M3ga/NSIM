#include "Settings.h"
#include "Core.h"

namespace NSIM
{
	namespace
	{
		std::mutex g_lock;
		Settings g_settings;

		const std::filesystem::path kDir{ "Data/SKSE/Plugins" };

		bool ToBool(const std::string& v)
		{
			const auto l = Lower(Trim(v));
			return l == "1" || l == "true" || l == "yes" || l == "on";
		}

		int ToInt(const std::string& v, int a_default)
		{
			try {
				return std::stoi(Trim(v));
			} catch (...) {
				return a_default;
			}
		}

		void Apply(Settings& s, const std::string& a_section, const std::string& a_key, const std::string& a_value)
		{
			const auto k = a_section + "/" + a_key;
			if (k == "ui/showadvanced") {
				s.showAdvanced = ToBool(a_value);
			} else if (k == "ui/onlyproblems") {
				s.onlyProblems = ToBool(a_value);
			} else if (k == "ui/notifications" || k == "notifications/enabled") {
				s.notifications = ToBool(a_value);
			} else if (k == "notifications/inspect") {
				s.notifyInspect = ToBool(a_value);
			} else if (k == "notifications/problemsonly") {
				s.notifyProblemsOnly = ToBool(a_value);
			} else if (k == "notifications/scan") {
				s.notifyScan = ToBool(a_value);
			} else if (k == "notifications/report") {
				s.notifyReport = ToBool(a_value);
			} else if (k == "notifications/setup") {
				s.notifySetup = ToBool(a_value);
			} else if (k == "notifications/errors") {
				s.notifyErrors = ToBool(a_value);
			} else if (k == "notifications/cooldownms") {
				s.notifyCooldownMs = std::clamp(ToInt(a_value, 2000), 0, 60000);
			} else if (k == "log/level") {
				s.logLevel = std::clamp(ToInt(a_value, 1), 0, 3);
			} else if (k == "log/toconsole") {
				s.logToConsole = ToBool(a_value);
			} else if (k == "checks/readtextures") {
				s.readTextures = ToBool(a_value);
			} else if (k == "checks/comparedisk") {
				s.compareDisk = ToBool(a_value);
			} else if (k == "checks/comparelosers") {
				s.compareLosers = ToBool(a_value);
			} else if (k == "checks/autoreport") {
				s.autoReport = ToBool(a_value);
			} else if (k == "mo2/instance") {
				s.mo2Instance = Trim(a_value);
			} else if (k == "mo2/profile") {
				s.mo2Profile = Trim(a_value);
			} else if (k == "scan/radius") {
				s.scanRadius = std::clamp(ToInt(a_value, 2500), 200, 20000);
			} else if (k == "scan/max") {
				s.scanMax = std::clamp(ToInt(a_value, 15), 1, 60);
			}
		}

		void ReadIni(const std::filesystem::path& a_path, Settings& s)
		{
			std::ifstream f(a_path);
			if (!f) {
				return;
			}
			std::string line, section;
			while (std::getline(f, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#') {
					continue;
				}
				if (line.front() == '[' && line.back() == ']') {
					section = Lower(line.substr(1, line.size() - 2));
					continue;
				}
				const auto eq = line.find('=');
				if (eq == std::string::npos) {
					continue;
				}
				auto value = line.substr(eq + 1);
				if (auto c = value.find(';'); c != std::string::npos) {
					value.erase(c);
				}
				Apply(s, section, Lower(Trim(line.substr(0, eq))), value);
			}
		}
	}

	Settings GetSettings()
	{
		std::lock_guard l(g_lock);
		return g_settings;
	}

	void SetSettings(const Settings& a_settings, bool a_save)
	{
		{
			std::lock_guard l(g_lock);
			g_settings = a_settings;
		}
		SetTraceLevel(a_settings.logLevel);
		if (a_save) {
			std::string err;
			if (!SaveSettings(err)) {
				Log(Level::Warn, "Settings not saved: " + err);
			}
		}
	}

	void LoadSettings()
	{
		Settings s;
		ReadIni(kDir / "NSIM.ini", s);
		ReadIni(kDir / "NSIM_User.ini", s);
		SetTraceLevel(s.logLevel);
		std::lock_guard l(g_lock);
		g_settings = s;
	}

	bool SaveSettings(std::string& a_error)
	{
		const auto s = GetSettings();
		std::error_code ec;
		std::filesystem::create_directories(kDir, ec);
		std::ofstream f(kDir / "NSIM_User.ini", std::ios::trunc);
		if (!f) {
			a_error = "cannot write Data/SKSE/Plugins/NSIM_User.ini";
			return false;
		}
		auto b = [](bool v) { return v ? "1" : "0"; };
		f << "; NSIM - changes made in the menu. Delete this file to go back to NSIM.ini.\n";
		f << "[UI]\nShowAdvanced=" << b(s.showAdvanced) << "\nOnlyProblems=" << b(s.onlyProblems) << "\n\n";
		f << "[Notifications]\nEnabled=" << b(s.notifications) << "\nInspect=" << b(s.notifyInspect) << "\nProblemsOnly=" << b(s.notifyProblemsOnly)
		  << "\nScan=" << b(s.notifyScan) << "\nReport=" << b(s.notifyReport) << "\nSetup=" << b(s.notifySetup) << "\nErrors=" << b(s.notifyErrors)
		  << "\nCooldownMs=" << s.notifyCooldownMs << "\n\n";
		f << "[Log]\nLevel=" << s.logLevel << "\nToConsole=" << b(s.logToConsole) << "\n\n";
		f << "[Checks]\nReadTextures=" << b(s.readTextures) << "\nCompareDisk=" << b(s.compareDisk) << "\nCompareLosers=" << b(s.compareLosers)
		  << "\nAutoReport=" << b(s.autoReport) << "\n\n";
		f << "[MO2]\nInstance=" << s.mo2Instance << "\nProfile=" << s.mo2Profile << "\n\n";
		f << "[Scan]\nRadius=" << s.scanRadius << "\nMax=" << s.scanMax << "\n";
		return static_cast<bool>(f);
	}

	std::vector<std::pair<std::string, std::string>> LoadKnownPaths()
	{
		std::vector<std::pair<std::string, std::string>> out;
		std::ifstream f(kDir / "NSIM_KnownPaths.ini");
		std::string line;
		while (std::getline(f, line)) {
			line = Trim(line);
			if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') {
				continue;
			}
			const auto eq = line.find('=');
			if (eq == std::string::npos) {
				continue;
			}
			auto prefix = NormPath(line.substr(0, eq));
			auto mod = Trim(line.substr(eq + 1));
			if (!prefix.empty() && !mod.empty()) {
				out.emplace_back(prefix, mod);
			}
		}
		return out;
	}
}
