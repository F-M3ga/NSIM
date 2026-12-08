#include "Dds.h"

namespace NSIM::Dds
{
	namespace
	{
		std::uint32_t U32(const Bytes& b, std::size_t o)
		{
			std::uint32_t v = 0;
			std::memcpy(&v, b.data() + o, 4);
			return v;
		}

		std::string DxgiName(std::uint32_t f)
		{
			switch (f) {
			case 28: case 29: return "RGBA 32 bit";
			case 87: case 91: return "BGRA 32 bit";
			case 71: case 72: return "BC1 (DXT1)";
			case 74: case 75: return "BC2 (DXT3)";
			case 77: case 78: return "BC3 (DXT5)";
			case 80: case 81: return "BC4";
			case 83: case 84: return "BC5";
			case 95: case 96: return "BC6H";
			case 98: case 99: return "BC7";
			case 61: return "R8";
			case 49: return "R8G8";
			default: return std::format("DXGI format {}", f);
			}
		}
	}

	std::string Info::Describe() const
	{
		if (!Ok()) {
			return error;
		}
		return std::format("{}x{} {}, {} mipmap{}{}", width, height, format, mips, mips == 1 ? "" : "s", cubemap ? ", cubemap" : "");
	}

	std::uint32_t Info::FullMipCount() const
	{
		std::uint32_t n = 1;
		auto m = std::max(width, height);
		while (m > 1) {
			m >>= 1;
			++n;
		}
		return n;
	}

	Info Read(const Bytes& a_bytes)
	{
		Info out;
		if (a_bytes.size() < 128 || std::memcmp(a_bytes.data(), "DDS ", 4) != 0) {
			out.error = "not a DDS texture";
			return out;
		}
		if (U32(a_bytes, 4) != 124) {
			out.error = "damaged DDS header";
			return out;
		}
		out.height = U32(a_bytes, 12);
		out.width = U32(a_bytes, 16);
		const auto mipCount = U32(a_bytes, 28);
		const auto flags = U32(a_bytes, 8);
		out.mips = (flags & 0x20000u) && mipCount > 0 ? mipCount : 1;  // DDSD_MIPMAPCOUNT
		const auto pfFlags = U32(a_bytes, 80);
		const auto fourCC = U32(a_bytes, 84);
		const auto bits = U32(a_bytes, 88);
		const auto caps2 = U32(a_bytes, 112);
		out.cubemap = (caps2 & 0x200u) != 0;
		if (out.width == 0 || out.height == 0 || out.width > 65536 || out.height > 65536) {
			out.error = "damaged DDS header (size)";
			return out;
		}
		if (pfFlags & 0x4u) {  // DDPF_FOURCC
			char cc[5]{};
			std::memcpy(cc, &fourCC, 4);
			const std::string s(cc);
			if (s == "DX10") {
				if (a_bytes.size() < 148) {
					out.error = "damaged DDS header (DX10)";
					return out;
				}
				out.format = DxgiName(U32(a_bytes, 128));
			} else if (s == "DXT1") {
				out.format = "BC1 (DXT1)";
			} else if (s == "DXT3") {
				out.format = "BC2 (DXT3)";
			} else if (s == "DXT5") {
				out.format = "BC3 (DXT5)";
			} else if (s == "ATI1" || s == "BC4U") {
				out.format = "BC4";
			} else if (s == "ATI2" || s == "BC5U") {
				out.format = "BC5";
			} else {
				out.format = "FourCC " + s;
			}
		} else {
			out.format = std::format("uncompressed {} bit", bits);
		}
		return out;
	}
}
