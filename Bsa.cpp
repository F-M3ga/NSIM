#include "Bsa.h"

namespace NSIM::Lz4
{
	bool DecodeBlock(const std::uint8_t* a_src, std::size_t a_size, Bytes& a_out, std::size_t a_maxOut)
	{
		std::size_t ip = 0;
		while (ip < a_size) {
			const std::uint8_t token = a_src[ip++];
			// literals
			std::size_t lit = token >> 4;
			if (lit == 15) {
				std::uint8_t s = 255;
				while (s == 255) {
					if (ip >= a_size) {
						return false;
					}
					s = a_src[ip++];
					lit += s;
				}
			}
			if (lit > a_size - ip || a_out.size() + lit > a_maxOut) {
				return false;
			}
			a_out.insert(a_out.end(), a_src + ip, a_src + ip + lit);
			ip += lit;
			if (ip >= a_size) {
				break;  // last sequence has only literals
			}
			// match
			if (a_size - ip < 2) {
				return false;
			}
			const std::size_t offset = static_cast<std::size_t>(a_src[ip]) | (static_cast<std::size_t>(a_src[ip + 1]) << 8);
			ip += 2;
			if (offset == 0 || offset > a_out.size()) {
				return false;
			}
			std::size_t len = (token & 0x0F);
			if (len == 15) {
				std::uint8_t s = 255;
				while (s == 255) {
					if (ip >= a_size) {
						return false;
					}
					s = a_src[ip++];
					len += s;
				}
			}
			len += 4;
			if (a_out.size() + len > a_maxOut) {
				return false;
			}
			std::size_t from = a_out.size() - offset;
			for (std::size_t i = 0; i < len; ++i) {  // byte by byte: matches may overlap themselves
				a_out.push_back(a_out[from + i]);
			}
		}
		return true;
	}

	bool DecodeFrame(const std::uint8_t* a_src, std::size_t a_size, Bytes& a_out, std::size_t a_maxOut)
	{
		a_out.clear();
		if (a_size < 7) {
			return false;
		}
		std::uint32_t magic = 0;
		std::memcpy(&magic, a_src, 4);
		if (magic != 0x184D2204u) {
			return false;
		}
		std::size_t ip = 4;
		const std::uint8_t flg = a_src[ip++];
		ip++;  // BD
		if ((flg >> 6) != 1) {
			return false;  // version must be 01
		}
		const bool blockChecksum = (flg & 0x10) != 0;
		const bool contentSize = (flg & 0x08) != 0;
		const bool contentChecksum = (flg & 0x04) != 0;
		const bool dictId = (flg & 0x01) != 0;
		if (contentSize) {
			ip += 8;
		}
		if (dictId) {
			ip += 4;
		}
		ip += 1;  // header checksum
		while (true) {
			if (a_size < 4 || ip > a_size - 4) {
				return false;
			}
			std::uint32_t bs = 0;
			std::memcpy(&bs, a_src + ip, 4);
			ip += 4;
			if (bs == 0) {
				break;  // end mark
			}
			const bool raw = (bs & 0x80000000u) != 0;
			const std::size_t len = bs & 0x7FFFFFFFu;
			if (len > a_size - ip) {
				return false;
			}
			if (raw) {
				if (a_out.size() + len > a_maxOut) {
					return false;
				}
				a_out.insert(a_out.end(), a_src + ip, a_src + ip + len);
			} else if (!DecodeBlock(a_src + ip, len, a_out, a_maxOut)) {
				return false;
			}
			ip += len;
			if (blockChecksum) {
				ip += 4;
			}
		}
		(void)contentChecksum;
		return true;
	}
}

