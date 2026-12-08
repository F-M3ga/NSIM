#pragma once

#include "Pure.h"

// Mod Organizer 2: instance settings + the active profile's mod list. Read only, no game dependency.
// Finding WHICH instance the game runs from (usvfs, registry) is in Env.cpp.

namespace NSIM::Mo2
{
	struct Setup
	{
		bool found{ false };
		std::string error;     // why it was not found / not usable
		std::string how;       // how the instance was found ("portable next to usvfs", "registry", "NSIM.ini" ...)
		std::filesystem::path instanceDir;
		std::filesystem::path modsDir;
		std::filesystem::path overwriteDir;
		std::filesystem::path profileDir;
		std::string profile;
		std::vector<std::string> enabled;   // highest priority first (= top of modlist.txt)
		std::vector<std::string> disabled;  // in the profile but switched off, + mod folders not in this profile
		std::string gamePath;               // from ModOrganizer.ini (to pick the right global instance)
	};

	// "section/key" (lower case) -> value. Handles @ByteArray(...), quotes and doubled backslashes.
	std::map<std::string, std::string> ParseIni(const std::string& a_text);

	// modlist.txt: "+Mod" enabled, "-Mod" disabled, "*Mod" unmanaged (DLC, game files - skipped), "#" comment.
	void ParseModlist(const std::string& a_text, std::vector<std::string>& a_enabled, std::vector<std::string>& a_disabled);

	// Reads <instance>/ModOrganizer.ini and the profile's modlist.txt. a_profile empty = the selected profile.
	Setup Load(const std::filesystem::path& a_instanceDir, const std::string& a_profile = {});

	// Reads only the game path of an instance (cheap; used to choose between global instances).
	std::string GamePathOf(const std::filesystem::path& a_instanceDir);
}
