#include "Files.h"

namespace NSIM
{
	namespace
	{
		bool ReadDisk(const std::filesystem::path& a_path, Bytes& a_out, std::size_t a_max)
		{
			std::error_code ec;
			const auto size = std::filesystem::file_size(a_path, ec);
			if (ec || size > a_max) {
				return false;
			}
			std::ifstream f(a_path, std::ios::binary);
			if (!f) {
				return false;
			}
			a_out.resize(static_cast<std::size_t>(size));
			if (size) {
				f.read(reinterpret_cast<char*>(a_out.data()), static_cast<std::streamsize>(size));
			}
			return static_cast<bool>(f) || f.eof();
		}

		bool IsFile(const std::filesystem::path& a_path)
		{
			std::error_code ec;
			return std::filesystem::is_regular_file(a_path, ec);
		}
	}

	std::string Origin::Short() const
	{
		if (!exists) {
			return "MISSING";
		}
		std::string s;
		if (loose) {
			s = overwrite ? "MO2 Overwrite folder" : !mod.empty() ? "mod '" + mod + "'" : "Data folder";
			s += " (loose)";
		} else {
			s = archive;
			if (!mod.empty()) {
				s += " (mod '" + mod + "')";
			}
		}
		return s;
	}

	std::string Origin::Long() const
	{
		auto s = Short();
		if (!losers.empty()) {
			s += " - overrides: " + Join(losers);
		}
		return s;
	}

	Files& Files::Get()
	{
		static Files f;
		return f;
	}

	void Files::Configure(Config a_config)
	{
		{
			std::lock_guard sl(_statusLock);
			_brief.mo2 = a_config.mo2.found;
			_brief.profile = a_config.mo2.profile;
			_brief.activeMods = a_config.mo2.enabled.size();
		}
		std::lock_guard l(_lock);
		_cfg = std::move(a_config);
		_configured = true;
		_archivesOpen = false;
		_arch.clear();
		_archErrors.clear();
		_cache.clear();
		_archiveMod.clear();
		_dirs.clear();
	}

	Files::Brief Files::GetBrief() const
	{
		std::lock_guard sl(_statusLock);
		return _brief;
	}

	bool Files::Configured() const
	{
		std::lock_guard l(_lock);
		return _configured;
	}

	Files::Config Files::Settings() const
	{
		std::lock_guard l(_lock);
		return _cfg;
	}

	void Files::ClearCache()
	{
		std::lock_guard l(_lock);
		_cache.clear();
		_dirs.clear();
		_archiveMod.clear();
		_lists.clear();
	}

	bool Files::DirExists(const std::filesystem::path& a_dir)
	{
		const auto key = Str(a_dir);
		if (auto it = _dirs.find(key); it != _dirs.end()) {
			return it->second;
		}
		std::error_code ec;
		const bool yes = std::filesystem::is_directory(a_dir, ec);
		_dirs.emplace(key, yes);
		return yes;
	}

	bool Files::ModHas(const std::filesystem::path& a_dir, const std::string& a_path)
	{
		// skip mods that do not have the folders of the path (cached checks instead of a file lookup per mod)
		for (auto sep = a_path.find('\\'); sep != std::string::npos; sep = a_path.find('\\', sep + 1)) {
			if (!DirExists(Join(a_dir, a_path.substr(0, sep)))) {
				return false;
			}
		}
		return IsFile(Join(a_dir, a_path));
	}

	std::string Files::KnownFor(const std::string& a_path) const
	{
		std::size_t best = 0;
		std::string mod;
		for (auto& [prefix, name] : _cfg.knownPaths) {
			const auto p = NormPath(prefix);
			if (!p.empty() && a_path.starts_with(p) && p.size() > best) {
				best = p.size();
				mod = name;
			}
		}
		return mod;
	}

