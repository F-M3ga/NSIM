#pragma once

#include "Pure.h"

// Skyrim BSA archives (version 104 = LE, 105 = SE): file list and reading one file.
// SE archives compress with LZ4 frames (decoder included). LE zlib archives are listed but not extracted.
// No game dependency.

namespace NSIM::Lz4
{
	// Decodes a complete LZ4 frame (magic 0x184D2204). Returns false on damaged data or when a_maxOut is exceeded.
	bool DecodeFrame(const std::uint8_t* a_src, std::size_t a_size, Bytes& a_out, std::size_t a_maxOut);
	// Raw LZ4 block (used inside frames). a_out already holds earlier output (linked blocks may refer to it).
	bool DecodeBlock(const std::uint8_t* a_src, std::size_t a_size, Bytes& a_out, std::size_t a_maxOut);
}

namespace NSIM::Bsa
{
	struct Entry
	{
		std::uint64_t offset{ 0 };
		std::uint32_t size{ 0 };  // stored size (without the compression toggle bit)
		bool compressed{ false };
	};

	class Archive
	{
	public:
		// Reads only the header and name tables. false + Error() when the file is not a readable BSA.
		bool Open(const std::filesystem::path& a_path);

		const std::string& Error() const { return _error; }
		const std::filesystem::path& Path() const { return _path; }
		std::string Name() const { return Str(_path.filename()); }
		std::uint32_t Version() const { return _version; }
		std::size_t Count() const { return _files.size(); }

		// a_path: game style relative path ("meshes\actors\character\character assets\skeleton.nif")
		bool Contains(const std::string& a_path) const;
		// Reads (and decompresses) one file. a_maxBytes limits the result.
		bool Read(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_maxBytes = 96u << 20) const;
		// Every path in the archive (lower case). For tests and the "Files" page.
		std::vector<std::string> Paths() const;

	private:
		std::filesystem::path _path;
		std::string _error;
		std::uint32_t _version{ 0 };
		std::uint32_t _archiveFlags{ 0 };
		std::unordered_map<std::string, Entry> _files;
	};
}
