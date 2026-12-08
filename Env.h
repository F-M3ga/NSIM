#pragma once

#include "Files.h"

namespace SKEE
{
	class IBodyMorphInterface;
}

// The game side of the file setup: which archives the game loads, where MO2 is, RaceMenu's morph interface.
namespace NSIM::Env
{
	// kPostPostLoad: asks RaceMenu for its body morph interface (optional).
	void OnPostPostLoad();
	SKEE::IBodyMorphInterface* Skee();

	// Game thread (kDataLoaded): reads the archive lists, then sets up Files on the worker thread.
	void Setup();
	// Same again (after changing the MO2 settings).
	void Reload();

	// MO2 instance finding, without the game (Windows API). a_why gets how it was found / why not.
	std::filesystem::path FindMo2Instance(const std::string& a_override, std::string& a_why);

	std::string Describe();  // for the Info page / log
}
