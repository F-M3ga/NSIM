#pragma once

#include "Pure.h"

// Reads the inventory of a Skyrim SE .nif (version 20.2.0.7, bsver 83..129): shapes, vertex counts, bones,
// shader type + flags, texture paths and extra data (SMP xml, BODYTRI, XPMSE version ...).
// No game dependency. Every read is bounds checked: a broken file gives an error text, never a crash.

namespace NSIM::Nif
{
	struct Shader
	{
		bool present{ false };
		bool lighting{ false };  // BSLightingShaderProperty
		bool effect{ false };    // BSEffectShaderProperty
		std::uint32_t type{ 0 };  // lighting shader type (1 env map, 4 face tint, 5 skin tint, 6 hair tint, 16 eye ...)
		std::uint32_t flags1{ 0 };
		std::uint32_t flags2{ 0 };
		std::array<std::string, 9> textures;  // lighting: texture set slots 0..8 (as stored, not normalised)
		std::string effectTexture;            // effect: source texture

		bool ModelSpaceNormals() const { return (flags1 & (1u << 12)) != 0; }
		bool Skinned() const { return (flags1 & (1u << 1)) != 0; }
	};

	struct Shape
	{
		std::string name;
		std::string type;  // BSTriShape, BSDynamicTriShape, NiTriShape ...
		int vertices{ -1 };
		bool skinned{ false };
		std::vector<std::string> bones;
		Shader shader;
	};

	struct File
	{
		std::string error;  // empty = read fine
		int bsver{ 0 };     // 100 = Skyrim SE, 83 = old Skyrim (LE) format
		bool Legacy() const { return bsver > 0 && bsver < 100; }
		std::vector<Shape> shapes;
		std::vector<std::string> nodes;  // names of every node block (bones of a skeleton, attach nodes ...)
		std::vector<std::pair<std::string, std::string>> strings;  // NiStringExtraData name -> value
		std::vector<std::pair<std::string, float>> numbers;        // NiFloatExtraData / NiIntegerExtraData

		const Shape* FindShape(std::string_view a_name) const;
		std::string String(std::string_view a_name) const;  // first NiStringExtraData with that name ("" = none)
		std::optional<float> Number(std::string_view a_name) const;
		bool HasNode(std::string_view a_name) const;
		std::string SmpXml() const { return String("HDT Skinned Mesh Physics Object"); }
		std::string BodyTri() const { return String("BODYTRI"); }
		int TotalVertices() const;
	};

	File Read(const Bytes& a_bytes);
}