namespace NSIM::Bsa
{
	namespace
	{
		template <class T>
		bool Get(std::ifstream& f, T& v)
		{
			return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(T)));
		}
	}

	bool Archive::Open(const std::filesystem::path& a_path)
	{
		_path = a_path;
		_files.clear();
		_error.clear();
		std::ifstream f(a_path, std::ios::binary);
		if (!f) {
			_error = "cannot open";
			return false;
		}
		char magic[4]{};
		f.read(magic, 4);
		std::uint32_t version = 0, offset = 0, flags = 0, folderCount = 0, fileCount = 0, folderNamesLen = 0, fileNamesLen = 0, fileFlags = 0;
		if (!f || std::memcmp(magic, "BSA\0", 4) != 0 || !Get(f, version) || !Get(f, offset) || !Get(f, flags) || !Get(f, folderCount) ||
			!Get(f, fileCount) || !Get(f, folderNamesLen) || !Get(f, fileNamesLen) || !Get(f, fileFlags)) {
			_error = "not a BSA archive";
			return false;
		}
		if (version != 104 && version != 105) {
			_error = std::format("BSA version {} is not a Skyrim archive", version);
			return false;
		}
		if (folderCount > 1000000 || fileCount > 5000000) {
			_error = "damaged BSA header";
			return false;
		}
		_version = version;
		_archiveFlags = flags;
		const bool dirNames = (flags & 0x1) != 0;
		const bool fileNames = (flags & 0x2) != 0;
		const bool compressedDefault = (flags & 0x4) != 0;
		if (!dirNames || !fileNames) {
			_error = "BSA without file names (cannot be listed)";
			return false;
		}
		f.seekg(offset);
		std::vector<std::uint32_t> counts(folderCount);
		for (std::uint32_t i = 0; i < folderCount; ++i) {
			std::uint64_t hash = 0;
			std::uint32_t count = 0;
			Get(f, hash);
			Get(f, count);
			if (version == 105) {
				std::uint32_t pad = 0;
				std::uint64_t off = 0;
				Get(f, pad);
				Get(f, off);
			} else {
				std::uint32_t off = 0;
				Get(f, off);
			}
			counts[i] = count;
		}
		struct Pending
		{
			std::string folder;
			Entry e;
		};
		std::vector<Pending> pending;
		pending.reserve(fileCount);
		std::uint64_t total = 0;
		for (std::uint32_t i = 0; i < folderCount && f; ++i) {
			std::uint8_t len = 0;
			Get(f, len);
			std::string name(len, '\0');
			if (len) {
				f.read(name.data(), len);
			}
			while (!name.empty() && name.back() == '\0') {
				name.pop_back();
			}
			total += counts[i];
			if (total > fileCount) {
				_error = "damaged BSA folder table";
				return false;
			}
			for (std::uint32_t k = 0; k < counts[i] && f; ++k) {
				std::uint64_t hash = 0;
				std::uint32_t size = 0, off = 0;
				Get(f, hash);
				Get(f, size);
				Get(f, off);
				Entry e;
				e.offset = off;
				const bool toggle = (size & 0x40000000u) != 0;
				e.compressed = compressedDefault != toggle;
				e.size = size & 0x3FFFFFFFu;
				pending.push_back({ name, e });
			}
		}
		if (!f) {
			_error = "BSA is cut off";
			return false;
		}
		// file name block: zero terminated names in the same order
		std::string block(fileNamesLen, '\0');
		if (fileNamesLen) {
			f.read(block.data(), fileNamesLen);
		}
		if (!f) {
			_error = "BSA name table is cut off";
			return false;
		}
		std::size_t pos = 0;
		for (auto& p : pending) {
			const auto end = block.find('\0', pos);
			if (end == std::string::npos) {
				break;
			}
			auto full = p.folder.empty() ? block.substr(pos, end - pos) : p.folder + "\\" + block.substr(pos, end - pos);
			pos = end + 1;
			_files.emplace(NormPath(full), p.e);
		}
		return true;
	}

	bool Archive::Contains(const std::string& a_path) const
	{
		return _files.contains(NormPath(a_path));
	}

	std::vector<std::string> Archive::Paths() const
	{
		std::vector<std::string> out;
		out.reserve(_files.size());
		for (auto& [k, v] : _files) {
			out.push_back(k);
		}
		std::sort(out.begin(), out.end());
		return out;
	}

	bool Archive::Read(const std::string& a_path, Bytes& a_out, std::string& a_error, std::size_t a_maxBytes) const
	{
		a_out.clear();
		const auto it = _files.find(NormPath(a_path));
		if (it == _files.end()) {
			a_error = "not in this archive";
			return false;
		}
		const auto& e = it->second;
		std::ifstream f(_path, std::ios::binary);
		if (!f) {
			a_error = "cannot open the archive";
			return false;
		}
		f.seekg(static_cast<std::streamoff>(e.offset));
		std::uint32_t remaining = e.size;
		if (_archiveFlags & 0x100u) {  // embedded file name (bstring) before the data
			std::uint8_t len = 0;
			Get(f, len);
			f.seekg(len, std::ios::cur);
			if (remaining < 1u + len) {
				a_error = "damaged archive entry";
				return false;
			}
			remaining -= 1u + len;
		}
		if (!e.compressed) {
			if (remaining > a_maxBytes) {
				a_error = "file is too large";
				return false;
			}
			a_out.resize(remaining);
			f.read(reinterpret_cast<char*>(a_out.data()), remaining);
			if (!f) {
				a_error = "archive is cut off";
				return false;
			}
			return true;
		}
		std::uint32_t original = 0;
		if (remaining < 4 || !Get(f, original)) {
			a_error = "damaged archive entry";
			return false;
		}
		remaining -= 4;
		if (original > a_maxBytes || remaining > a_maxBytes) {
			a_error = "file is too large";
			return false;
		}
		if (_version != 105) {
			a_error = "zlib compressed (old Skyrim archive) - not read";
			return false;
		}
		Bytes packed(remaining);
		f.read(reinterpret_cast<char*>(packed.data()), remaining);
		if (!f) {
			a_error = "archive is cut off";
			return false;
		}
		if (!Lz4::DecodeFrame(packed.data(), packed.size(), a_out, std::max<std::size_t>(original, 1))) {
			a_error = "could not decompress (damaged archive?)";
			a_out.clear();
			return false;
		}
		return true;
	}
}
