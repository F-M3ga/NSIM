#pragma once

#include "Analyze.h"

// Plain text version of a result (NSIM report file, clipboard, console). No game dependency.
namespace NSIM::Report
{
	// a_full = every line (advanced too); otherwise problems + the short tree.
	std::string Text(const Result& a_result, bool a_full);
	// Every file the character uses: "kind | path | source | disk path | overrides | used by" (tab separated when a_tabs)
	std::string Assets(const Result& a_result, bool a_tabs = false);
	// One line: "Lydia: 2 problems, 3 warnings, 1 note"
	std::string Summary(const Result& a_result);
	// Safe file name part: "Lydia_000A2C94"
	std::string FileStem(const Result& a_result);
}
