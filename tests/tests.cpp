// Unit tests for the game-independent part of NSIM. Linux: see run_tests.sh
#include "../Analyze.h"
#include "../Bsa.h"
#include "../Dds.h"
#include "../Mo2.h"
#include "../Nif.h"
#include "../Physics.h"
#include "../Report.h"

#include "lz4frame.h"

#include <iostream>
#include <random>

using namespace NSIM;
namespace fs = std::filesystem;

static int g_fail = 0;
#define CHECK(x)                                                                 \
	do {                                                                         \
		if (!(x)) {                                                              \
			std::cerr << "FAIL " << __LINE__ << ": " #x << "\n";               \
			++g_fail;                                                            \
		}                                                                        \
	} while (0)

static Bytes ReadAll(const fs::path& p)
{
	std::ifstream f(p, std::ios::binary);
	return Bytes((std::istreambuf_iterator<char>(f)), {});
}
static void WriteAll(const fs::path& p, const Bytes& b)
{
	fs::create_directories(p.parent_path());
	std::ofstream f(p, std::ios::binary);
	f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
static void WriteText(const fs::path& p, const std::string& s) { WriteAll(p, Bytes(s.begin(), s.end())); }

static Bytes MakeDds(std::uint32_t w, std::uint32_t h, std::uint32_t mips, const char* fourcc)
{
	Bytes b(128 + 64, 0);
	std::memcpy(b.data(), "DDS ", 4);
	auto put = [&](std::size_t o, std::uint32_t v) { std::memcpy(b.data() + o, &v, 4); };
	put(4, 124);
	put(8, 0x1007 | (mips > 1 ? 0x20000 : 0));
	put(12, h);
	put(16, w);
	put(28, mips);
	put(76, 32);
	put(80, 0x4);
	std::memcpy(b.data() + 84, fourcc, 4);
	return b;
}

// Minimal BSA v105 writer (one folder per path folder), LZ4 compressed when a_compress.
static void MakeBsa(const fs::path& a_path, const std::vector<std::pair<std::string, Bytes>>& a_files, bool a_compress)
{
	std::map<std::string, std::vector<std::pair<std::string, const Bytes*>>> folders;
	for (auto& [p, data] : a_files) {
		auto n = NormPath(p);
		auto pos = n.find_last_of('\\');
		folders[n.substr(0, pos)].push_back({ n.substr(pos + 1), &data });
	}
	std::uint32_t folderNamesLen = 0, fileNamesLen = 0;
	for (auto& [f, files] : folders) {
		folderNamesLen += static_cast<std::uint32_t>(f.size() + 1);
		for (auto& fl : files) {
			fileNamesLen += static_cast<std::uint32_t>(fl.first.size() + 1);
		}
	}
	Bytes out;
	auto u32 = [&](std::uint32_t v) { out.insert(out.end(), reinterpret_cast<std::uint8_t*>(&v), reinterpret_cast<std::uint8_t*>(&v) + 4); };
	auto u64 = [&](std::uint64_t v) { out.insert(out.end(), reinterpret_cast<std::uint8_t*>(&v), reinterpret_cast<std::uint8_t*>(&v) + 8); };
	out.insert(out.end(), { 'B', 'S', 'A', 0 });
	u32(105);
	u32(36);
	u32(0x1 | 0x2 | (a_compress ? 0x4 : 0));
	u32(static_cast<std::uint32_t>(folders.size()));
	u32(static_cast<std::uint32_t>(a_files.size()));
	u32(folderNamesLen);
	u32(fileNamesLen);
	u32(0);
	for (auto& [f, files] : folders) {
		u64(0);
		u32(static_cast<std::uint32_t>(files.size()));
		u32(0);
		u64(0);
	}
	std::vector<std::size_t> sizePos;
	for (auto& [f, files] : folders) {
		out.push_back(static_cast<std::uint8_t>(f.size() + 1));
		out.insert(out.end(), f.begin(), f.end());
		out.push_back(0);
		for (auto& fl : files) {
			u64(0);
			sizePos.push_back(out.size());
			u32(0);
			u32(0);
		}
	}
	for (auto& [f, files] : folders) {
		for (auto& fl : files) {
			out.insert(out.end(), fl.first.begin(), fl.first.end());
			out.push_back(0);
		}
	}
	std::size_t i = 0;
	for (auto& [f, files] : folders) {
		for (auto& fl : files) {
			const auto& data = *fl.second;
			Bytes stored;
			if (a_compress) {
				const auto bound = LZ4F_compressFrameBound(data.size(), nullptr);
				stored.resize(4 + bound);
				const std::uint32_t orig = static_cast<std::uint32_t>(data.size());
				std::memcpy(stored.data(), &orig, 4);
				const auto n = LZ4F_compressFrame(stored.data() + 4, bound, data.data(), data.size(), nullptr);
				stored.resize(4 + n);
			} else {
				stored = data;
			}
			const std::uint32_t off = static_cast<std::uint32_t>(out.size());
			const std::uint32_t sz = static_cast<std::uint32_t>(stored.size());
			std::memcpy(out.data() + sizePos[i], &sz, 4);
			std::memcpy(out.data() + sizePos[i] + 4, &off, 4);
			out.insert(out.end(), stored.begin(), stored.end());
			++i;
		}
	}
	WriteAll(a_path, out);
}

static Rec R(const std::string& label, std::uint32_t id, std::vector<std::string> plugins, const std::string& edid = {})
{
	Rec r;
	r.label = label;
	r.editorId = edid.empty() ? label : edid;
	r.formId = id;
	r.plugins = std::move(plugins);
	return r;
}

static bool HasRule(const Result& r, const std::string& rule, Sev atLeast = Sev::Info)
{
	for (auto& f : r.all) {
		if (f.rule == rule && f.sev >= atLeast) {
			return true;
		}
	}
	return false;
}

int main(int argc, char** argv)
{
	const fs::path nifly = argc > 1 ? fs::path(argv[1]) : fs::path("../../nifly/tests/input");
	const auto skinned = ReadAll(nifly / "TestNifFile_Skinned_SE.nif");
	const auto staticSE = ReadAll(nifly / "TestNifFile_Static_SE.nif");
	const auto legacy = ReadAll(nifly / "TestNifFile_Animated_LE.nif");
	CHECK(!skinned.empty() && !staticSE.empty() && !legacy.empty());

	// ---------------- text helpers
	CHECK(NormPath("Data/Textures//Actors\\X.DDS") == "textures\\actors\\x.dds");
	CHECK(WithRoot("Actors\\a.nif", "meshes") == "meshes\\actors\\a.nif");
	CHECK(WithRoot("meshes\\Actors\\a.nif", "meshes") == "meshes\\actors\\a.nif");
	CHECK(IContains("Hello World", "o w"));

	// ---------------- nif
	{
		auto n = Nif::Read(skinned);
		CHECK(n.error.empty());
		CHECK(n.shapes.size() == 2);
		CHECK(n.shapes[0].skinned && n.shapes[0].bones.size() == 2);
		CHECK(n.shapes[0].shader.lighting);
		CHECK(n.shapes[0].shader.textures[0] == "textures\\white.dds");
		CHECK(!n.Legacy());
		auto l = Nif::Read(legacy);
		CHECK(l.error.empty() && l.Legacy());
		// fuzz: random corruption and truncation must never crash (ASAN / UBSAN)
		std::mt19937 rng(7);
		for (int i = 0; i < 3000; ++i) {
			Bytes b = (i % 2) ? skinned : legacy;
			const int edits = 1 + static_cast<int>(rng() % 20);
			for (int k = 0; k < edits; ++k) {
				b[rng() % b.size()] = static_cast<std::uint8_t>(rng());
			}
			if (i % 3 == 0) {
				b.resize(rng() % b.size());
			}
			(void)Nif::Read(b);
		}
	}

	// ---------------- dds
	{
		auto d = Dds::Read(MakeDds(2048, 2048, 12, "DXT5"));
		CHECK(d.Ok() && d.width == 2048 && d.mips == 12 && d.format == "BC3 (DXT5)");
		CHECK(d.FullMipCount() == 12);
		auto e = Dds::Read(Bytes{ 1, 2, 3 });
		CHECK(!e.Ok());
	}

	// ---------------- smp xml + cbpc
	{
		auto x = Phys::ReadSmpXml(R"(<?xml version="1.0"?><system><bone name="NPC L Breast"/><bone name='Hair01'>
			<per-triangle-shape name="BaseShape"></per-triangle-shape><per-vertex-shape name="Body"/></system>)");
		CHECK(x.error.empty() && x.bones.size() == 2 && x.shapes.size() == 2);
		CHECK(!Phys::ReadSmpXml("<foo/>").error.empty());
		// moving bones: mass > 0 from the bone, its template or the current <bone-default>
		auto m = Phys::ReadSmpXml(R"(<system>
			<bone-default><mass>0</mass></bone-default>
			<bone name="NPC Spine2 [Spn2]"/>
			<bone-default name="soft"><mass>2.5</mass></bone-default>
			<bone name="Skirt01" template="soft"/>
			<bone name="Skirt02"><mass>1</mass></bone>
			<bone-default><mass>3</mass></bone-default>
			<bone name="Hair01"></bone>
			<bone name="Anchor"><mass>0</mass></bone>
			</system>)");
		CHECK(m.bones.size() == 5 && m.moving.size() == 3);
		CHECK(m.moving.contains("skirt01") && m.moving.contains("skirt02") && m.moving.contains("hair01"));
		CHECK(!m.moving.contains("npc spine2 [spn2]") && !m.moving.contains("anchor"));
		// UTF-16 LE with BOM, and UTF-8 with BOM
		const std::string plain = "<system><bone name=\"A\"><mass>1</mass></bone></system>";
		Bytes u16{ 0xFF, 0xFE };
		for (char ch : plain) {
			u16.push_back(static_cast<std::uint8_t>(ch));
			u16.push_back(0);
		}
		auto w = Phys::ReadSmpXml(Phys::TextFromBytes(u16));
		CHECK(w.error.empty() && w.bones.size() == 1 && w.moving.contains("a"));
		Bytes u8{ 0xEF, 0xBB, 0xBF };
		u8.insert(u8.end(), plain.begin(), plain.end());
		CHECK(Phys::TextFromBytes(u8) == plain);
		// FSMP renames outfit bones on the skeleton: still the same bone
		Snapshot ns;
		ns.AddNode("hdtSSEPhysics_AutoRename_Armor_00000805 Skirt01");
		ns.AddNode("NPC L Breast");
		CHECK(ns.HasNode("skirt01") && ns.HasNode("Skirt01") && ns.HasNode("npc l breast") && !ns.HasNode("Skirt02"));
		// body groups
		CHECK(BodyGroup("3BA") == BodyGroup("CBBE") && BodyGroup("BHUNP") == BodyGroup("UNP") && BodyGroup("UNP") != BodyGroup("CBBE"));
		std::map<std::string, std::string> files{
			{ "skse\\plugins\\cbpcmasterconfig.txt", "[ConfigMap]\nNPC L Breast=Breast\nNPC R Breast = Breast # c\n[Other]\nx=y\n" },
			{ "skse\\plugins\\cbpcollisionconfig.txt", "[AffectedNodes]\nNPC L Breast\n[ColliderNodes]\nNPC L Hand [LHnd]\n" },
		};
		std::vector<std::string> names;
		for (auto& [k, v] : files) {
			names.push_back(k);
		}
		auto cb = Phys::ReadCbpc(names, [&](const std::string& p, std::string& out) {
			out = files[p];
			return true;
		});
		CHECK(cb.found && cb.bounceNodes.size() == 2 && cb.bounceNodes.contains("npc l breast"));
		CHECK(cb.affected.contains("npc l breast") && cb.colliders.size() == 1);
	}

	// ---------------- lz4 + bsa
	const fs::path root = fs::temp_directory_path() / "nsim_test";
	fs::remove_all(root);
	{
		Bytes big(300000);
		for (std::size_t i = 0; i < big.size(); ++i) {
			big[i] = static_cast<std::uint8_t>((i * 7) % 13 + (i / 1000));
		}
		MakeBsa(root / "a.bsa", { { "textures\\x\\big.dds", big }, { "meshes\\y\\m.nif", skinned } }, true);
		Bsa::Archive a;
		CHECK(a.Open(root / "a.bsa"));
		CHECK(a.Count() == 2 && a.Contains("Textures\\X\\BIG.dds"));
		Bytes out;
		std::string err;
		CHECK(a.Read("textures\\x\\big.dds", out, err));
		CHECK(out == big);
		CHECK(a.Read("meshes\\y\\m.nif", out, err) && out == skinned);
		// corrupt archives must not crash
		auto raw = ReadAll(root / "a.bsa");
		std::mt19937 rng(3);
		for (int i = 0; i < 400; ++i) {
			Bytes b = raw;
			for (int k = 0; k < 8; ++k) {
				b[rng() % b.size()] = static_cast<std::uint8_t>(rng());
			}
			if (i % 4 == 0) {
				b.resize(rng() % b.size());
			}
			WriteAll(root / "bad.bsa", b);
			Bsa::Archive bad;
			if (bad.Open(root / "bad.bsa")) {
				Bytes o;
				std::string e;
				for (auto& p : bad.Paths()) {
					(void)bad.Read(p, o, e, 1u << 20);
				}
			}
		}
		// raw lz4 garbage
		for (int i = 0; i < 2000; ++i) {
			Bytes g(rng() % 200);
			for (auto& c : g) {
				c = static_cast<std::uint8_t>(rng());
			}
			if (g.size() > 4) {
				const std::uint32_t m = 0x184D2204u;
				std::memcpy(g.data(), &m, 4);
				if (g.size() > 4) {
					g[4] = 0x40 | (g[4] & 0x3F);
				}
			}
			Bytes o;
			(void)Lz4::DecodeFrame(g.data(), g.size(), o, 1u << 16);
		}
	}

	// ---------------- MO2 instance + files
	const fs::path inst = root / "MO2";
	WriteText(inst / "ModOrganizer.ini", "[General]\ngamePath=@ByteArray(C:\\\\Games\\\\Skyrim)\nselected_profile=@ByteArray(Main)\n[Settings]\nmod_directory=%BASE_DIR%/mods\n");
	WriteText(inst / "profiles/Main/modlist.txt", "# comment\n+Patch\n+Skin Mod\n+Body Mod\n+NPC Overhaul\n+Old Hands\n+Old Skeleton\n+XPMSSE\n-Disabled Textures\n*DLC: Dawnguard\n");
	fs::create_directories(inst / "mods/Not In Profile");
	const auto mods = inst / "mods";
	// body: _0 and _1 from Body Mod (shapes match), hands only _1 (W1), feet _0/_1 with different shapes (W2)
	WriteAll(mods / "Body Mod/meshes/actors/character/character assets/femalebody_0.nif", skinned);
	WriteAll(mods / "Body Mod/meshes/actors/character/character assets/femalebody_1.nif", skinned);
	WriteAll(mods / "Old Hands/meshes/actors/character/character assets/femalehands_1.nif", skinned);
	WriteAll(mods / "Body Mod/meshes/actors/character/character assets/femalefeet_0.nif", skinned);
	WriteAll(mods / "Body Mod/meshes/actors/character/character assets/femalefeet_1.nif", legacy);
	// textures: white.dds from Skin Mod; gray.dds missing but in a disabled mod
	WriteAll(mods / "Skin Mod/textures/white.dds", MakeDds(4096, 4096, 13, "DXT1"));
	WriteAll(mods / "Patch/textures/white.dds", MakeDds(4096, 4096, 13, "DXT1"));
	WriteAll(mods / "Disabled Textures/textures/gray.dds", MakeDds(1024, 1024, 1, "DXT1"));
	// facegen from NPC Overhaul, plugin from Patch
	WriteAll(mods / "NPC Overhaul/meshes/actors/character/facegendata/facegeom/skyrim.esm/0001a696.nif", skinned);
	WriteText(mods / "NPC Overhaul/npcoverhaul.esp", "x");
	WriteText(mods / "Patch/patch.esp", "x");
	// head mesh = old LE mesh (F3 + M1)
	WriteAll(mods / "NPC Overhaul/meshes/actors/character/character assets/femalehead.nif", legacy);
	// skeleton: XPMSSE loses to Old Skeleton
	WriteAll(mods / "Old Skeleton/meshes/actors/character/character assets female/skeleton_female.nif", staticSE);
	WriteAll(mods / "XPMSSE/meshes/actors/character/character assets female/skeleton_female.nif", staticSE);
	// SPID file naming the NPC: winner in Patch, loser in NPC Overhaul; one SkyPatcher file naming the race only
	WriteText(mods / "Patch/test_distr.ini", "; comment TestNPC\nOutfit = 0x800~MyOutfits.esp|TestNPC\n");
	WriteText(mods / "NPC Overhaul/test_distr.ini", "Outfit = 0x801~Other.esp|TestNPC\n");
	WriteText(mods / "NPC Overhaul/other_distr.ini", "Spell = 0x123~Skyrim.esm|0x1A696~Skyrim.esm\n");
	WriteText(mods / "Body Mod/skse/plugins/skypatcher/race/body/x.ini", "filterByRaces=Skyrim.esm|NordRace:skin=...\n");
	WriteText(mods / "Body Mod/skse/plugins/skee64.ini", "[x]\n");
	// a bare number without its plugin, and the id with another plugin: must NOT count as naming this NPC
	WriteText(mods / "Patch/loose_distr.ini", "Spell = 0x1A696\nSpell = 0x1A696~Dawnguard.esm\nKeyword = Skyrim.esm|11A696\n");
	WriteText(root / "profile/plugins.txt", "*patch.esp\n");
	// archive in a mod
	MakeBsa(mods / "Skin Mod/skin mod.bsa", { { "textures\\eyes\\eye.dds", MakeDds(512, 512, 10, "DXT1") } }, true);

	auto setup = Mo2::Load(inst);
	CHECK(setup.found);
	CHECK(setup.profile == "Main");
	CHECK(setup.enabled.size() == 7 && setup.enabled.front() == "Patch");
	CHECK(std::find(setup.disabled.begin(), setup.disabled.end(), "Disabled Textures") != setup.disabled.end());
	CHECK(std::find(setup.disabled.begin(), setup.disabled.end(), "Not In Profile") != setup.disabled.end());
	CHECK(setup.gamePath == "C:\\Games\\Skyrim");

	Files::Config cfg;
	cfg.dataDir = root / "Data";  // empty real Data folder
	fs::create_directories(cfg.dataDir);
	cfg.dataDirIsVirtual = false;
	cfg.mo2 = setup;
	cfg.archives = { "skin mod.bsa" };
	cfg.archives[0] = mods / "Skin Mod/skin mod.bsa";
	cfg.knownPaths = { { "textures\\known\\", "Known Mod" } };
	cfg.outsideFiles = { { "MO2 profile 'Main'", root / "profile/plugins.txt" } };
	auto& files = Files::Get();
	files.Configure(cfg);
	{
		auto o = files.Find("Textures\\White.dds");
		CHECK(o.exists && o.loose && o.mod == "Patch" && o.losers.size() == 1 && o.losers[0] == "Skin Mod");
		auto g = files.Find("textures\\gray.dds");
		CHECK(!g.exists && g.disabled.size() == 1 && g.disabled[0] == "Disabled Textures");
		auto e = files.Find("textures\\eyes\\eye.dds");
		CHECK(e.exists && !e.loose && e.archive == "skin mod.bsa" && e.mod == "Skin Mod");
		auto k = files.Find("textures\\known\\a.dds");
		CHECK(!k.exists && k.known == "Known Mod");
		Bytes b;
		std::string err;
		CHECK(files.Read("textures\\eyes\\eye.dds", b, err) && Dds::Read(b).Ok());
	}

	// ---------------- snapshot -> analysis
	Snapshot s;
	s.ok = true;
	s.time = "12:00:00";
	s.name = "Test NPC";
	s.refId = 0x0001A697;
	s.female = true;
	s.weight = 50;
	s.base = R("Test NPC", 0x0001A696, { "Skyrim.esm", "patch.esp" }, "TestNPC");
	s.faceNpc = s.base;
	s.race = R("Nord", 0x13746, { "Skyrim.esm" }, "NordRace");
	s.facePlugin = "skyrim.esm";
	s.faceLocalId = 0x1A696;
	s.skin = R("Skin", 0xD64, { "Skyrim.esm" }, "SkinNaked");
	HeadPartRec face;
	face.rec = R("Head", 0x100, { "Skyrim.esm" }, "cylinder_1");
	face.type = 1;
	face.model = "Actors\\Character\\Character Assets\\FemaleHead.nif";
	face.tris = { "actors\\character\\character assets\\femalehead.tri" };
	HeadPartRec hair;
	hair.rec = R("Hair", 0x101, { "Skyrim.esm" }, "HairNotInFaceGen");
	hair.type = 3;
	hair.model = "hair\\nothere.nif";
	s.headParts = { face, hair };
	s.hasFaceNode = true;
	s.nodes = { "npc root [root]", "bone1" };  // the nif bones are named differently -> K1
	auto piece = [&](int slot, const std::string& label, const std::string& model, std::array<std::string, 2> tex) {
		Piece p;
		p.kind = Piece::Kind::Skin;
		p.slot = slot;
		p.label = label;
		p.rec.armo = s.skin;
		p.rec.arma = R(label + " addon", 0x200 + slot, { "Skyrim.esm" });
		p.rec.armoSlots = 1u << (slot - 30);
		p.rec.armaSlots = 1u << (slot - 30);
		p.rec.model = model;
		p.rec.weightSlider = true;
		LiveShape ls;
		ls.name = "cylinder_1";
		ls.type = "BSDynamicTriShape";
		ls.lighting = true;
		ls.vertices = 136;
		ls.textures[0] = tex[0];
		ls.textures[1] = tex[1];
		p.shapes.push_back(ls);
		return p;
	};
	s.pieces.push_back(piece(32, "Body", "actors\\character\\character assets\\femalebody_1.nif", { "textures\\white.dds", "textures\\white_n.dds" }));
	s.pieces.push_back(piece(33, "Hands", "actors\\character\\character assets\\femalehands_1.nif", { "textures\\gray.dds", "" }));
	s.pieces.push_back(piece(37, "Feet", "actors\\character\\character assets\\femalefeet_1.nif", { "textures\\eyes\\eye.dds", "" }));
	s.pieces[0].shapes[0].modelSpaceNormals = true;  // runtime flag only; the file wins
	s.skeletonModel = "Actors\\Character\\Character Assets Female\\skeleton_female.nif";
	s.morphs = { { "Breasts", "OBody", 0.5f } };
	s.skeeReadable = true;
	s.cbpcLoaded = true;

	// logging hook: level 3 writes every file lookup, level 1 does not
	std::vector<std::string> traced;
	SetTraceSink([&](int, const std::string& t) { traced.push_back(t); });
	SetTraceLevel(1);
	files.ClearCache();
	(void)files.Find("textures\\white.dds");
	CHECK(traced.empty());
	SetTraceLevel(3);
	files.ClearCache();
	AnalyzeOptions opt;
	auto r = Analyze(s, files, opt);
	bool sawLookup = false, sawSection = false, sawConfig = false;
	for (auto& t : traced) {
		sawLookup |= t.starts_with("lookup textures\\white.dds -> mod 'Patch'");
		sawSection |= t.starts_with("analysis section 'head'");
		sawConfig |= t.starts_with("config test_distr.ini names this character");
	}
	CHECK(sawLookup && sawSection && sawConfig);
	SetTraceLevel(1);
	SetTraceSink(nullptr);
	CHECK(r.ok);
	const auto text = Report::Text(r, true);
	std::cout << text << "\n";
	CHECK(HasRule(r, "F1", Sev::Error));  // hair in record but not in FaceGen
	CHECK(HasRule(r, "F3", Sev::Error));  // facegen head 136 verts vs LE head mesh 10
	CHECK(HasRule(r, "M1"));              // legacy mesh
	CHECK(HasRule(r, "M0", Sev::Error));  // hair mesh missing
	CHECK(HasRule(r, "F5"));              // tri missing
	CHECK(HasRule(r, "W1", Sev::Warn) && !HasRule(r, "W1", Sev::Error));  // hands _0 missing (weight slider on)
	CHECK(HasRule(r, "W2", Sev::Error));  // feet shapes differ
	CHECK(HasRule(r, "T1", Sev::Error));  // gray.dds missing
	CHECK(text.find("Disabled Textures") != std::string::npos);  // M1 hint
	CHECK(HasRule(r, "K1", Sev::Error));  // bones missing
	CHECK(HasRule(r, "S1") && !HasRule(r, "S1", Sev::Warn));  // feet diffuse from another mod: only a hint
	// every finding is listed once in the summary
	{
		std::set<std::string> keys;
		bool dup = false;
		for (auto& f : r.all) {
			dup |= !keys.insert(f.rule + "|" + f.text).second;
		}
		CHECK(!dup);
	}
	CHECK(text.find("Old Skeleton") != std::string::npos);
	CHECK(Report::FileStem(r) == "Test_NPC_0001A697");
	// asset list: every referenced file with its real location
	{
		const Asset* white = nullptr;
		const Asset* gray = nullptr;
		const Asset* eye = nullptr;
		bool plugin = false;
		for (auto& a : r.assets) {
			if (a.path == "textures\\white.dds") white = &a;
			if (a.path == "textures\\gray.dds") gray = &a;
			if (a.path == "textures\\eyes\\eye.dds") eye = &a;
			plugin |= a.kind == "Plugin" && a.path == "patch.esp";
		}
		CHECK(white && white->kind == "Texture" && white->origin.diskPath.find("Patch") != std::string::npos && white->origin.loserDisk.size() == 1);
		CHECK(white && !white->usedBy.empty());
		CHECK(gray && !gray->origin.exists && gray->origin.diskPath.empty());
		CHECK(eye && eye->origin.diskPath.find("skin mod.bsa > textures") != std::string::npos);
		CHECK(plugin);
		const Asset* distr = nullptr;
		const Asset* other = nullptr;
		const Asset* sky = nullptr;
		const Asset* bsa = nullptr;
		const Asset* skee = nullptr;
		const Asset* pluginsTxt = nullptr;
		for (auto& a : r.assets) {
			if (a.path == "test_distr.ini") distr = &a;
			if (a.path == "other_distr.ini") other = &a;
			if (a.path == "skse\\plugins\\skypatcher\\race\\body\\x.ini") sky = &a;
			if (a.path == "skin mod.bsa") bsa = &a;
			if (a.path == "skse\\plugins\\skee64.ini") skee = &a;
			if (a.path == "plugins.txt") pluginsTxt = &a;
		}
		CHECK(distr && distr->kind == "INI / config" && distr->origin.mod == "Patch" && distr->origin.loserDisk.size() == 1);
		CHECK(other);  // id + plugin match
		bool looseNamed = false;
		for (auto& a : r.assets) {
			looseNamed |= a.path == "loose_distr.ini";
		}
		CHECK(!looseNamed);
		CHECK(sky && sky->usedBy.size() == 1 && sky->usedBy[0] == "names its race");
		CHECK(bsa && bsa->kind == "Archive (BSA)" && bsa->origin.mod == "Skin Mod");
		CHECK(skee && skee->origin.exists);
		CHECK(pluginsTxt && pluginsTxt->kind == "Game INI / load order");
		CHECK(HasRule(r, "D1"));
		const auto tsv = Report::Assets(r, true);
		CHECK(tsv.find("Status\tType") == 0);
		CHECK(text.find("==== All files and assets") != std::string::npos);
	}
	CHECK(r.errors > 0);

	// weight slider off: the game uses only the named mesh -> no _0/_1 checks
	{
		auto s2 = s;
		for (auto& p : s2.pieces) {
			p.rec.weightSlider = false;
		}
		auto r2 = Analyze(s2, files, opt);
		CHECK(r2.ok && !HasRule(r2, "W1") && !HasRule(r2, "W2"));
	}
	// a piece that is not on the character right now is not judged for bones
	{
		auto s3 = s;
		for (auto& p : s3.pieces) {
			p.shapes.clear();
		}
		auto r3 = Analyze(s3, files, opt);
		bool bodyK1 = false;
		for (auto& f : r3.all) {
			bodyK1 |= f.rule == "K1" && f.sev == Sev::Error;
		}
		CHECK(r3.ok && !bodyK1);
	}

	// a clean actor: no errors
	Snapshot clean;
	clean.ok = true;
	clean.name = "Clean";
	clean.isPlayer = true;
	auto rc = Analyze(clean, files, opt);
	CHECK(rc.ok && rc.errors == 0);

	fs::remove_all(root);
	if (g_fail) {
		std::cerr << g_fail << " check(s) failed\n";
		return 1;
	}
	std::cerr << "all tests passed\n";
	return 0;
}
