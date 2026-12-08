#pragma once

#include "Pure.h"

// NSIM.ini (shipped defaults) + NSIM_User.ini (what the menu changes). Both in Data\SKSE\Plugins.
namespace NSIM
{
	struct Settings
	{
		// [UI]
		bool showAdvanced{ false };  // full paths, record chains, file formats, advanced pages
		bool onlyProblems{ false };  // tree shows only parts with a warning / problem
		// [Notifications] (top-left messages in the game)
		bool notifications{ false };     // master switch
		bool notifyInspect{ true };      // an inspect is done (summary)
		bool notifyProblemsOnly{ false };//   ... only when problems / warnings were found
		bool notifyScan{ true };         // nearby scan done
		bool notifyReport{ true };       // report file written
		bool notifySetup{ false };       // MO2 / archives read at game start
		bool notifyErrors{ true };       // NSIM itself failed somewhere
		int notifyCooldownMs{ 2000 };    // at most one message per this time; the rest is bundled ("+2 more")
		// [Log]
		int logLevel{ 1 };               // 0 errors and warnings, 1 normal, 2 detailed (every finding), 3 debug (every file lookup)
		bool logToConsole{ false };      // also print normal log lines in the game console
		// [Checks]
		bool readTextures{ true };   // DDS headers (size, mipmaps, format)
		bool compareDisk{ true };    // read nif files (bones, SMP, _0/_1, loaded vs file)
		bool compareLosers{ true };  // read losing skeletons (version check)
		bool autoReport{ false };    // write a report file after every inspect
		// [MO2]
		std::string mo2Instance;     // empty = find it automatically
		std::string mo2Profile;      // empty = the selected profile
		// [Scan]
		int scanRadius{ 2500 };      // game units for "nearby NPCs"
		int scanMax{ 15 };
	};

	Settings GetSettings();
	void SetSettings(const Settings& a_settings, bool a_save = true);
	void LoadSettings();
	bool SaveSettings(std::string& a_error);

	// NSIM_KnownPaths.ini: "textures\\some\\folder = Mod name"
	std::vector<std::pair<std::string, std::string>> LoadKnownPaths();
}
