#pragma once

// Standard headers for the game-independent parts of NSIM (file readers, origin lookup, analysis, report).
// These files never include RE/ or SKSE/ headers, so they compile and are unit tested outside the game.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NSIM
{
	using Bytes = std::vector<std::uint8_t>;

	// ---- logging from the game-independent code (the game side connects it to NSIM.log)
	// 1 = normal, 2 = detailed, 3 = debug (every file lookup). Nothing happens until a sink is set.
	void SetTraceSink(std::function<void(int, const std::string&)> a_sink);
	void SetTraceLevel(int a_level);
	bool Tracing(int a_level);  // check first, so debug text is only built when it will be written
	void Trace(int a_level, const std::string& a_text);

	// ---- small text helpers (shared by every module) ----
	std::string Lower(std::string a_text);
	std::string Trim(std::string a_text);
	std::string Join(const std::vector<std::string>& a_items, const char* a_sep = ", ");
	bool IStartsWith(std::string_view a_text, std::string_view a_prefix);
	bool IEndsWith(std::string_view a_text, std::string_view a_suffix);
	bool IContains(std::string_view a_text, std::string_view a_part);
	bool IEquals(std::string_view a_a, std::string_view a_b);
	// Game style relative path: lower case, backslashes, no leading "data\", no leading slash.
	std::string NormPath(std::string a_path);
	// Prepends a_root ("meshes" / "textures") when the path does not start with it already.
	std::string WithRoot(const std::string& a_path, const char* a_root);
	std::string FileNameOf(const std::string& a_path);  // part after the last \ or /
	std::vector<std::string> Split(const std::string& a_text, char a_sep);
	// UTF-8 safe path conversion (mod names and file names can contain any character).
	std::filesystem::path U8(const std::string& a_utf8);
	std::string Str(const std::filesystem::path& a_path);
	// a_base / relative game path ("meshes\x.nif" -> a_base/meshes/x.nif)
	std::filesystem::path Join(const std::filesystem::path& a_base, const std::string& a_rel);
}
