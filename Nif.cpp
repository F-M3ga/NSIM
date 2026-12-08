#include "Nif.h"

namespace NSIM::Nif
{
	namespace
	{
		class Reader
		{
		public:
			Reader(const Bytes& a_b, std::size_t a_pos, std::size_t a_end) :
				b(a_b), p(a_pos), end(std::min(a_end, a_b.size())) {}

			bool ok{ true };

			bool Need(std::size_t n)
			{
				if (!ok || p > end || n > end - p) {
					ok = false;
					return false;
				}
				return true;
			}
			template <class T>
			T Get()
			{
				T v{};
				if (Need(sizeof(T))) {
					std::memcpy(&v, b.data() + p, sizeof(T));
					p += sizeof(T);
				}
				return v;
			}
			std::string Str(std::size_t n)
			{
				std::string s;
				if (Need(n)) {
					s.assign(reinterpret_cast<const char*>(b.data() + p), n);
					p += n;
				}
				return s;
			}
			// uint32 length + chars (sized string)
			std::string SizedStr(std::size_t a_max = 4096)
			{
				const auto len = Get<std::uint32_t>();
				if (len > a_max) {
					ok = false;
					return {};
				}
				auto s = Str(len);
				while (!s.empty() && s.back() == '\0') {
					s.pop_back();
				}
				return s;
			}
			void Skip(std::size_t n)
			{
				if (Need(n)) {
					p += n;
				}
			}
			std::size_t pos() const { return p; }

		private:
			const Bytes& b;
			std::size_t p;
			std::size_t end;
		};

		bool EndsWith(const std::string& s, const char* suffix)
		{
			const std::size_t n = std::strlen(suffix);
			return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
		}

		bool IsTriShape(const std::string& t)
		{
			return t == "BSTriShape" || t == "BSSubIndexTriShape" || t == "BSDynamicTriShape" || t == "BSMeshLODTriShape" || t == "BSLODTriShape";
		}

		bool IsLegacyShape(const std::string& t)
		{
			return t == "NiTriShape" || t == "NiTriStrips";
		}
	}

	const Shape* File::FindShape(std::string_view a_name) const
	{
		for (auto& s : shapes) {
			if (IEquals(s.name, a_name)) {
				return &s;
			}
		}
		return nullptr;
	}

	std::string File::String(std::string_view a_name) const
	{
		for (auto& [k, v] : strings) {
			if (IEquals(k, a_name)) {
				return v;
			}
		}
		return {};
	}

	std::optional<float> File::Number(std::string_view a_name) const
	{
		for (auto& [k, v] : numbers) {
			if (IEquals(k, a_name)) {
				return v;
			}
		}
		return std::nullopt;
	}

	bool File::HasNode(std::string_view a_name) const
	{
		for (auto& n : nodes) {
			if (IEquals(n, a_name)) {
				return true;
			}
		}
		return false;
	}

	int File::TotalVertices() const
	{
		int n = 0;
		for (auto& s : shapes) {
			n += std::max(0, s.vertices);
		}
		return n;
	}

