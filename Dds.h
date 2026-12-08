#pragma once

#include "Pure.h"

// DDS header (first 148 bytes): size, mipmaps and compression format. No game dependency.
namespace NSIM::Dds
{
	struct Info
	{
		std::string error;  // empty = fine
		std::uint32_t width{ 0 };
		std::uint32_t height{ 0 };
		std::uint32_t mips{ 0 };
		std::string format;  // "BC7", "BC3 (DXT5)", "BC1 (DXT1)", "RGBA 32 bit" ...
		bool cubemap{ false };

		bool Ok() const { return error.empty(); }
		std::string Describe() const;  // "2048x2048 BC7, 12 mipmaps"
		std::uint32_t FullMipCount() const;  // what a complete mip chain would have
	};

	Info Read(const Bytes& a_bytes);
}
