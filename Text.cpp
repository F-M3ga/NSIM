#include "Pure.h"

#include <atomic>

namespace NSIM
{
	namespace
	{
		std::mutex g_traceLock;
		std::function<void(int, const std::string&)> g_traceSink;
		std::atomic<int> g_traceLevel{ 1 };
	}

	void SetTraceSink(std::function<void(int, const std::string&)> a_sink)
	{
		std::lock_guard l(g_traceLock);
		g_traceSink = std::move(a_sink);
	}

	void SetTraceLevel(int a_level) { g_traceLevel = a_level; }

	bool Tracing(int a_level) { return a_level <= g_traceLevel.load(); }

	void Trace(int a_level, const std::string& a_text)
	{
		if (!Tracing(a_level)) {
			return;
		}
		std::function<void(int, const std::string&)> sink;
		{
			std::lock_guard l(g_traceLock);
			sink = g_traceSink;
		}
		if (sink) {
			sink(a_level, a_text);
		}
	}

	std::string Lower(std::string a_text)
	{
		for (auto& c : a_text) {
			c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}
		return a_text;
	}

	std::string Trim(std::string a_text)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string::npos) {
			return {};
		}
		const auto last = a_text.find_last_not_of(" \t\r\n");
		return a_text.substr(first, last - first + 1);
	}

	std::string Join(const std::vector<std::string>& a_items, const char* a_sep)
	{
		std::string out;
		for (std::size_t i = 0; i < a_items.size(); ++i) {
			if (i) {
				out += a_sep;
			}
			out += a_items[i];
		}
		return out;
	}

	namespace
	{
		char Lc(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
	}

	bool IStartsWith(std::string_view a_text, std::string_view a_prefix)
	{
		if (a_prefix.size() > a_text.size()) {
			return false;
		}
		for (std::size_t i = 0; i < a_prefix.size(); ++i) {
			if (Lc(a_text[i]) != Lc(a_prefix[i])) {
				return false;
			}
		}
		return true;
	}

	bool IEndsWith(std::string_view a_text, std::string_view a_suffix)
	{
		if (a_suffix.size() > a_text.size()) {
			return false;
		}
		return IEquals(a_text.substr(a_text.size() - a_suffix.size()), a_suffix);
	}

	bool IEquals(std::string_view a_a, std::string_view a_b)
	{
		if (a_a.size() != a_b.size()) {
			return false;
		}
		for (std::size_t i = 0; i < a_a.size(); ++i) {
			if (Lc(a_a[i]) != Lc(a_b[i])) {
				return false;
			}
		}
		return true;
	}

	bool IContains(std::string_view a_text, std::string_view a_part)
	{
		if (a_part.empty()) {
			return true;
		}
		if (a_part.size() > a_text.size()) {
			return false;
		}
		for (std::size_t i = 0; i + a_part.size() <= a_text.size(); ++i) {
			if (IEquals(a_text.substr(i, a_part.size()), a_part)) {
				return true;
			}
		}
		return false;
	}

	std::string NormPath(std::string a_path)
	{
		a_path = Lower(Trim(std::move(a_path)));
		for (auto& c : a_path) {
			if (c == '/') {
				c = '\\';
			}
		}
		// collapse double backslashes
		std::string out;
		out.reserve(a_path.size());
		for (char c : a_path) {
			if (c == '\\' && !out.empty() && out.back() == '\\') {
				continue;
			}
			out += c;
		}
		while (!out.empty() && out.front() == '\\') {
			out.erase(out.begin());
		}
		if (out.starts_with("data\\")) {
			out.erase(0, 5);
		}
		return out;
	}

	std::string WithRoot(const std::string& a_path, const char* a_root)
	{
		auto p = NormPath(a_path);
		if (p.empty()) {
			return p;
		}
		const std::string root = std::string(a_root) + "\\";
		if (p.starts_with(root)) {
			return p;
		}
		// absolute path left in a nif / record ("c:\\...\\data\\textures\\x.dds"): the game reads it below Data
		if (p.find(':') != std::string::npos) {
			if (const auto d = p.rfind("\\data\\"); d != std::string::npos) {
				return WithRoot(p.substr(d + 6), a_root);
			}
			if (const auto r = p.find("\\" + root); r != std::string::npos) {
				return p.substr(r + 1);
			}
		}
		return root + p;
	}

	std::string FileNameOf(const std::string& a_path)
	{
		const auto pos = a_path.find_last_of("\\/");
		return pos == std::string::npos ? a_path : a_path.substr(pos + 1);
	}

	std::vector<std::string> Split(const std::string& a_text, char a_sep)
	{
		std::vector<std::string> out;
		std::string cur;
		for (char c : a_text) {
			if (c == a_sep) {
				out.push_back(Trim(cur));
				cur.clear();
			} else {
				cur += c;
			}
		}
		out.push_back(Trim(cur));
		return out;
	}

	std::filesystem::path U8(const std::string& a_utf8)
	{
		return std::filesystem::path(std::u8string(a_utf8.begin(), a_utf8.end()));
	}

	std::string Str(const std::filesystem::path& a_path)
	{
		const auto u = a_path.u8string();
		return std::string(u.begin(), u.end());
	}

	std::filesystem::path Join(const std::filesystem::path& a_base, const std::string& a_rel)
	{
		std::string r = a_rel;
		for (auto& c : r) {
			if (c == '\\') {
				c = '/';
			}
		}
		while (!r.empty() && r.front() == '/') {
			r.erase(r.begin());
		}
		return a_base / U8(r);
	}
}