	File Read(const Bytes& a_bytes)
	{
		File out;
		const auto nl = std::find(a_bytes.begin(), a_bytes.end(), static_cast<std::uint8_t>('\n'));
		if (a_bytes.size() < 64 || nl == a_bytes.end() || std::distance(a_bytes.begin(), nl) > 128) {
			out.error = "not a nif file";
			return out;
		}
		const std::string header(a_bytes.begin(), nl);
		if (header.find("Gamebryo File Format") == std::string::npos) {
			out.error = "not a Gamebryo nif";
			return out;
		}
		Reader r(a_bytes, static_cast<std::size_t>(std::distance(a_bytes.begin(), nl)) + 1, a_bytes.size());
		const auto version = r.Get<std::uint32_t>();
		r.Get<std::uint8_t>();   // endian
		const auto userVersion = r.Get<std::uint32_t>();
		const auto numBlocks = r.Get<std::uint32_t>();
		const auto bsver = r.Get<std::uint32_t>();
		if (version != 0x14020007 || userVersion != 12 || numBlocks == 0 || numBlocks > 500000) {
			out.error = std::format("unsupported nif version {:08X} user {} (Skyrim nifs only)", version, userVersion);
			return out;
		}
		if (bsver < 83) {
			out.error = std::format("nif from an older game (bsver {}) - not a Skyrim mesh", bsver);
			return out;
		}
		out.bsver = static_cast<int>(bsver);
		if (bsver >= 130) {
			out.error = std::format("Fallout 4 / newer nif (bsver {}) - not a Skyrim mesh", bsver);
			return out;
		}
		for (int i = 0; i < 3; ++i) {  // author, process script, export script
			r.Skip(r.Get<std::uint8_t>());
		}
		const auto numTypes = r.Get<std::uint16_t>();
		std::vector<std::string> types(numTypes);
		for (auto& t : types) {
			const auto len = r.Get<std::uint32_t>();
			if (len > 256) {
				r.ok = false;
				break;
			}
			t = r.Str(len);
		}
		std::vector<std::string> btype(r.ok ? numBlocks : 0);
		for (auto& t : btype) {
			const std::size_t idx = r.Get<std::uint16_t>() & 0x7FFFu;
			t = idx < types.size() ? types[idx] : std::string{};
		}
		std::vector<std::uint32_t> bsize(r.ok ? numBlocks : 0);
		for (auto& s : bsize) {
			s = r.Get<std::uint32_t>();
		}
		const auto numStrings = r.Get<std::uint32_t>();
		r.Get<std::uint32_t>();  // max string length
		if (numStrings > 2000000) {
			r.ok = false;
		}
		std::vector<std::string> strings(r.ok ? numStrings : 0);
		for (auto& s : strings) {
			const auto len = r.Get<std::uint32_t>();
			if (len > 4096) {
				r.ok = false;
				break;
			}
			s = r.Str(len);
		}
		const auto groups = r.Get<std::uint32_t>();
		if (groups > 100000) {
			r.ok = false;
		}
		r.Skip(static_cast<std::size_t>(groups) * 4);
		if (!r.ok) {
			out.error = "nif header is damaged";
			return out;
		}
		std::vector<std::size_t> offs(numBlocks);
		std::size_t p = r.pos();
		for (std::uint32_t i = 0; i < numBlocks; ++i) {
			offs[i] = p;
			p += bsize[i];
			if (p > a_bytes.size()) {
				out.error = "nif is cut off";
				return out;
			}
		}
		auto str = [&](std::int32_t i) { return i >= 0 && static_cast<std::size_t>(i) < strings.size() ? strings[static_cast<std::size_t>(i)] : std::string{}; };
		auto valid = [&](std::int32_t blk) { return blk >= 0 && static_cast<std::uint32_t>(blk) < numBlocks; };
		auto block = [&](std::int32_t blk) { return Reader(a_bytes, offs[static_cast<std::size_t>(blk)], offs[static_cast<std::size_t>(blk)] + bsize[static_cast<std::size_t>(blk)]); };
		auto nameOfBlock = [&](std::int32_t blk) {
			if (!valid(blk)) {
				return std::string{};
			}
			auto b = block(blk);
			return str(b.Get<std::int32_t>());
		};

		auto readShader = [&](std::int32_t blk) {
			Shader sh;
			if (!valid(blk)) {
				return sh;
			}
			const auto& t = btype[static_cast<std::size_t>(blk)];
			auto b = block(blk);
			if (t == "BSLightingShaderProperty") {
				sh.present = true;
				sh.lighting = true;
				sh.type = b.Get<std::uint32_t>();  // shader type comes before the name for bsver <= 139
				b.Get<std::int32_t>();             // name
				b.Skip(static_cast<std::size_t>(b.Get<std::uint32_t>()) * 4);  // extra data
				b.Get<std::int32_t>();             // controller
				sh.flags1 = b.Get<std::uint32_t>();
				sh.flags2 = b.Get<std::uint32_t>();
				b.Skip(16);                        // uv offset + scale
				const auto setRef = b.Get<std::int32_t>();
				if (b.ok && valid(setRef) && btype[static_cast<std::size_t>(setRef)] == "BSShaderTextureSet") {
					auto ts = block(setRef);
					const auto n = ts.Get<std::uint32_t>();
					for (std::uint32_t i = 0; i < n && i < 32 && ts.ok; ++i) {
						auto s = ts.SizedStr();
						if (i < sh.textures.size()) {
							sh.textures[i] = std::move(s);
						}
					}
				}
			} else if (t == "BSEffectShaderProperty") {
				sh.present = true;
				sh.effect = true;
				b.Get<std::int32_t>();  // name
				b.Skip(static_cast<std::size_t>(b.Get<std::uint32_t>()) * 4);
				b.Get<std::int32_t>();
				sh.flags1 = b.Get<std::uint32_t>();
				sh.flags2 = b.Get<std::uint32_t>();
				b.Skip(16);
				sh.effectTexture = b.SizedStr();
			}
			return sh;
		};

		auto readBones = [&](std::int32_t skinRef, Shape& shape) {
			if (!valid(skinRef)) {
				return;
			}
			const auto& st = btype[static_cast<std::size_t>(skinRef)];
			if (st != "NiSkinInstance" && st != "BSDismemberSkinInstance") {
				return;
			}
			shape.skinned = true;
			auto k = block(skinRef);
			k.Get<std::int32_t>();  // skin data
			const auto partRef = k.Get<std::int32_t>();
			k.Get<std::int32_t>();  // skeleton root
			// Skyrim SE keeps the vertices of skinned shapes in the skin partition (the shape says 0)
			if (shape.vertices <= 0 && valid(partRef) && btype[static_cast<std::size_t>(partRef)] == "NiSkinPartition") {
				auto pr = block(partRef);
				pr.Get<std::uint32_t>();  // partitions
				const auto dataSize = pr.Get<std::uint32_t>();
				const auto vertexSize = pr.Get<std::uint32_t>();
				if (pr.ok && vertexSize > 0 && dataSize > 0) {
					shape.vertices = static_cast<int>(dataSize / vertexSize);
				}
			}
			const auto numBones = k.Get<std::uint32_t>();
			if (!k.ok || numBones > 4096) {
				return;
			}
			for (std::uint32_t i = 0; i < numBones && k.ok; ++i) {
				auto n = nameOfBlock(k.Get<std::int32_t>());
				if (!n.empty()) {
					shape.bones.push_back(std::move(n));
				}
			}
		};

		for (std::uint32_t bi = 0; bi < numBlocks; ++bi) {
			const auto& t = btype[bi];
			auto b = block(static_cast<std::int32_t>(bi));
			if (t == "NiStringExtraData") {
				const auto name = str(b.Get<std::int32_t>());
				const auto data = str(b.Get<std::int32_t>());
				if (b.ok) {
					out.strings.emplace_back(name, data);
				}
				continue;
			}
			if (t == "NiFloatExtraData") {
				const auto name = str(b.Get<std::int32_t>());
				const auto v = b.Get<float>();
				if (b.ok && std::isfinite(v)) {
					out.numbers.emplace_back(name, v);
				}
				continue;
			}
			if (t == "NiIntegerExtraData") {
				const auto name = str(b.Get<std::int32_t>());
				const auto v = b.Get<std::uint32_t>();
				if (b.ok) {
					out.numbers.emplace_back(name, static_cast<float>(v));
				}
				continue;
			}
			if (EndsWith(t, "Node") && t != "NiBSBoneLODController") {
				auto n = str(b.Get<std::int32_t>());
				if (b.ok && !n.empty()) {
					out.nodes.push_back(std::move(n));
				}
				continue;
			}
			if (IsTriShape(t)) {
				Shape shape;
				shape.type = t;
				shape.name = str(b.Get<std::int32_t>());
				b.Skip(static_cast<std::size_t>(b.Get<std::uint32_t>()) * 4);  // extra data refs
				b.Get<std::int32_t>();   // controller
				b.Get<std::uint32_t>();  // flags
				b.Skip(13 * 4);          // translation, rotation, scale
				b.Get<std::int32_t>();   // collision
				b.Skip(16);              // bounding sphere
				const auto skinRef = b.Get<std::int32_t>();
				const auto shaderRef = b.Get<std::int32_t>();
				b.Get<std::int32_t>();   // alpha
				b.Get<std::uint64_t>();  // vertex desc
				b.Get<std::uint16_t>();  // triangles
				const auto numVerts = b.Get<std::uint16_t>();
				if (!b.ok) {
					continue;
				}
				shape.vertices = numVerts;
				readBones(skinRef, shape);
				shape.shader = readShader(shaderRef);
				out.shapes.push_back(std::move(shape));
				continue;
			}
			if (IsLegacyShape(t)) {
				Shape shape;
				shape.type = t;
				shape.name = str(b.Get<std::int32_t>());
				b.Skip(static_cast<std::size_t>(b.Get<std::uint32_t>()) * 4);
				b.Get<std::int32_t>();
				b.Get<std::uint32_t>();
				b.Skip(13 * 4);
				b.Get<std::int32_t>();  // collision
				const auto dataRef = b.Get<std::int32_t>();
				const auto skinRef = b.Get<std::int32_t>();
				const auto numMats = b.Get<std::uint32_t>();
				if (numMats > 64) {
					continue;
				}
				b.Skip(static_cast<std::size_t>(numMats) * 8);  // names + extra data
				b.Get<std::int32_t>();  // active material
				b.Get<std::uint8_t>();  // dirty flag
				const auto shaderRef = b.Get<std::int32_t>();
				if (!b.ok) {
					continue;
				}
				if (valid(dataRef)) {
					auto d = block(dataRef);
					d.Get<std::int32_t>();  // group id
					const auto nv = d.Get<std::uint16_t>();
					if (d.ok) {
						shape.vertices = nv;
					}
				}
				readBones(skinRef, shape);
				shape.shader = readShader(shaderRef);
				out.shapes.push_back(std::move(shape));
			}
		}
		return out;
	}
}
