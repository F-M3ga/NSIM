#include "Mo2.h"

namespace NSIM::Mo2
{
	namespace
	{
		bool ReadText(const std::filesystem::path& a_path, std::string& a_out)
		{
			std::ifstream f(a_path, std::ios::binary);
			if (!f) {
				return false;
			}
			std::ostringstream ss;
			ss << f.rdbuf();
			a_out = ss.str();
			if (a_out.size() >= 3 && static_cast<unsigned char>(a_out[0]) == 0xEF && static_cast<unsigned char>(a_out[1]) == 0xBB &&
				static_cast<unsigned char>(a_out[2]) == 0xBF) {
				a_out.erase(0, 3);
			}
			return true;
		}

		std::string Unwrap(std::string v)
		{
			v = Trim(std::move(v));
			if (v.starts_with("@ByteArray(") && v.ends_with(")")) {
				v = v.substr(11, v.size() - 12);
			}
			if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
				v = v.substr(1, v.size() - 2);
			}
			std::string out;
			for (std::size_t i = 0; i < v.size(); ++i) {
				if (v[i] == '\\' && i + 1 < v.size() && v[i + 1] == '\\') {
					out += '\\';
					++i;
				} else {
					out += v[i];
				}
			}
			return out;
		}

		std::filesystem::path PathSetting(const std::map<std::string, std::string>& a_ini, const char* a_key, const std::filesystem::path& a_base, const char* a_default)
		{
			std::string v;
			if (auto it = a_ini.find(a_key); it != a_ini.end()) {
				v = it->second;
			}
			if (v.empty()) {
				return a_base / a_default;
			}
			const std::string token = "%BASE_DIR%";
			if (auto pos = v.find(token); pos != std::string::npos) {
				v.replace(pos, token.size(), Str(a_base));
			}
			for (auto& c : v) {
				if (c == '\\') {
					c = '/';
				}
			}
			std::filesystem::path p = U8(v);
			return p.is_relative() ? a_base / p : p;
		}
	}

	std::map<std::string, std::string> ParseIni(const std::string& a_text)
	{
		std::map<std::string, std::string> out;
		std::string section;
		std::istringstream in(a_text);
		std::string line;
		while (std::getline(in, line)) {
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
			const auto key = Lower(Trim(line.substr(0, eq)));
			out[section + "/" + key] = Unwrap(line.substr(eq + 1));
		}
		return out;
	}

	void ParseModlist(const std::string& a_text, std::vector<std::string>& a_enabled, std::vector<std::string>& a_disabled)
	{
		std::istringstream in(a_text);
		std::string line;
		while (std::getline(in, line)) {
			while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
				line.pop_back();
			}
			if (line.size() < 2 || line[0] == '#') {
				continue;
			}
			const auto name = line.substr(1);
			if (line[0] == '+') {
				a_enabled.push_back(name);
			} else if (line[0] == '-') {
				a_disabled.push_back(name);
			}
		}
	}

	std::string GamePathOf(const std::filesystem::path& a_instanceDir)
	{
		std::string text;
		if (!ReadText(a_instanceDir / "ModOrganizer.ini", text)) {
			return {};
		}
		auto ini = ParseIni(text);
		auto it = ini.find("general/gamepath");
		return it == ini.end() ? std::string{} : it->second;
	}

	Setup Load(const std::filesystem::path& a_instanceDir, const std::string& a_profile)
	{
		Setup s;
		s.instanceDir = a_instanceDir;
		std::string text;
		if (!ReadText(a_instanceDir / "ModOrganizer.ini", text)) {
			s.error = "ModOrganizer.ini not found in " + Str(a_instanceDir);
			return s;
		}
		const auto ini = ParseIni(text);
		if (auto it = ini.find("general/gamepath"); it != ini.end()) {
			s.gamePath = it->second;
		}
		std::filesystem::path base = a_instanceDir;
		if (auto it = ini.find("settings/base_directory"); it != ini.end() && !it->second.empty()) {
			auto v = it->second;
			for (auto& c : v) {
				if (c == '\\') {
					c = '/';
				}
			}
			base = U8(v);
			if (base.is_relative()) {
				base = a_instanceDir / base;
			}
		}
		s.modsDir = PathSetting(ini, "settings/mod_directory", base, "mods");
		s.overwriteDir = PathSetting(ini, "settings/overwrite_directory", base, "overwrite");
		const auto profilesDir = PathSetting(ini, "settings/profiles_directory", base, "profiles");
		s.profile = a_profile;
		if (s.profile.empty()) {
			if (auto it = ini.find("general/selected_profile"); it != ini.end()) {
				s.profile = it->second;
			}
		}
		if (s.profile.empty()) {
			s.profile = "Default";
		}
		s.profileDir = profilesDir / U8(s.profile);
		if (!ReadText(s.profileDir / "modlist.txt", text)) {
			s.error = "modlist.txt not found for profile '" + s.profile + "' (" + Str(s.profileDir) + ")";
			return s;
		}
		ParseModlist(text, s.enabled, s.disabled);
		// mod folders that are not in this profile at all also count as "not active"
		std::set<std::string> listed;
		for (auto& m : s.enabled) {
			listed.insert(Lower(m));
		}
		for (auto& m : s.disabled) {
			listed.insert(Lower(m));
		}
		std::error_code ec;
		for (std::filesystem::directory_iterator it(s.modsDir, ec), end; !ec && it != end; it.increment(ec)) {
			std::error_code ec2;
			if (it->is_directory(ec2)) {
				auto name = Str(it->path().filename());
				if (!listed.contains(Lower(name))) {
					s.disabled.push_back(name);
				}
			}
		}
		s.found = true;
		return s;
	}
}
