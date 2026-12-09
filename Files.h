#pragma once

#include "Bsa.h"
#include "Mo2.h"

// Where does a game file come from? Loose file (which MO2 mod, which mods lost), archive (which BSA, from which mod),
// or missing (and which disabled mod / known mod would have it). Reads file bytes for the analysis.
// No game dependency: the game side only fills Config (Env.cpp). Thread safe.

namespace NSIM
{
	struct Origin
	{
		std::string path;          // normalised relative path ("textures\\actors\\...")
		bool exists{ false };
		bool loose{ false };       // a loose file wins (loose files always beat archives)
		std::string archive;       // archive that has it (when not loose), or the archive that lost to the loose file
		std::string mod;           // MO2 mod that supplies the winning copy (loose file or the archive file)
		bool overwrite{ false };   // winner is MO2's overwrite folder
		bool dataFolder{ false };  // loose, but no MO2 mod has it (real Data folder or no MO2)
		std::vector<std::string> losers;    // other mods / archives with a copy that lost
		std::vector<std::string> disabled;  // switched-off MO2 mods (or mods outside this profile) that have it
		std::string known;                  // NSIM_KnownPaths.ini guess for a missing file
		std::vector<std::string> archives;  // every archive that contains this path, highest priority first
		std::string diskPath;               // where the winning copy really is (mod folder file, Data file or the archive)
		std::vector<std::string> loserDisk; // real paths of the losing copies (loose ones; archives as archive path)

		// Short text for the menu: "mod 'X' (loose)", "Skyrim - Meshes0.bsa", "MISSING" ...
		std::string Short() const;
		// Longer: + "overrides: a, b"
		std::string Long() const;
	};

	class Files
	{
	public:
		struct Config
		{
			std::filesystem::path dataDir{ "Data" };   // the game sees MO2's virtual Data folder here
			bool dataDirIsVirtual{ true };             // false in tests: loose = some mod (or dataDir) has it
			Mo2::Setup mo2;
			std::vector<std::filesystem::path> archives;  // lowest priority first
			std::vector<std::pair<std::string, std::string>> knownPaths;  // path prefix -> mod name
			// files outside Data that decide what loads (skyrim.ini, skyrimprefs.ini, plugins.txt, loadorder.txt): kind -> full path
			std::vector<std::pair<std::string, std::filesystem::path>> outsideFiles;
		};

		static Files& Get();

		void Configure(Config a_config);
		bool Configured() const;
		Config Settings() const;

		Origin Find(const std::string& a_path);  // cached
		bool Exists(const std::string& a_path) { return Find(a_path).exists; }
		// Reads the winning copy (loose or from an archive).
		bool Read(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_max = 96u << 20);
		// Reads only the first a_bytes bytes when the file is loose or stored uncompressed (texture headers).
		bool ReadHead(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_bytes);
		// Reads the copy inside one MO2 mod (for comparing with a mod that lost).
		bool ReadFromMod(const std::string& a_mod, const std::string& a_path, Bytes& a_out, std::size_t a_max = 96u << 20);
		// Loose files in a Data sub folder whose name starts with a_prefix (e.g. "skse\\plugins", "cbpconfig").
		std::vector<std::string> ListLoose(const std::string& a_dir, const std::string& a_prefix, const std::string& a_ext, bool a_recursive = false, std::size_t a_max = 4000);

		// Cheap, never blocks (for the menu): is MO2 used, which profile.
		struct Brief
		{
			bool mo2{ false };
			std::string profile;
			std::size_t activeMods{ 0 };
		};
		Brief GetBrief() const;

		void ClearCache();
		std::string Status();  // "MO2 profile 'Default', 812 mods active, 143 archives (1.2M files)"
		int ArchiveCount();

	private:
		void OpenArchivesLocked();
		bool ModHas(const std::filesystem::path& a_dir, const std::string& a_path);
		bool DirExists(const std::filesystem::path& a_dir);  // cached: most mods have no "textures\\actors" ...
		std::string KnownFor(const std::string& a_path) const;

		mutable std::mutex _lock;
		mutable std::mutex _statusLock;
		std::string _lastStatus;
		Brief _brief;
		Config _cfg;
		bool _configured{ false };
		bool _archivesOpen{ false };
		std::vector<std::unique_ptr<Bsa::Archive>> _arch;  // highest priority first
		std::vector<std::string> _archErrors;
		std::unordered_map<std::string, Origin> _cache;
		std::unordered_map<std::string, std::string> _archiveMod;
		std::unordered_map<std::string, bool> _dirs;  // folder (disk path) -> exists
		std::unordered_map<std::string, std::vector<std::string>> _lists;  // ListLoose results until ClearCache
	};
}
