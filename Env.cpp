#include "Env.h"
#include "Core.h"
#include "Settings.h"
#include "Skee.h"

namespace NSIM::Env
{
	namespace
	{
		SKEE::IBodyMorphInterface* g_skee = nullptr;
		std::mutex g_lock;
		std::vector<std::string> g_archiveNames;  // lowest priority first
		std::string g_describe = "not set up yet";

		std::filesystem::path ModuleDir(const wchar_t* a_module)
		{
			HMODULE m = ::GetModuleHandleW(a_module);
			if (!m) {
				return {};
			}
			std::wstring buf(32768, L'\0');
			const auto n = ::GetModuleFileNameW(m, buf.data(), static_cast<DWORD>(buf.size()));
			if (n == 0) {
				return {};
			}
			buf.resize(n);
			return std::filesystem::path(buf).parent_path();
		}

		std::filesystem::path GameDir()
		{
			std::wstring buf(32768, L'\0');
			const auto n = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
			buf.resize(n);
			return std::filesystem::path(buf).parent_path();
		}

		std::wstring RegistryString(const wchar_t* a_key, const wchar_t* a_value)
		{
			DWORD size = 0;
			if (::RegGetValueW(HKEY_CURRENT_USER, a_key, a_value, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size < 2) {
				return {};
			}
			std::wstring out(size / sizeof(wchar_t), L'\0');
			if (::RegGetValueW(HKEY_CURRENT_USER, a_key, a_value, RRF_RT_REG_SZ, nullptr, out.data(), &size) != ERROR_SUCCESS) {
				return {};
			}
			while (!out.empty() && out.back() == L'\0') {
				out.pop_back();
			}
			return out;
		}

		std::filesystem::path LocalAppData()
		{
			wchar_t buf[32768]{};
			const auto n = ::GetEnvironmentVariableW(L"LOCALAPPDATA", buf, 32768);
			return n ? std::filesystem::path(buf) : std::filesystem::path{};
		}

		bool SamePath(const std::string& a_mo2Path, const std::filesystem::path& a_game)
		{
			auto norm = [](std::string s) {
				s = Lower(s);
				for (auto& c : s) {
					if (c == '/') {
						c = '\\';
					}
				}
				while (!s.empty() && s.back() == '\\') {
					s.pop_back();
				}
				return s;
			};
			return !a_mo2Path.empty() && norm(a_mo2Path) == norm(Str(a_game));
		}

		std::vector<std::string> SplitList(const char* a_value)
		{
			std::vector<std::string> out;
			if (!a_value) {
				return out;
			}
			for (auto& s : Split(a_value, ',')) {
				if (!s.empty()) {
					out.push_back(s);
				}
			}
			return out;
		}

		std::string IniString(const char* a_name)
		{
			auto ini = RE::INISettingCollection::GetSingleton();
			auto setting = ini ? ini->GetSetting(a_name) : nullptr;
			const char* v = setting ? setting->GetString() : nullptr;
			return v ? std::string(v) : std::string{};
		}

		void BuildOnWorker(std::vector<std::string> a_archives)
		{
			WorkerTask([archives = std::move(a_archives)]() {
				const auto s = GetSettings();
				Files::Config cfg;
				cfg.dataDir = "Data";
				cfg.dataDirIsVirtual = true;
				for (auto& a : archives) {
					cfg.archives.push_back(U8(a));
				}
				cfg.knownPaths = LoadKnownPaths();
				std::string why;
				const auto inst = FindMo2Instance(s.mo2Instance, why);
				if (!inst.empty()) {
					cfg.mo2 = Mo2::Load(inst, s.mo2Profile);
					cfg.mo2.how = why;
					if (!cfg.mo2.found) {
						Log(Level::Warn, "MO2 instance found (" + Str(inst) + ") but not readable: " + cfg.mo2.error);
					}
				} else {
					cfg.mo2.error = why;
				}
				// files outside Data that decide what loads
				{
					std::error_code ec;
					std::filesystem::path docs;
					if (auto d = logger::log_directory()) {
						docs = d->parent_path();  // ...\My Games\Skyrim Special Edition
					}
					for (const char* name : { "Skyrim.ini", "SkyrimPrefs.ini", "SkyrimCustom.ini" }) {
						if (cfg.mo2.found && std::filesystem::exists(cfg.mo2.profileDir / name, ec)) {
							cfg.outsideFiles.emplace_back("MO2 profile '" + cfg.mo2.profile + "' (profile-specific INI)", cfg.mo2.profileDir / name);
						} else if (!docs.empty() && std::filesystem::exists(docs / name, ec)) {
							cfg.outsideFiles.emplace_back("Documents\\My Games", docs / name);
						}
					}
					for (const char* name : { "plugins.txt", "loadorder.txt" }) {
						if (cfg.mo2.found && std::filesystem::exists(cfg.mo2.profileDir / name, ec)) {
							cfg.outsideFiles.emplace_back("MO2 profile '" + cfg.mo2.profile + "'", cfg.mo2.profileDir / name);
						} else if (std::filesystem::exists(LocalAppData() / "Skyrim Special Edition" / name, ec)) {
							cfg.outsideFiles.emplace_back("AppData", LocalAppData() / "Skyrim Special Edition" / name);
						}
					}
				}
				const auto mo2 = cfg.mo2;
				Files::Get().Configure(std::move(cfg));
				std::string d = mo2.found ? std::format("MO2 instance {} ({}), profile '{}', {} active mods", Str(mo2.instanceDir), mo2.how, mo2.profile, mo2.enabled.size()) :
				                            "MO2: " + (mo2.error.empty() ? std::string("not used") : mo2.error);
				d += std::format("; {} archives in the load list; {} known-path entries", archives.size(), LoadKnownPaths().size());
				{
					std::lock_guard l(g_lock);
					g_describe = d;
				}
				Log(Level::Info, "Files: " + d);
				Notify(Note::Setup, mo2.found ? std::format("MO2 profile '{}' read ({} mods)", mo2.profile, mo2.enabled.size()) : "MO2 not found - sources show file / archive only");
				if (LogOn(Level::Detail)) {
					Log(Level::Detail, "MO2 instance search: " + mo2.how + (mo2.error.empty() ? "" : " / " + mo2.error));
					if (mo2.found) {
						Log(Level::Detail, "  mods folder: " + Str(mo2.modsDir));
						Log(Level::Detail, "  overwrite:   " + Str(mo2.overwriteDir));
						Log(Level::Detail, "  profile:     " + Str(mo2.profileDir));
					}
					Log(Level::Detail, std::format("  archive load list: {}", Join(archives)));
				}
			});
		}
	}