	void Files::OpenArchivesLocked()
	{
		if (_archivesOpen) {
			return;
		}
		_archivesOpen = true;
		std::set<std::string> seen;
		// highest priority first
		for (auto it = _cfg.archives.rbegin(); it != _cfg.archives.rend(); ++it) {
			const auto key = Lower(Str(it->filename()));
			if (!seen.insert(key).second) {
				continue;
			}
			auto full = it->is_absolute() ? *it : _cfg.dataDir / *it;
			if (!IsFile(full)) {
				continue;  // a listed archive that does not exist is normal (plugins without BSA)
			}
			auto a = std::make_unique<Bsa::Archive>();
			if (a->Open(full)) {
				Trace(3, std::format("archive {} opened: {} files", a->Name(), a->Count()));
				_arch.push_back(std::move(a));
			} else {
				_archErrors.push_back(Str(it->filename()) + ": " + a->Error());
				Trace(1, "archive " + Str(it->filename()) + " cannot be read: " + a->Error());
			}
		}
		std::size_t files = 0;
		for (auto& a : _arch) {
			files += a->Count();
		}
		Trace(2, std::format("{} archives indexed ({} files), {} unreadable", _arch.size(), files, _archErrors.size()));
	}

	Origin Files::Find(const std::string& a_path)
	{
		const auto rel = NormPath(a_path);
		std::lock_guard l(_lock);
		if (auto it = _cache.find(rel); it != _cache.end()) {
			return it->second;
		}
		Origin o;
		o.path = rel;
		if (rel.empty()) {
			o.exists = false;
			return o;
		}
		const auto& mo2 = _cfg.mo2;
		// ---- loose copies, highest priority first
		std::vector<std::string> looseMods;
		bool overwrite = false;
		if (mo2.found) {
			if (ModHas(mo2.overwriteDir, rel)) {
				overwrite = true;
				looseMods.push_back("Overwrite");
			}
			for (auto& m : mo2.enabled) {
				if (ModHas(mo2.modsDir / U8(m), rel)) {
					looseMods.push_back(m);
				}
			}
		}
		bool looseVisible = _cfg.dataDirIsVirtual ? IsFile(Join(_cfg.dataDir, rel)) : (!looseMods.empty() || IsFile(Join(_cfg.dataDir, rel)));
		if (!looseVisible && !looseMods.empty()) {
			looseVisible = true;  // the virtual folder is not always visible from every thread - trust MO2
		}
		// ---- archives, highest priority first
		OpenArchivesLocked();
		std::vector<std::string> archives;
		for (auto& a : _arch) {
			if (a->Contains(rel)) {
				archives.push_back(a->Name());
			}
		}
		auto modOfArchive = [&](const std::string& a_archive) -> std::string {
			const auto key = Lower(a_archive);
			if (auto it = _archiveMod.find(key); it != _archiveMod.end()) {
				return it->second;
			}
			std::string mod;
			if (mo2.found) {
				if (ModHas(mo2.overwriteDir, a_archive)) {
					mod = "Overwrite";
				} else {
					for (auto& m : mo2.enabled) {
						if (ModHas(mo2.modsDir / U8(m), a_archive)) {
							mod = m;
							break;
						}
					}
				}
			}
			_archiveMod[key] = mod;
			return mod;
		};

		auto modFile = [&](const std::string& a_mod) {
			return Str(Join(a_mod == "Overwrite" ? mo2.overwriteDir : mo2.modsDir / U8(a_mod), rel));
		};
		auto archivePath = [&](const std::string& a_name) {
			for (auto& a : _arch) {
				if (IEquals(a->Name(), a_name)) {
					std::error_code ec;
					auto abs = std::filesystem::absolute(a->Path(), ec);
					return Str(ec ? a->Path() : abs);
				}
			}
			return a_name;
		};
		auto dataFile = [&]() {
			std::error_code ec;
			auto p = Join(_cfg.dataDir, rel);
			auto abs = std::filesystem::absolute(p, ec);
			return Str(ec ? p : abs);
		};
		o.archives = archives;
		if (looseVisible) {
			o.exists = true;
			o.loose = true;
			if (!looseMods.empty()) {
				o.mod = looseMods.front();
				o.overwrite = overwrite;
				o.diskPath = modFile(o.mod);
				for (std::size_t i = 1; i < looseMods.size(); ++i) {
					o.losers.push_back(looseMods[i]);
					o.loserDisk.push_back(modFile(looseMods[i]));
				}
			} else {
				o.dataFolder = true;
				o.diskPath = dataFile();
			}
			for (auto& a : archives) {
				o.losers.push_back(a);
				o.loserDisk.push_back(archivePath(a));
			}
			if (!archives.empty()) {
				o.archive = archives.front();
			}
		} else if (!archives.empty()) {
			o.exists = true;
			o.archive = archives.front();
			o.mod = modOfArchive(o.archive);
			o.diskPath = archivePath(o.archive) + " > " + rel;
			for (std::size_t i = 1; i < archives.size(); ++i) {
				o.losers.push_back(archives[i]);
				o.loserDisk.push_back(archivePath(archives[i]));
			}
		}
		if (mo2.found) {
			for (auto& m : mo2.disabled) {
				if (ModHas(mo2.modsDir / U8(m), rel)) {
					o.disabled.push_back(m);
					if (o.disabled.size() >= 6) {
						break;
					}
				}
			}
		}
		if (!o.exists) {
			o.known = KnownFor(rel);
		}
		if (Tracing(3)) {
			Trace(3, "lookup " + rel + " -> " + o.Long() + (o.diskPath.empty() ? "" : " | " + o.diskPath));
		}
		_cache.emplace(rel, o);
		return o;
	}

