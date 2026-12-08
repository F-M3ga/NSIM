#include "Core.h"
#include "Inspector.h"
#include "Report.h"
#include "Settings.h"

// Console command "nsim" - works without SKSE Menu Framework too.
namespace NSIM::Commands
{
	namespace
	{
		// Rarely used vanilla debug commands. NSIM takes the first one still free (NBCPP / ICDM may use some).
		constexpr std::array kCandidates{ "DumpNiUpdates", "TestSeenData", "ShowRenderPasses", "ToggleHeapTracking", "TestLocalMap", "DumpTexturePalette" };

		void Print(const std::string& a_text)
		{
			auto console = RE::ConsoleLog::GetSingleton();
			if (!console) {
				return;
			}
			std::size_t start = 0;
			while (start <= a_text.size()) {
				const auto end = a_text.find('\n', start);
				const auto line = a_text.substr(start, end == std::string::npos ? std::string::npos : end - start);
				console->Print("%s", line.c_str());
				if (end == std::string::npos) {
					break;
				}
				start = end + 1;
			}
		}

		std::string Help()
		{
			return "NSIM - Npc Source Inspect Menu\n"
			       "  nsim          inspect the console selection (or the NPC under the crosshair)\n"
			       "  nsim me       inspect yourself\n"
			       "  nsim show     print the last result (problems)\n"
			       "  nsim report   write the last result (problems + every file with its folder) to SKSE\\NSIM\\<name>.txt\n"
			       "  nsim scan     check every character near you (see the menu page 'Nearby NPCs')\n"
			       "  nsim files    re-read MO2 / archive setup\n"
			       "  nsim log 0-3  log level: 0 errors, 1 normal, 2 detailed (every finding), 3 debug (every file lookup)\n"
			       "  nsim notify on|off   top-left messages";
		}

		std::string Show()
		{
			auto r = Inspector::Current();
			if (!r) {
				return "NSIM: nothing inspected yet. " + Inspector::Status();
			}
			std::string out = "NSIM: " + Report::Summary(*r);
			int n = 0;
			for (auto& f : r->all) {
				if (f.sev < Sev::Warn) {
					continue;
				}
				if (++n > 12) {
					out += "\n  ... more in the menu or with 'nsim report'";
					break;
				}
				out += std::format("\n  {} {} [{}] {}", f.sev == Sev::Error ? "!!" : "! ", f.rule, f.where, f.text);
			}
			return out;
		}

		std::string Run(const std::string& a_line)
		{
			std::istringstream in(a_line);
			std::string cmd;
			in >> cmd;
			cmd = Lower(cmd);
			if (cmd.empty() || cmd == "inspect") {
				Inspector::Inspect(RE::Console::GetSelectedRef() ? Inspector::Target::Console : Inspector::Target::Crosshair);
				return "NSIM: inspecting ... type 'nsim show' in a moment (or open the menu).";
			}
			if (cmd == "me" || cmd == "player") {
				Inspector::Inspect(Inspector::Target::Player);
				return "NSIM: inspecting you ... type 'nsim show' in a moment.";
			}
			if (cmd == "show") {
				return Show();
			}
			if (cmd == "report") {
				auto r = Inspector::Current();
				if (!r) {
					return "NSIM: nothing inspected yet.";
				}
				const auto p = Inspector::WriteReport(*r, true);
				return p.starts_with("!") ? "NSIM: " + p.substr(1) : "NSIM: report written to " + p;
			}
			if (cmd == "scan") {
				Inspector::ScanNearby();
				return "NSIM: scanning nearby characters - results on the menu page 'Nearby NPCs'.";
			}
			if (cmd == "log") {
				int level = -1;
				in >> level;
				auto st = GetSettings();
				if (level >= 0 && level <= 3) {
					st.logLevel = level;
					SetSettings(st);
				}
				return std::format("NSIM: log level {} ({}), file: {}", st.logLevel,
					st.logLevel == 0 ? "errors" : st.logLevel == 1 ? "normal" : st.logLevel == 2 ? "detailed" : "debug", Str(LogFile()));
			}
			if (cmd == "notify") {
				std::string v;
				in >> v;
				auto st = GetSettings();
				if (!v.empty()) {
					st.notifications = Lower(v) == "on" || v == "1";
					SetSettings(st);
				}
				return std::string("NSIM: notifications ") + (st.notifications ? "on" : "off");
			}
			if (cmd == "files") {
				Inspector::RefreshFiles();
				return "NSIM: re-reading MO2 and archive setup.";
			}
			return Help();
		}

		bool Execute(const RE::SCRIPT_PARAMETER*, RE::SCRIPT_FUNCTION::ScriptData*, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script* a_script, RE::ScriptLocals*, double&, std::uint32_t&)
		{
			try {
				std::string line = a_script ? std::string(a_script->GetCommand()) : std::string{};
				const auto sp = line.find_first_of(" \t");
				line = sp == std::string::npos ? std::string{} : Trim(line.substr(sp + 1));
				Log(Level::Detail, "console: nsim " + line);
				Print(Run(line));
			} catch (...) {
				Print("NSIM: command failed");
			}
			return true;
		}
	}

	void Install()
	{
		for (const char* name : kCandidates) {
			auto cmd = RE::SCRIPT_FUNCTION::LocateConsoleCommand(name);
			if (!cmd) {
				continue;
			}
			static RE::SCRIPT_PARAMETER params[] = {
				{ "Text", RE::SCRIPT_PARAM_TYPE::kChar, true },
				{ "Text", RE::SCRIPT_PARAM_TYPE::kChar, true },
			};
			cmd->functionName = "NSIM";
			cmd->shortName = "nsim";
			cmd->helpString = "Npc Source Inspect Menu - type 'nsim help'";
			cmd->referenceFunction = false;
			cmd->SetParameters(params);
			cmd->executeFunction = &Execute;
			cmd->conditionFunction = nullptr;
			Log(Level::Info, std::format("Console command 'nsim' installed (uses the free debug command slot {})", name));
			return;
		}
		Log(Level::Warn, "No free console command slot found - 'nsim' is not available (the menu still works)");
	}
}
