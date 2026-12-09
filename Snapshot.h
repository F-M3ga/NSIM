#pragma once

#include "Pure.h"

// What NSIM captured from one actor in the game (Collect.cpp, game thread). Plain data, no game pointers,
// so the analysis can run on a worker thread and in unit tests.

namespace NSIM
{
	// A record and every plugin that touches it.
	struct Rec
	{
		std::string label;     // display name or editor id
		std::string editorId;
		std::uint32_t formId{ 0 };
		std::vector<std::string> plugins;  // origin first, winner last

		bool Valid() const { return formId != 0; }
		std::string Origin() const { return plugins.empty() ? std::string{} : plugins.front(); }
		std::string Winner() const { return plugins.empty() ? std::string{} : plugins.back(); }
		std::string Chain() const;  // "Skyrim.esm > USSEP.esp > JK's Whiterun.esp (winner)"
		std::string Id() const;     // "Name [00012345]"
	};

	using Textures = std::array<std::string, 9>;
	const char* TextureSlotName(std::size_t a_slot);  // "diffuse", "normal", ...

	// One shape as it is loaded in the game right now.
	struct LiveShape
	{
		std::string name;
		std::string type;
		int vertices{ -1 };
		bool skinned{ false };
		bool culled{ false };   // hidden (for example a body part under armor)
		bool lighting{ false };
		bool effect{ false };
		std::uint32_t shaderFeature{ 0 };  // lighting material feature (4 facegen, 5 skin tint, 6 hair tint, 16 eye ...)
		bool modelSpaceNormals{ false };
		Textures textures;
		std::string effectTexture;
	};

	struct HeadPartRec
	{
		Rec rec;
		int type{ 0 };  // 0 misc, 1 face, 2 eyes, 3 hair, 4 facial hair, 5 scar, 6 brows
		bool extraPart{ false };
		bool fromRace{ false };  // race default (the NPC has none of this type)
		std::string model;
		Rec textureSet;
		Textures textures;
		std::vector<std::string> tris;   // race / chargen / default morph .tri
		Rec color;                       // CNAM
	};
	const char* HeadPartTypeName(int a_type);

	struct ArmaRec
	{
		Rec armo;
		Rec arma;
		std::uint32_t armoSlots{ 0 };  // bit 0 = slot 30
		std::uint32_t armaSlots{ 0 };
		std::string model;             // third person model for the actor's sex (as stored, below meshes\)
		bool weightSlider{ false };    // ARMA "weight slider enabled" for this sex: the game blends model_0 and model_1
		bool raceOk{ true };
		Rec skinTexture;               // NAM0/NAM1 skin texture set
		Textures skinTextures;
		std::vector<std::pair<std::string, std::string>> swaps;  // alternate textures: shape name -> diffuse
	};
	std::string SlotList(std::uint32_t a_mask);  // "32, 34"

	// A live piece of 3D (one biped object or one head part or one overlay) with its records.
	struct Piece
	{
		enum class Kind
		{
			Skin,      // body / hands / feet / skin addons (genitals ...)
			Worn,      // armor and clothing
			Overlay,   // RaceMenu overlay shapes
			Other
		};
		Kind kind{ Kind::Other };
		std::string label;
		int slot{ -1 };  // 30..61
		ArmaRec rec;
		std::vector<LiveShape> shapes;
		std::vector<std::pair<std::string, std::string>> rootStrings;  // extra data on the attached root
	};

	struct TintLayer
	{
		int index{ 0 };
		std::string kind;  // "Lip color", "Eyeliner", ...
		std::string texture;
		std::array<std::uint8_t, 3> rgb{};
		float value{ 0 };
	};

	struct Morph
	{
		std::string morph;  // morph name ("Breasts")
		std::string key;    // who set it ("OBody", "RSMPlugin", ...)
		float value{ 0 };
	};

	struct Snapshot
	{
		bool ok{ false };
		std::string error;
		std::string time;

		// who
		std::string name;
		std::uint32_t refId{ 0 };
		bool isPlayer{ false };
		bool unique{ false };
		bool female{ false };
		float weight{ 0 };  // 0..100
		float height{ 1 };
		Rec base;           // NPC record that this reference uses
		Rec faceNpc;        // record that supplies the face (template traits)
		Rec race;
		Rec skin;           // skin armor (WNAM or race)
		std::string skinFrom;

		// face
		std::string facePlugin;      // origin plugin of the face record (FaceGen folder name)
		std::uint32_t faceLocalId{ 0 };
		std::vector<HeadPartRec> headParts;
		Rec hairColor;
		bool hasHairColor{ false };
		std::array<std::uint8_t, 3> hairRgb{};
		std::array<std::uint8_t, 3> skinTone{};
		std::vector<TintLayer> tints;
		bool hasFaceNode{ false };
		std::vector<LiveShape> faceShapes;  // live head (face node children)

		// body, skin, worn
		std::vector<Piece> pieces;
		std::vector<ArmaRec> skinArmas;  // every ARMA of the skin armor (records, also the ones not used)
		Rec outfit;
		std::vector<Rec> outfitItems;
		std::vector<Rec> wornItems;
		std::vector<std::string> noAddonForRace;  // worn armor without any armor addon for this race

		// skeleton
		std::string skeletonModel;
		std::vector<std::pair<std::string, std::string>> skeletonStrings;
		std::vector<std::pair<std::string, float>> skeletonNumbers;
		std::unordered_set<std::string> nodes;  // lower case names of every node in the actor's 3D

		// runtime / environment
		std::vector<Morph> morphs;
		bool skeeReadable{ false };
		bool cbpcLoaded{ false };
		bool smpLoaded{ false };
		bool raceMenuLoaded{ false };
		std::vector<std::string> notes;

		const Piece* SkinPiece(int a_slot) const;
		bool HasNode(const std::string& a_name) const { return nodes.contains(NodeKey(a_name)); }
		// Node name as NSIM compares it: lower case; Faster HDT-SMP renames the bones an outfit brings
		// ("hdtSSEPhysics_AutoRename_Armor_00000002 Bunny_Bone01") - those count under their own name.
		static std::string NodeKey(const std::string& a_name);
		void AddNode(const std::string& a_name);
	};
}