	bool Files::Read(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_max)
	{
		const auto o = Find(a_path);
		if (!o.exists) {
			a_error = "file is missing";
			return false;
		}
		Config cfg;
		{
			std::lock_guard l(_lock);
			cfg = _cfg;
		}
		if (o.loose) {
			std::filesystem::path p;
			if (cfg.mo2.found && !o.mod.empty()) {
				p = Join(o.overwrite ? cfg.mo2.overwriteDir : cfg.mo2.modsDir / U8(o.mod), o.path);
			} else {
				p = Join(cfg.dataDir, o.path);
			}
			if (!ReadDisk(p, a_out, a_max) && !ReadDisk(Join(cfg.dataDir, o.path), a_out, a_max)) {
				a_error = "cannot read the file (too large or locked)";
				Trace(2, "read failed: " + o.path + " (" + Str(p) + ")");
				return false;
			}
			return true;
		}
		std::lock_guard l(_lock);
		for (auto& a : _arch) {
			if (IEquals(a->Name(), o.archive)) {
				return a->Read(o.path, a_out, a_error, a_max);
			}
		}
		a_error = "archive not open";
		return false;
	}

	bool Files::ReadHead(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_bytes)
	{
		const auto o = Find(a_path);
		if (!o.exists) {
			a_error = "file is missing";
			return false;
		}
		if (o.loose) {
			Config cfg;
			{
				std::lock_guard l(_lock);
				cfg = _cfg;
			}
			for (const auto& p : { cfg.mo2.found && !o.mod.empty() ? Join(o.overwrite ? cfg.mo2.overwriteDir : cfg.mo2.modsDir / U8(o.mod), o.path) : Join(cfg.dataDir, o.path),
					 Join(cfg.dataDir, o.path) }) {
				std::ifstream f(p, std::ios::binary);
				if (!f) {
					continue;
				}
				a_out.resize(a_bytes);
				f.read(reinterpret_cast<char*>(a_out.data()), static_cast<std::streamsize>(a_bytes));
				a_out.resize(static_cast<std::size_t>(f.gcount()));
				return true;
			}
			a_error = "cannot open the file";
			return false;
		}
		return Read(a_path, a_out, a_error, 160u << 20);  // archives: one read (compressed files must be unpacked anyway)
	}

