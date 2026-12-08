#pragma once

#include "Analyze.h"

// Runs an inspection: capture on the game thread, analysis on the worker thread, keeps the results for the menu.
namespace NSIM::Inspector
{
	enum class Target
	{
		Crosshair,
		Console,
		Player,
		Reference  // a_refId
	};

	void Inspect(Target a_target, std::uint32_t a_refId = 0);
	bool Busy();
	std::string Status();  // last thing that happened ("Inspecting Lydia ...", "No NPC under the crosshair")

	std::shared_ptr<const Result> Current();
	std::vector<std::shared_ptr<const Result>> History();  // newest first, max 12
	void Show(const std::shared_ptr<const Result>& a_result);

	// ---- nearby characters
	struct Row
	{
		std::uint32_t refId{ 0 };
		std::string name;
		float distance{ 0 };
		bool done{ false };
		int errors{ 0 };
		int warnings{ 0 };
		int notes{ 0 };
		std::string top;  // worst finding
		std::shared_ptr<const Result> result;
	};
	void ScanNearby();
	std::vector<Row> Nearby();
	bool Scanning();

	// Writes <My Games>\...\SKSE\NSIM\<name>_<id>.txt. Returns the path, or an error text starting with "!".
	std::string WriteReport(const Result& a_result, bool a_full = true);

	// Re-reads MO2 / archive setup and forgets cached file lookups.
	void RefreshFiles();

	// File lookup for the "Files" page (runs on the worker).
	void LookupFile(const std::string& a_path);
	std::string LookupResult();
}