	void OnPostPostLoad()
	{
		SKEE::InterfaceExchangeMessage msg;
		if (auto m = SKSE::GetMessagingInterface()) {
			m->Dispatch(SKEE::InterfaceExchangeMessage::kExchangeInterface, &msg, sizeof(SKEE::InterfaceExchangeMessage*), "SKEE");
		}
		if (msg.interfaceMap) {
			auto i = static_cast<SKEE::IBodyMorphInterface*>(msg.interfaceMap->QueryInterface("BodyMorph"));
			const auto v = i ? i->GetVersion() : 0u;
			if (i && v >= 1 && v < 100) {
				g_skee = i;
				Log(Level::Info, std::format("RaceMenu body morph interface v{} found", v));
			} else {
				Log(Level::Warn, std::format("RaceMenu body morph interface missing or unexpected (version {}) - morphs are not shown", v));
			}
		} else {
			Log(Level::Info, "RaceMenu (SKEE) not found - body morphs are not shown");
		}
	}

	SKEE::IBodyMorphInterface* Skee() { return g_skee; }

	std::filesystem::path FindMo2Instance(const std::string& a_override, std::string& a_why)
	{
		std::error_code ec;
		if (!a_override.empty()) {
			const auto p = U8(a_override);
			if (std::filesystem::exists(p / "ModOrganizer.ini", ec)) {
				a_why = "set in NSIM.ini";
				return p;
			}
			a_why = "the MO2 instance set in NSIM.ini has no ModOrganizer.ini: " + a_override;
			return {};
		}
		const auto mo2Dir = ModuleDir(L"usvfs_x64.dll");
		if (mo2Dir.empty()) {
			a_why = "the game was not started from Mod Organizer 2 (no usvfs)";
			return {};
		}
		if (std::filesystem::exists(mo2Dir / "portable.txt", ec) || std::filesystem::exists(mo2Dir / "ModOrganizer.ini", ec)) {
			a_why = "portable instance next to ModOrganizer.exe";
			return mo2Dir;
		}
		const auto game = GameDir();
		const auto base = LocalAppData() / "ModOrganizer";
		// the instance MO2 last used
		const auto current = RegistryString(L"Software\\Mod Organizer Team\\Mod Organizer", L"CurrentInstance");
		if (!current.empty()) {
			const auto p = base / current;
			if (std::filesystem::exists(p / "ModOrganizer.ini", ec) && SamePath(Mo2::GamePathOf(p), game)) {
				a_why = "current global instance";
				return p;
			}
		}
		// any global instance for this game folder
		std::filesystem::path best;
		std::filesystem::file_time_type bestTime{};
		for (std::filesystem::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
			std::error_code ec2;
			const auto ini = it->path() / "ModOrganizer.ini";
			if (!std::filesystem::exists(ini, ec2) || !SamePath(Mo2::GamePathOf(it->path()), game)) {
				continue;
			}
			const auto t = std::filesystem::last_write_time(ini, ec2);
			if (best.empty() || t > bestTime) {
				best = it->path();
				bestTime = t;
			}
		}
		if (!best.empty()) {
			a_why = "global instance for this game folder";
			return best;
		}
		a_why = "MO2 is running but its instance was not found - set [MO2] Instance in NSIM.ini";
		return {};
	}

	void Setup()
	{
		std::vector<std::string> archives;
		for (const char* key : { "sResourceArchiveList:Archive", "sResourceArchiveList2:Archive" }) {
			for (auto& a : SplitList(IniString(key).c_str())) {
				archives.push_back(a);
			}
		}
		if (auto dh = RE::TESDataHandler::GetSingleton()) {
			for (auto file : dh->files) {
				if (!file || file->GetCompileIndex() == 0xFF) {
					continue;  // not active
				}
				const std::string name(file->GetFilename());
				const auto dot = name.find_last_of('.');
				const auto stem = dot == std::string::npos ? name : name.substr(0, dot);
				archives.push_back(stem + ".bsa");
				archives.push_back(stem + " - Textures.bsa");
			}
		}
		{
			std::lock_guard l(g_lock);
			g_archiveNames = archives;
		}
		BuildOnWorker(std::move(archives));
	}

	void Reload()
	{
		std::vector<std::string> archives;
		{
			std::lock_guard l(g_lock);
			archives = g_archiveNames;
		}
		BuildOnWorker(std::move(archives));
	}

	std::string Describe()
	{
		std::lock_guard l(g_lock);
		return g_describe;
	}
}