	bool Files::ReadFromMod(const std::string& a_mod, const std::string& a_path, Bytes& a_out, std::size_t a_max)
	{
		Config cfg;
		{
			std::lock_guard l(_lock);
			cfg = _cfg;
		}
		if (!cfg.mo2.found) {
			return false;
		}
		const auto dir = IEquals(a_mod, "Overwrite") ? cfg.mo2.overwriteDir : cfg.mo2.modsDir / U8(a_mod);
		return ReadDisk(Join(dir, NormPath(a_path)), a_out, a_max);
	}

	std::vector<std::string> Files::ListLoose(const std::string& a_dir, const std::string& a_prefix, const std::string& a_ext, bool a_recursive, std::size_t a_max)
	{
		const auto cacheKey = std::format("{}|{}|{}|{}|{}", NormPath(a_dir), Lower(a_prefix), Lower(a_ext), a_recursive, a_max);
		Config cfg;
		{
			std::lock_guard l(_lock);
			if (auto it = _lists.find(cacheKey); it != _lists.end()) {
				return it->second;
			}
			cfg = _cfg;
		}
		std::set<std::string> names;  // relative to a_dir, lower case
		auto scan = [&](const std::filesystem::path& a_folder) {
			std::error_code ec;
			auto take = [&](const std::filesystem::directory_entry& e) {
				std::error_code ec2;
				if (!e.is_regular_file(ec2)) {
					return;
				}
				const auto n = Str(e.path().filename());
				if (IStartsWith(n, a_prefix) && IEndsWith(n, a_ext)) {
					auto rel = Str(e.path().lexically_relative(a_folder));
					names.insert(NormPath(rel));
				}
			};
			if (a_recursive) {
				for (std::filesystem::recursive_directory_iterator it(a_folder, std::filesystem::directory_options::skip_permission_denied, ec), end;
					 !ec && it != end && names.size() < a_max; it.increment(ec)) {
					if (it.depth() > 6) {
						it.disable_recursion_pending();
					}
					take(*it);
				}
			} else {
				for (std::filesystem::directory_iterator it(a_folder, ec), end; !ec && it != end && names.size() < a_max; it.increment(ec)) {
					take(*it);
				}
			}
		};
		scan(Join(cfg.dataDir, a_dir));
		if (cfg.mo2.found && !cfg.dataDirIsVirtual) {
			scan(Join(cfg.mo2.overwriteDir, a_dir));
			for (auto& m : cfg.mo2.enabled) {
				scan(Join(cfg.mo2.modsDir / U8(m), a_dir));
			}
		}
		std::vector<std::string> out;
		for (auto& n : names) {
			out.push_back(NormPath(a_dir.empty() ? n : a_dir + "\\" + n));
		}
		std::lock_guard l(_lock);
		_lists[cacheKey] = out;
		return out;
	}

	int Files::ArchiveCount()
	{
		std::lock_guard l(_lock);
		OpenArchivesLocked();
		return static_cast<int>(_arch.size());
	}

	std::string Files::Status()
	{
		std::unique_lock l(_lock, std::try_to_lock);
		if (!l.owns_lock()) {  // the analysis is busy with the files: do not make the menu wait
			std::lock_guard sl(_statusLock);
			return _lastStatus.empty() ? std::string("busy reading files ...") : _lastStatus;
		}
		std::string s;
		if (_cfg.mo2.found) {
			s = std::format("MO2 profile '{}' ({} active mods, {} inactive)", _cfg.mo2.profile, _cfg.mo2.enabled.size(), _cfg.mo2.disabled.size());
		} else {
			s = "No MO2 found" + (_cfg.mo2.error.empty() ? std::string{} : " (" + _cfg.mo2.error + ")") + " - sources show Data folder / archive only";
		}
		if (_archivesOpen) {
			std::size_t files = 0;
			for (auto& a : _arch) {
				files += a->Count();
			}
			s += std::format(", {} archives ({} files)", _arch.size(), files);
			if (!_archErrors.empty()) {
				s += std::format(", {} unreadable", _archErrors.size());
			}
		} else {
			s += std::format(", {} archives (opened on first inspect)", _cfg.archives.size());
		}
		std::lock_guard sl(_statusLock);
		_lastStatus = s;
		return s;
	}
}
