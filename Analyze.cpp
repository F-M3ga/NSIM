#include "Analyze.h"

#include "Dds.h"
#include "Nif.h"
#include "Physics.h"

namespace NSIM
{
	// ------------------------------------------------------------------ small shared things
	std::string Rec::Chain() const
	{
		if (plugins.empty()) {
			return Valid() ? "(created in game, no plugin)" : "-";
		}
		std::string s;
		for (std::size_t i = 0; i < plugins.size(); ++i) {
			if (i) {
				s += " > ";
			}
			s += plugins[i];
		}
		if (plugins.size() > 1) {
			s += " (winner)";
		}
		return s;
	}

	std::string Rec::Id() const
	{
		if (!Valid()) {
			return "-";
		}
		return std::format("{} [{:08X}]", label.empty() ? editorId : label, formId);
	}

	const char* TextureSlotName(std::size_t a_slot)
	{
		static const char* names[] = { "diffuse", "normal", "subsurface / glow", "glow / detail", "height", "environment", "env mask / inner", "specular / backlight", "slot 8" };
		return a_slot < 9 ? names[a_slot] : "?";
	}

	const char* HeadPartTypeName(int a_type)
	{
		switch (a_type) {
		case 0: return "Misc (mouth, teeth ...)";
		case 1: return "Face";
		case 2: return "Eyes";
		case 3: return "Hair";
		case 4: return "Facial hair";
		case 5: return "Scar";
		case 6: return "Brows";
		default: return "Head part";
		}
	}

	std::string SlotList(std::uint32_t a_mask)
	{
		std::vector<std::string> out;
		for (int i = 0; i < 32; ++i) {
			if (a_mask & (1u << i)) {
				out.push_back(std::to_string(30 + i));
			}
		}
		return out.empty() ? std::string("none") : Join(out);
	}

	std::string Snapshot::NodeKey(const std::string& a_name)
	{
		auto l = Lower(Trim(a_name));
		if (l.starts_with("hdtssephysics_autorename_")) {
			if (const auto sp = l.find(' '); sp != std::string::npos) {
				l = Trim(l.substr(sp + 1));
			}
		}
		return l;
	}

	void Snapshot::AddNode(const std::string& a_name)
	{
		if (!a_name.empty()) {
			nodes.insert(NodeKey(a_name));
		}
	}

	const Piece* Snapshot::SkinPiece(int a_slot) const
	{
		for (auto& p : pieces) {
			if (p.kind == Piece::Kind::Skin && p.slot == a_slot) {
				return &p;
			}
		}
		return nullptr;
	}

	const char* SevName(Sev a_sev)
	{
		switch (a_sev) {
		case Sev::Ok: return "OK";
		case Sev::Info: return "note";
		case Sev::Warn: return "warning";
		case Sev::Error: return "problem";
		default: return "?";
		}
	}

	Sev Node::Worst() const
	{
		Sev w = Sev::Ok;
		for (auto& f : findings) {
			w = std::max(w, f.sev);
		}
		for (auto& c : children) {
			w = std::max(w, c.Worst());
		}
		return w;
	}

	int Node::Count(Sev a_sev) const
	{
		int n = 0;
		for (auto& f : findings) {
			n += f.sev == a_sev ? 1 : 0;
		}
		for (auto& c : children) {
			n += c.Count(a_sev);
		}
		return n;
	}

	std::string HeadFamily(const std::string& a_path)
	{
		const auto p = Lower(a_path);
		if (p.find("hph") != std::string::npos || p.find("highpoly") != std::string::npos || p.find("high poly") != std::string::npos) {
			return "High Poly Head";
		}
		if (p.find("character assets") != std::string::npos || p.find("actors\\character\\") != std::string::npos) {
			return "vanilla";
		}
		return {};
	}

	std::string BodyFamily(const std::string& a_path, const std::vector<std::string>& a_shapeNames, const std::vector<std::string>& a_bones)
	{
		std::string hay = Lower(a_path);
		for (auto& n : a_shapeNames) {
			hay += "|" + Lower(n);
		}
		struct K
		{
			const char* key;
			const char* family;
		};
		static const K keys[] = {
			{ "3ba", "3BA" }, { "bhunp", "BHUNP" }, { "himbo", "HIMBO" }, { "tng", "TNG" }, { "schlong", "SOS" },
			{ "cbbe", "CBBE" }, { "uunp", "UNP" }, { "unp", "UNP" },
		};
		for (auto& k : keys) {
			if (hay.find(k.key) != std::string::npos) {
				return k.family;
			}
		}
		bool breast01 = false, belly = false, butt = false;
		for (auto& b : a_bones) {
			const auto l = Lower(b);
			breast01 |= l == "l breast01" || l == "npc l breast01";
			belly |= l == "npc belly" || l == "hdt belly";
			butt |= l == "npc l butt";
		}
		if (breast01 && butt && belly) {
			return "3BA";
		}
		if (hay.find("femalebody_") != std::string::npos || hay.find("malebody_") != std::string::npos) {
			return breast01 ? "CBBE" : "";
		}
		return {};
	}

	// body types whose meshes fit together (3BA is a CBBE body, BHUNP / UUNP are UNP bodies)
	std::string BodyGroup(const std::string& a_family)
	{
		if (a_family == "CBBE" || a_family == "3BA") {
			return "CBBE";
		}
		if (a_family == "UNP" || a_family == "BHUNP") {
			return "UNP";
		}
		if (a_family == "SOS" || a_family == "TNG") {
			return "SOS";
		}
		return a_family;
	}

	std::string AssetKind(const std::string& a_path)
	{
		const auto p = Lower(a_path);
		const bool fg = p.find("facegendata") != std::string::npos;
		if (p.ends_with(".nif")) {
			return fg ? "FaceGen mesh" : p.find("skeleton") != std::string::npos ? "Skeleton" : "Mesh";
		}
		if (p.ends_with(".dds")) {
			return fg ? "FaceGen tint" : "Texture";
		}
		if (p.ends_with(".tri")) {
			return "Morph (.tri)";
		}
		if (p.ends_with(".xml")) {
			return p.find("hdtskinnedmeshconfigs\\configs.xml") != std::string::npos ? "INI / config" : "Physics (SMP xml)";
		}
		if (p.ends_with(".esp") || p.ends_with(".esm") || p.ends_with(".esl")) {
			return "Plugin";
		}
		if (p.ends_with(".bsa")) {
			return "Archive (BSA)";
		}
		if (p.ends_with(".txt") || p.ends_with(".ini") || p.ends_with(".json") || p.ends_with(".toml") || p.ends_with(".yaml")) {
			return "INI / config";
		}
		return "Other";
	}

	// ------------------------------------------------------------------ the analysis
	namespace
	{
		std::string Rgb(const std::array<std::uint8_t, 3>& c) { return std::format("#{:02X}{:02X}{:02X}", c[0], c[1], c[2]); }

		bool IsMsnName(const std::string& a_path)
		{
			const auto p = Lower(a_path);
			return p.ends_with("_msn.dds");
		}

		bool IsTangentNormalName(const std::string& a_path)
		{
			const auto p = Lower(a_path);
			return p.ends_with("_n.dds") && !p.ends_with("_msn.dds");
		}

		// "x_0.nif" <-> "x_1.nif"; empty when the path has no weight suffix
		std::string OtherWeight(const std::string& a_path, bool* a_isHigh = nullptr)
		{
			const auto l = Lower(a_path);
			if (l.ends_with("_0.nif") || l.ends_with("_1.nif")) {
				auto s = a_path;
				const bool high = l.ends_with("_1.nif");
				s[s.size() - 5] = high ? '0' : '1';
				if (a_isHigh) {
					*a_isHigh = high;
				}
				return s;
			}
			return {};
		}

		std::string SourceKey(const Origin& o)
		{
			if (!o.exists) {
				return {};
			}
			return !o.mod.empty() ? o.mod : o.loose ? "Data folder" : o.archive;
		}

		// "NPC R Thigh [LThg]" -> the two names it was probably meant to be ("NPC R Thigh [RThg]", "NPC L Thigh [LThg]")
		std::vector<std::string> SwappedSide(const std::string& a_name)
		{
			const auto open = a_name.find('[');
			if (open == std::string::npos || open + 1 >= a_name.size()) {
				return {};
			}
			const char code = a_name[open + 1];
			if (code != 'L' && code != 'R') {
				return {};
			}
			const auto head = a_name.substr(0, open);
			std::size_t side = std::string::npos;
			for (std::size_t i = 0; i < head.size(); ++i) {
				const char ch = head[i];
				if ((ch == 'L' || ch == 'R') && (i == 0 || head[i - 1] == ' ') && (i + 1 >= head.size() || head[i + 1] == ' ')) {
					side = i;
					break;
				}
			}
			if (side == std::string::npos || head[side] == code) {
				return {};
			}
			auto a = a_name;
			a[open + 1] = head[side];  // bracket follows the name
			auto b = a_name;
			b[side] = code;  // name follows the bracket
			return { a, b };
		}

		void Add(Node& a_node, const char* a_rule, Sev a_sev, std::string a_text, std::string a_fix = {})
		{
			a_node.findings.push_back({ a_rule, a_sev, std::move(a_text), std::move(a_fix), {} });
		}

		class Ctx
		{
		public:
			Ctx(const Snapshot& a_s, Files& a_f, const AnalyzeOptions& a_o) :
				s(a_s), f(a_f), opt(a_o) {}

			const Snapshot& s;
			Files& f;
			const AnalyzeOptions& opt;

			// every file lookup also lands in the asset list, with the part that uses it
			std::string where;
			std::map<std::string, Asset> assets;
			std::set<std::string> noMipsReported;  // T5 once per texture file

			Origin Org(const std::string& a_path)
			{
				auto o = f.Find(a_path);
				if (!o.path.empty()) {
					auto& a = assets[o.path];
					if (a.path.empty()) {
						a.path = o.path;
						a.kind = AssetKind(o.path);
						a.origin = o;
					}
					if (!where.empty() && std::find(a.usedBy.begin(), a.usedBy.end(), where) == a.usedBy.end()) {
						a.usedBy.push_back(where);
					}
				}
				return o;
			}

			const Nif::File* NifOf(const std::string& a_meshPath)
			{
				if (!opt.compareDisk) {
					return nullptr;
				}
				const auto p = WithRoot(a_meshPath, "meshes");
				if (p.empty()) {
					return nullptr;
				}
				auto it = nifs.find(p);
				if (it == nifs.end()) {
					Nif::File n;
					Bytes b;
					std::string err;
					if (!f.Read(p, b, err, opt.maxNifBytes)) {
						n.error = err;
					} else {
						n = Nif::Read(b);
					}
					it = nifs.emplace(p, std::move(n)).first;
				}
				return &it->second;
			}

			Dds::Info DdsOf(const std::string& a_texPath)
			{
				const auto p = WithRoot(a_texPath, "textures");
				if (auto it = dds.find(p); it != dds.end()) {
					return it->second;
				}
				Dds::Info info;
				Bytes b;
				std::string err;
				if (!opt.readTextures) {
					info.error = "not read (texture checks are off)";
				} else if (!f.ReadHead(p, b, err, 256)) {
					info.error = err;
				} else {
					info = Dds::Read(b);
				}
				dds.emplace(p, info);
				return info;
			}

			const Phys::Cbpc& Cbpc()
			{
				if (!cbpcRead) {
					cbpcRead = true;
					auto files = f.ListLoose("skse\\plugins", "cbp", ".txt");
					const auto saved = where;
					where = "Physics (CBPC config)";
					for (auto& file : files) {
						Org(file);
					}
					where = saved;
					cbpc = Phys::ReadCbpc(files, [&](const std::string& a_path, std::string& a_out) {
						Bytes b;
						std::string err;
						if (!f.Read(a_path, b, err, 8u << 20)) {
							return false;
						}
						a_out.assign(b.begin(), b.end());
						return true;
					});
				}
				return cbpc;
			}

			std::string ModOfPlugin(const std::string& a_plugin)
			{
				if (a_plugin.empty()) {
					return {};
				}
				const auto o = f.Find(a_plugin);  // not an asset lookup: plugins are listed with their records
				return o.exists ? SourceKey(o) : std::string{};
			}

			// Adds a finding for a missing file with the "where could it come from" hint.
			void Missing(Node& a_node, const Origin& a_o, const char* a_rule, Sev a_sev, const std::string& a_what, const std::string& a_see)
			{
				Finding fd;
				fd.rule = a_rule;
				fd.sev = a_sev;
				fd.text = a_what + " is missing: " + a_o.path + ". " + a_see;
				if (!a_o.disabled.empty()) {
					fd.fix = "It is in the switched-off MO2 mod '" + a_o.disabled.front() + "'" +
					         (a_o.disabled.size() > 1 ? " (also: " + Join(std::vector<std::string>(a_o.disabled.begin() + 1, a_o.disabled.end())) + ")" : "") +
					         " - enable that mod (or the mod that should supply it).";
				} else if (!a_o.known.empty()) {
					fd.fix = "This file usually comes from '" + a_o.known + "' - install or enable it.";
				} else {
					fd.fix = "Install the mod that supplies this file, or remove the mod that points to it.";
				}
				a_node.findings.push_back(std::move(fd));
			}

			// "key: path - source" line + missing check. Returns the origin.
			Origin FileLine(Node& a_node, const std::string& a_key, const std::string& a_path, bool a_advanced = false)
			{
				const auto o = Org(a_path);
				Line l;
				l.key = a_key;
				l.value = o.path + "  -  " + o.Long();
				if (!o.disabled.empty() && !o.exists) {
					l.value += "  (in switched-off mod: " + Join(o.disabled) + ")";
				}
				l.advanced = a_advanced;
				l.sev = o.exists ? Sev::Ok : Sev::Error;
				a_node.lines.push_back(std::move(l));
				return o;
			}

			static void Info(Node& a_node, std::string a_key, std::string a_value, bool a_advanced = false, Sev a_sev = Sev::Ok)
			{
				a_node.lines.push_back({ std::move(a_key), std::move(a_value), a_advanced, a_sev });
			}

			static void RecLine(Node& a_node, const std::string& a_key, const Rec& a_rec)
			{
				if (!a_rec.Valid()) {
					return;
				}
				Info(a_node, a_key, a_rec.Id());
				Info(a_node, a_key + " plugins", a_rec.Chain(), true);
			}

			// ---- texture checks for one texture set (one shape). Returns the origins of diffuse/normal.
			struct TexResult
			{
				Origin diffuse, normal;
				Dds::Info diffuseInfo, normalInfo;
			};

			TexResult TextureSet(Node& a_node, const std::string& a_shape, const Textures& a_tex, bool a_hasMsnFlag, bool a_checkFlag, const char* a_seeMissing)
			{
				TexResult r;
				for (std::size_t i = 0; i < a_tex.size(); ++i) {
					if (Trim(a_tex[i]).empty()) {
						continue;
					}
					const auto key = std::format("{} {}", a_shape, TextureSlotName(i));
					const auto o = FileLine(a_node, key, WithRoot(a_tex[i], "textures"), i >= 2);
					if (!o.exists) {
						// diffuse missing = purple; a missing normal map gives flat lighting; the other slots fall back to defaults
						Missing(a_node, o, "T1", i == 0 ? Sev::Error : i == 1 ? Sev::Warn : Sev::Info, std::format("Texture ({}) of '{}'", TextureSlotName(i), a_shape),
							i == 0 ? a_seeMissing : i == 1 ? "Lighting looks flat (no surface detail)." : "That extra layer (shine / glow / subsurface) is skipped by the game.");
						continue;
					}
					if (i <= 1) {
						auto info = DdsOf(a_tex[i]);
						if (info.Ok()) {
							a_node.lines.push_back({ key + " format", info.Describe(), true, Sev::Ok });
							if (info.mips <= 1 && std::max(info.width, info.height) >= 256 && noMipsReported.insert(o.path).second) {
								Add(a_node, "T5", Sev::Warn, std::format("'{}' ({}) has no mipmaps: it shimmers / looks grainy at a distance and renders slower.", FileNameOf(o.path), TextureSlotName(i)),
									"Re-save the texture with mipmaps (for example with Cathedral Assets Optimizer).");
							}
						} else if (opt.readTextures) {
							Add(a_node, "T1", Sev::Info, std::format("NSIM could not read '{}': {}. The game may still load it; if this part looks wrong, reinstall the mod that supplies it.", FileNameOf(o.path), info.error));
						}
						(i == 0 ? r.diffuse : r.normal) = o;
						(i == 0 ? r.diffuseInfo : r.normalInfo) = info;
					}
				}
				// normal map type against the shader flag
				if (a_checkFlag && !Trim(a_tex[1]).empty()) {
					if (a_hasMsnFlag && IsTangentNormalName(a_tex[1])) {
						Add(a_node, "T2", Sev::Warn, std::format("'{}' uses model-space lighting, but its normal map is named like a tangent-space map ('{}', _n). If the skin looks blotchy or lit from the wrong side, this is the cause.", a_shape, FileNameOf(a_tex[1])),
							"Use the body/skin textures made for this mesh (an _msn normal map), or a mesh made for tangent-space normals.");
					} else if (!a_hasMsnFlag && IsMsnName(a_tex[1])) {
						Add(a_node, "T2", Sev::Warn, std::format("'{}' uses tangent-space lighting, but its normal map is named like a model-space map ('{}', _msn). If the lighting looks wrong (dark patches, wrong shine), this is the cause.", a_shape, FileNameOf(a_tex[1])),
							"The mesh and the texture do not belong together - use matching mesh and texture mods.");
					}
				}
				// diffuse + normal from different sources / sizes
				if (r.diffuse.exists && r.normal.exists) {
					const auto a = SourceKey(r.diffuse), b = SourceKey(r.normal);
					if (!a.empty() && !b.empty() && a != b) {
						Add(a_node, "T3", Sev::Info, std::format("'{}': the diffuse comes from '{}' but the normal map from '{}'. If they are from different texture mods, the details do not line up.", a_shape, a, b),
							"Usually fine when one mod is a patch of the other. Otherwise let one skin mod win both files.");
					}
					if (r.diffuseInfo.Ok() && r.normalInfo.Ok()) {
						const double ad = static_cast<double>(r.diffuseInfo.width) / std::max(1u, r.diffuseInfo.height);
						const double an = static_cast<double>(r.normalInfo.width) / std::max(1u, r.normalInfo.height);
						if (std::fabs(ad - an) > 0.01) {
							Add(a_node, "T3", Sev::Warn, std::format("'{}': diffuse ({}x{}) and normal map ({}x{}) have a different shape - they are not made for the same UV layout.", a_shape,
															  r.diffuseInfo.width, r.diffuseInfo.height, r.normalInfo.width, r.normalInfo.height),
								"Use diffuse and normal map from the same texture mod.");
						}
					}
				}
				return r;
			}

			// ---- one mesh of a piece: exists, _0/_1, read nif, compare loaded shapes, bones, SMP
			// a_weighted: body / armor mesh (false for head parts). a_weightSlider: the addon blends _0 and _1.
			// a_runtimeDiffuse: diffuse paths the records swap in at runtime (skin texture set, alternate textures).
			const Nif::File* Mesh(Node& a_node, const std::string& a_model, const std::vector<LiveShape>& a_live, const char* a_seeMissing, bool a_weighted = true,
				bool a_weightSlider = false, const std::set<std::string>& a_runtimeDiffuse = {})
			{
				if (Trim(a_model).empty()) {
					return nullptr;
				}
				const auto path = WithRoot(a_model, "meshes");
				const auto o = FileLine(a_node, "Mesh", path);
				if (!o.exists) {
					Missing(a_node, o, "M0", Sev::Error, "Mesh", a_seeMissing);
					return nullptr;
				}
				a_node.source = o.Short();
				// weight variants
				bool high = false;
				const auto other = a_weighted && a_weightSlider ? OtherWeight(path, &high) : std::string{};
				const Nif::File* otherNif = nullptr;
				if (!other.empty()) {
					const auto oo = FileLine(a_node, high ? "Mesh (weight 0)" : "Mesh (weight 100)", other, true);
					if (!oo.exists) {
						Missing(a_node, oo, "W1", Sev::Warn, std::string("The other weight version (") + (high ? "_0" : "_1") + ")",
							"The weight slider is on for this addon, so characters whose weight is not " + std::string(high ? "100" : "0") +
								" can show this part wrong: no weight change, gaps at neck / wrists, or not shown at all.");
					} else {
						otherNif = NifOf(other);
						if (SourceKey(o) != SourceKey(oo)) {
							Add(a_node, "W1", Sev::Info, std::format("_0 and _1 come from different mods ('{}' and '{}'). Fine if they were built together (a check of the shapes below finds real mismatches).", SourceKey(high ? oo : o), SourceKey(high ? o : oo)));
						}
					}
				}
				auto nif = NifOf(path);
				if (!nif) {
					return nullptr;
				}
				if (!nif->error.empty()) {
					Add(a_node, "M0", Sev::Error, std::format("The mesh '{}' cannot be read: {}.", FileNameOf(path), nif->error), "Reinstall the mod, or convert the mesh for Skyrim SE.");
					return nif;
				}
				if (nif->Legacy()) {
					bool skinned = false;
					for (auto& sh : nif->shapes) {
						skinned |= sh.skinned;
					}
					Add(a_node, "M1", a_weighted ? Sev::Warn : Sev::Info,
						std::format("'{}' is an old Skyrim (LE) mesh that was not converted for SE.{} If it shows fine in game, you can ignore this.", FileNameOf(path),
							skinned ? " LE meshes can be invisible, look broken or crash the game in SE." : ""),
						"Convert it with Cathedral Assets Optimizer, or use the SE version of the mod.");
				}
				Info(a_node, "Mesh content", std::format("{} shape(s), {} vertices{}", nif->shapes.size(), nif->TotalVertices(), nif->BodyTri().empty() ? "" : ", built with BodySlide morphs"), true);
				// _0 / _1 vertex counts
				if (otherNif && otherNif->error.empty()) {
					std::vector<std::string> onlyOne, differ;
					for (auto& sh : nif->shapes) {
						auto o2 = otherNif->FindShape(sh.name);
						if (!o2) {
							onlyOne.push_back(sh.name);
						} else if (o2->vertices != sh.vertices && sh.vertices > 0 && o2->vertices > 0) {
							differ.push_back(std::format("{} ({} vs {})", sh.name, sh.vertices, o2->vertices));
						}
					}
					for (auto& sh : otherNif->shapes) {
						if (!nif->FindShape(sh.name)) {
							onlyOne.push_back(sh.name);
						}
					}
					if (!differ.empty()) {
						Add(a_node, "W2", Sev::Error, std::format("_0 and _1 have a different vertex count in shape(s) {}: the mesh explodes or stretches at weights between 0 and 100.", Join(differ)),
							"Rebuild both with BodySlide, or use _0 and _1 from the same mod.");
					}
					if (!onlyOne.empty()) {
						Add(a_node, "W2", Sev::Error, std::format("Shape(s) {} exist in only one of _0 / _1: those parts are missing or broken at some weights.", Join(onlyOne)),
							"Rebuild the mesh (BodySlide) so _0 and _1 match.");
					}
				}
				// bones against the actor's skeleton
				std::vector<std::string> missingBones;
				for (auto& sh : nif->shapes) {
					for (auto& b : sh.bones) {
						if (!s.HasNode(b) && std::find(missingBones.begin(), missingBones.end(), b) == missingBones.end()) {
							missingBones.push_back(b);
						}
					}
				}
				// bones the mesh brings itself (face rigs, SMP hair bones) are not missing
				if (!a_weighted) {
					std::erase_if(missingBones, [&](const std::string& b) { return nif->HasNode(b); });
				}
				if (!missingBones.empty() && !s.nodes.empty() && (!a_weighted || !a_live.empty())) {
					std::vector<std::string> show(missingBones.begin(), missingBones.begin() + std::min<std::size_t>(missingBones.size(), 6));
					Add(a_node, "K1", a_weighted ? Sev::Error : Sev::Info,
						std::format("{} bone(s) this mesh needs are not in the character's skeleton ({}{}). Those parts stretch to the floor / centre, or their physics and collision do nothing.",
							missingBones.size(), Join(show), missingBones.size() > show.size() ? ", ..." : ""),
						"Install / let win XP32 Maximum Skeleton (XPMSSE) or the skeleton the mesh was made for.");
				}
				// loaded vs file
				if (!a_live.empty() && a_weighted) {  // head parts: FaceGen / RaceMenu rebuild the face shapes, a difference is normal
					for (auto& ls : a_live) {
						if (IStartsWith(ls.name, "[ovl") || IStartsWith(ls.name, "[sovl")) {
							continue;
						}
						auto ds = nif->FindShape(ls.name);
						if (!ds) {
							continue;  // dynamic / renamed shapes are normal (facegen, skin swaps)
						}
						if (ds->vertices > 0 && ls.vertices > 0 && ds->vertices != ls.vertices) {
							Add(a_node, "N1", Sev::Info, std::format("'{}' has {} vertices in the game but {} in the file - another mod replaced or rebuilt it at runtime.", ls.name, ls.vertices, ds->vertices));
						}
						const auto liveDiffuse = NormPath(WithRoot(ls.textures[0], "textures"));
						const auto fileDiffuse = NormPath(WithRoot(ds->shader.textures[0], "textures"));
						if (!liveDiffuse.empty() && !fileDiffuse.empty() && liveDiffuse != fileDiffuse && !a_runtimeDiffuse.contains(liveDiffuse)) {
							const bool sameName = FileNameOf(liveDiffuse) == FileNameOf(fileDiffuse);
							Add(a_node, "N1", Sev::Info, std::format("'{}' shows '{}' instead of the file's '{}' - changed at runtime (RaceMenu / NiOverride, a texture swap or another mod).", ls.name,
															  sameName ? liveDiffuse : FileNameOf(liveDiffuse), sameName ? fileDiffuse : FileNameOf(fileDiffuse)));
						}
					}
				}
				return nif;
			}

			// ---- SMP physics of one mesh
			void Smp(Node& a_node, const Nif::File* a_nif, const std::string& a_meshSource)
			{
				if (!a_nif || !a_nif->error.empty()) {
					return;
				}
				const auto xmlPath = a_nif->SmpXml();
				if (xmlPath.empty()) {
					return;
				}
				auto xmlRel = NormPath(xmlPath);
				if (!xmlRel.starts_with("skse\\")) {  // absolute path in the nif: FSMP reads it below Data
					if (const auto at = xmlRel.find("\\skse\\"); at != std::string::npos) {
						xmlRel = xmlRel.substr(at + 1);
					}
				}
				const auto o = FileLine(a_node, "SMP physics xml", xmlRel);
				if (!o.exists) {
					Missing(a_node, o, "P1", Sev::Error, "The SMP physics file this mesh calls", "That part has no physics (hangs stiff) and FSMP logs an error.");
					return;
				}
				if (!s.smpLoaded) {
					Add(a_node, "P4", Sev::Warn, "This mesh has SMP physics, but Faster HDT-SMP is not loaded - that part does not move.", "Install / enable Faster HDT-SMP for your game version (or use the non-SMP version of the mesh).");
				}
				if (!a_meshSource.empty() && SourceKey(o) != a_meshSource) {
					Add(a_node, "P1", Sev::Info, std::format("The mesh comes from '{}' but its physics xml from '{}'. Fine when one is a patch; otherwise the physics may not fit this mesh.", a_meshSource, SourceKey(o)));
				}
				Bytes b;
				std::string err;
				if (!f.Read(o.path, b, err, 8u << 20)) {
					return;
				}
				const auto xml = Phys::ReadSmpXml(Phys::TextFromBytes(b));
				if (!xml.error.empty()) {
					Add(a_node, "P1", Sev::Error, "The physics xml is not a valid SMP file: " + xml.error, "Reinstall the mod that supplies it.");
					return;
				}
				Info(a_node, "SMP bones", std::format("{} bones ({} moving), {} collision shapes", xml.bones.size(), xml.moving.size(), xml.shapes.size()), true);
				std::vector<std::string> missingMoving, missingFixed, typos;
				for (auto& bn : xml.bones) {
					if (s.HasNode(bn) || a_nif->HasNode(bn)) {
						continue;
					}
					(xml.moving.contains(Lower(bn)) ? missingMoving : missingFixed).push_back(bn);
					for (auto& fix : SwappedSide(bn)) {
						if (s.HasNode(fix) || a_nif->HasNode(fix)) {
							typos.push_back("'" + bn + "' is probably a typo for '" + fix + "'");
							break;
						}
					}
				}
				auto firstFive = [](const std::vector<std::string>& v) {
					return Join(std::vector<std::string>(v.begin(), v.begin() + std::min<std::size_t>(v.size(), 5))) + (v.size() > 5 ? ", ..." : "");
				};
				if (!s.nodes.empty() && !missingMoving.empty()) {
					Add(a_node, "P3", Sev::Warn,
						std::format("The physics xml moves {} bone(s) this character does not have ({}). Those parts get no physics.", missingMoving.size(), firstFive(missingMoving)),
						"Usually a skeleton or body that does not match the physics file.");
				}
				if (!s.nodes.empty() && !missingFixed.empty()) {
					Add(a_node, "P3", Sev::Info,
						std::format("The physics xml names {} fixed (not moving) bone(s) this character does not have ({}). Collision on those bones does nothing; the rest of the physics works.",
							missingFixed.size(), firstFive(missingFixed)));
				}
				for (auto& t : typos) {
					Add(a_node, "P3", Sev::Warn, "Bone name in the physics xml: " + t + ".", "Tell the mod author, or fix the name in the xml.");
				}
				std::vector<std::string> noShape;
				for (auto& sh : xml.shapes) {
					if (!a_nif->FindShape(sh) && !s.HasNode(sh)) {
						noShape.push_back(sh);
					}
				}
				if (!noShape.empty()) {
					Add(a_node, "P3", Sev::Info, std::format("The physics xml names shape(s) the mesh does not have ({}) - their collision does nothing. Normal when one xml serves several versions of a mesh.", Join(noShape)));
				}
				if (s.cbpcLoaded) {
					const auto& cb = Cbpc();
					std::vector<std::string> both;
					for (auto& bn : xml.bones) {
						if (xml.moving.contains(Lower(bn)) && cb.bounceNodes.contains(Lower(bn))) {
							both.push_back(bn);
						}
					}
					if (!both.empty()) {
						Add(a_node, "P2", Sev::Info,
							std::format("{} bone(s) are moved by SMP and listed in CBPC ({}). If they jitter or fly away, the two fight over them.", both.size(),
								Join(std::vector<std::string>(both.begin(), both.begin() + std::min<std::size_t>(both.size(), 5)))),
							"Turn the CBPC part for these bones off (or use NBCPP to give this NPC an SMP-only preset).");
					}
				}
			}

			// ---- one piece of skin / worn armor / addon
			Node PieceNode(const Piece& p)
			{
				Node n;
				n.label = p.label;
				where = p.label;
				const char* seeMissing = p.kind == Piece::Kind::Skin ? "That body part is invisible (you see through the character)." : "That item is invisible when worn.";
				if (p.rec.armo.Valid()) {
					RecLine(n, p.kind == Piece::Kind::Skin ? "Skin" : "Item", p.rec.armo);
				}
				if (p.rec.arma.Valid()) {
					RecLine(n, "Armor addon", p.rec.arma);
					Info(n, "Slots", "item: " + SlotList(p.rec.armoSlots) + "  |  addon: " + SlotList(p.rec.armaSlots), true);
					if ((p.rec.armaSlots & ~p.rec.armoSlots) != 0 && p.rec.armoSlots != 0) {
						Add(n, "A1", Sev::Info,
							std::format("The armor addon uses slot(s) {} that its item does not claim. Only matters if another worn item uses those slots (parts can vanish or clip).", SlotList(p.rec.armaSlots & ~p.rec.armoSlots)));
					}
				}
				if (p.rec.skinTexture.Valid()) {
					RecLine(n, "Skin texture set", p.rec.skinTexture);
				}
				for (auto& [shape, diffuse] : p.rec.swaps) {
					Info(n, "Texture swap", shape + " -> " + diffuse, true);
				}
				const auto meshOrigin = Org(WithRoot(p.rec.model, "meshes"));
				std::set<std::string> runtimeDiffuse;
				if (!Trim(p.rec.skinTextures[0]).empty()) {
					runtimeDiffuse.insert(NormPath(WithRoot(p.rec.skinTextures[0], "textures")));
				}
				for (auto& [shape, diffuse] : p.rec.swaps) {
					runtimeDiffuse.insert(NormPath(WithRoot(diffuse, "textures")));
				}
				auto nif = Mesh(n, p.rec.model, p.shapes, seeMissing, true, p.rec.weightSlider, runtimeDiffuse);
				Smp(n, nif, SourceKey(meshOrigin));
				// shapes
				for (auto& sh : p.shapes) {
					Node sn;
					sn.label = sh.name.empty() ? "(shape)" : sh.name;
					Info(sn, "Type", std::format("{}{}, {} vertices{}", sh.type, sh.skinned ? " (skinned)" : "", sh.vertices, sh.culled ? ", hidden" : ""), true);
					if (sh.lighting) {
						const Nif::Shape* ds = nif && nif->error.empty() ? nif->FindShape(sh.name) : nullptr;
						const bool flagFromFile = ds && ds->shader.lighting;
						const bool msn = flagFromFile ? ds->shader.ModelSpaceNormals() : sh.modelSpaceNormals;
						Info(sn, "Lighting", msn ? "model-space normals (_msn)" : "tangent-space normals (_n)", true);
						auto tr = TextureSet(sn, sh.name, sh.textures, msn, true, p.kind == Piece::Kind::Skin ? "The skin shows PURPLE." : "This part shows PURPLE.");
						if (sn.source.empty() && tr.diffuse.exists) {
							sn.source = "texture: " + SourceKey(tr.diffuse);
						}
					} else if (sh.effect && !Trim(sh.effectTexture).empty()) {
						const auto o = FileLine(sn, "Effect texture", WithRoot(sh.effectTexture, "textures"));
						if (!o.exists) {
							Missing(sn, o, "T1", Sev::Warn, "Effect texture of '" + sh.name + "'", "That effect shows purple or not at all.");
						}
					}
					n.children.push_back(std::move(sn));
				}
				return n;
			}

		private:
			std::unordered_map<std::string, Nif::File> nifs;
			std::unordered_map<std::string, Dds::Info> dds;
			Phys::Cbpc cbpc;
			bool cbpcRead{ false };
		};

		// ---------------------------------------------------------------- sections
		Node Overview(Ctx& c)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Character";
			c.where = "NPC record";
			n.source = s.base.Winner();
			Ctx::Info(n, "Name", s.name);
			Ctx::Info(n, "Reference", std::format("{:08X}{}", s.refId, s.isPlayer ? " (player)" : ""));
			Ctx::RecLine(n, "NPC record", s.base);
			if (s.faceNpc.Valid() && s.faceNpc.formId != s.base.formId) {
				Ctx::RecLine(n, "Face from (template)", s.faceNpc);
			}
			Ctx::RecLine(n, "Race", s.race);
			Ctx::Info(n, "Sex / weight / height", std::format("{}, weight {:.0f}, height {:.2f}", s.female ? "female" : "male", s.weight, s.height));
			if (s.base.plugins.size() > 1) {
				const auto winner = c.ModOfPlugin(s.base.Winner());
				Ctx::Info(n, "NPC record overridden by", s.base.Winner() + (winner.empty() ? "" : "  (mod '" + winner + "')"));
			}
			return n;
		}

		Node Head(Ctx& c)
		{
			const auto& s = c.s;
			Node head;
			head.label = "Head";

			// ---- FaceGen
			Node fg;
			fg.label = "FaceGen (pre-built face)";
			c.where = "FaceGen";
			std::set<std::string> faceGenShapes;
			const Nif::File* fgNif = nullptr;
			if (s.facePlugin.empty() || s.isPlayer) {
				Ctx::Info(fg, "FaceGen", s.isPlayer ? "the player's face is built at runtime (RaceMenu) - no FaceGen files" : "no plugin for this face (created in game)");
			} else {
				const auto nifPath = std::format("meshes\\actors\\character\\facegendata\\facegeom\\{}\\{:08x}.nif", s.facePlugin, s.faceLocalId);
				const auto tintPath = std::format("textures\\actors\\character\\facegendata\\facetint\\{}\\{:08x}.dds", s.facePlugin, s.faceLocalId);
				const auto on = c.FileLine(fg, "FaceGen mesh", nifPath);
				const auto ot = c.FileLine(fg, "FaceGen tint", tintPath);
				fg.source = on.Short();
				if (!on.exists) {
					c.Missing(fg, on, "F2", Sev::Warn, "The FaceGen mesh", "The game builds the face at runtime: it can look different, have a neck seam, or show the dark face bug.");
				}
				if (!ot.exists) {
					c.Missing(fg, ot, "F2", Sev::Warn, "The FaceGen tint", "The face colour / makeup can be wrong (too dark or grey).");
				} else if (c.opt.readTextures) {
					auto info = c.DdsOf(tintPath);
					if (info.Ok()) {
						Ctx::Info(fg, "FaceGen tint format", info.Describe(), true);
					}
				}
				// F1: FaceGen from another mod than the plugin that last changed the NPC
				const auto winnerMod = c.ModOfPlugin(s.faceNpc.Winner());
				const auto fgMod = SourceKey(on);
				if (on.exists) {
					fgNif = c.NifOf(nifPath);
					if (fgNif && fgNif->error.empty()) {
						for (auto& sh : fgNif->shapes) {
							faceGenShapes.insert(Lower(sh.name));
						}
					}
				}
				// F4: head parts in FaceGen vs record
				std::vector<std::string> notInFg, notInRec;
				if (fgNif && fgNif->error.empty()) {
					std::set<std::string> rec;
					for (auto& hp : s.headParts) {
						if (!hp.rec.editorId.empty()) {
							rec.insert(Lower(hp.rec.editorId));
						}
					}
					for (auto& hp : s.headParts) {
						if (!hp.rec.editorId.empty() && !hp.fromRace && !faceGenShapes.contains(Lower(hp.rec.editorId)) && !Trim(hp.model).empty()) {
							notInFg.push_back(hp.rec.editorId);
						}
					}
					for (auto& sh : fgNif->shapes) {
						if (!rec.contains(Lower(sh.name))) {
							notInRec.push_back(sh.name);
						}
					}
					Ctx::Info(fg, "Head parts in FaceGen", std::to_string(fgNif->shapes.size()), true);
				}
				const bool overridden = s.faceNpc.plugins.size() > 1;
				if (!notInFg.empty() || !notInRec.empty()) {
					std::string what;
					if (!notInFg.empty()) {
						what += "the NPC record has " + Join(notInFg) + " but the FaceGen does not";
					}
					if (!notInRec.empty()) {
						what += (what.empty() ? "" : "; ") + std::string("the FaceGen has ") + Join(notInRec) + " but the NPC record does not";
					}
					Add(fg, "F1", notInFg.empty() ? Sev::Warn : Sev::Error,
						std::format("FaceGen and NPC record do not match ({}). This is the classic DARK FACE / wrong head bug: the face mesh comes from '{}' but the NPC record that wins is from '{}'{}.",
							what, fgMod.empty() ? on.Short() : fgMod, s.faceNpc.Winner(), winnerMod.empty() ? "" : " (mod '" + winnerMod + "')"),
						"Let the mod whose plugin wins also win the FaceGen files (or the other way round), or use a patch for both mods.");
				} else if (overridden && on.exists && !winnerMod.empty() && !fgMod.empty() && winnerMod != fgMod) {
					Add(fg, "F1", Sev::Info,
						std::format("The FaceGen comes from '{}' and the NPC record that wins from '{}' ({}). They match now, but if the face is dark or looks different, this pair is the cause.", fgMod, winnerMod, s.faceNpc.Winner()));
				}
			}

			// ---- head parts
			for (auto& hp : s.headParts) {
				Node pn;
				c.where = std::string("Head: ") + HeadPartTypeName(hp.type);
				pn.label = std::string(HeadPartTypeName(hp.type)) + ": " + (hp.rec.editorId.empty() ? hp.rec.label : hp.rec.editorId) + (hp.fromRace ? " (race default)" : "") + (hp.extraPart ? " (extra part)" : "");
				Ctx::RecLine(pn, "Head part", hp.rec);
				std::vector<LiveShape> live;
				for (auto& ls : s.faceShapes) {
					if (IEquals(ls.name, hp.rec.editorId)) {
						live.push_back(ls);
					}
				}
				auto nif = c.Mesh(pn, hp.model, live, hp.type == 3 ? "The hair is invisible (bald)." : hp.type == 2 ? "The eyes are invisible (black / empty sockets)." : "That part of the head is invisible.", false);
				if (nif && nif->error.empty() && hp.type == 3) {
					c.Smp(pn, nif, SourceKey(c.Org(WithRoot(hp.model, "meshes"))));
				}
				if (hp.type == 1) {
					const auto fam = HeadFamily(hp.model);
					Ctx::Info(pn, "Head type", fam.empty() ? "unknown (custom head mesh)" : fam);
					// F3: FaceGen built with another head mesh
					if (fgNif && fgNif->error.empty() && nif && nif->error.empty()) {
						auto fs = fgNif->FindShape(hp.rec.editorId);
						int headVerts = 0;  // the head mesh itself is its biggest shape
						for (auto& sh : nif->shapes) {
							headVerts = std::max(headVerts, sh.vertices);
						}
						if (fs && fs->vertices > 0 && headVerts > 0 && fs->vertices != headVerts) {
							Add(pn, "F3", Sev::Error,
								std::format("The FaceGen head has {} vertices but the current head mesh has {}: the FaceGen was made with a different head (for example vanilla vs High Poly Head). Expect a gap at the neck, a broken or dark face.",
									fs->vertices, headVerts),
								"Use FaceGen files made for your head mesh (the NPC overhaul's version for your head mod), or regenerate them in the Creation Kit.");
						}
					}
				}
				if (hp.textureSet.Valid()) {
					Ctx::RecLine(pn, "Texture set", hp.textureSet);
					c.TextureSet(pn, hp.rec.editorId, hp.textures, false, false, hp.type == 2 ? "The eyes show PURPLE." : "This part shows PURPLE.");
				}
				for (auto& ls : live) {
					if (ls.lighting) {
						Node sn;
						sn.label = "loaded: " + ls.name;
						c.TextureSet(sn, ls.name, ls.textures, ls.modelSpaceNormals, false, "This part shows PURPLE.");
						if (!sn.findings.empty() || c.opt.readTextures) {
							pn.children.push_back(std::move(sn));
						}
					}
				}
				for (auto& t : hp.tris) {
					const auto o = c.FileLine(pn, "Morph (.tri)", WithRoot(t, "meshes"), true);
					if (!o.exists) {
						c.Missing(pn, o, "F5", hp.type == 1 ? Sev::Warn : Sev::Info, "A morph file (.tri) of this head part",
							hp.type == 1 ? "Expressions, talking or RaceMenu sliders do not move the face." : "This part does not follow expressions / RaceMenu sliders (often unnoticeable).");
					}
				}
				if (hp.color.Valid()) {
					Ctx::RecLine(pn, "Color", hp.color);
				}
				head.children.push_back(std::move(pn));
			}
			if (s.headParts.empty() && !s.isPlayer) {
				Add(head, "F4", Sev::Warn, "No head parts found for this NPC or its race.");
			}
			// H1: head family vs eyes / brows / hair names
			std::string headFam;
			for (auto& hp : s.headParts) {
				if (hp.type == 1) {
					headFam = HeadFamily(hp.model);
				}
			}
			if (headFam == "High Poly Head") {
				for (auto& hp : s.headParts) {
					if ((hp.type == 2 || hp.type == 6) && HeadFamily(hp.model) == "vanilla") {
						Add(head, "H1", Sev::Info,
							std::format("The head is a High Poly Head but the {} '{}' is a vanilla mesh - it can float in front of / sink into the face.", hp.type == 2 ? "eyes" : "brows", hp.rec.editorId),
							"Use the High Poly Head version of the eyes / brows.");
					}
				}
			}
			head.children.insert(head.children.begin(), std::move(fg));

			// ---- live face node
			if (!s.isPlayer && !s.hasFaceNode) {
				Add(head, "F2", Sev::Info, "The head is not loaded right now (no face node) - live checks of the head were skipped.");
			}

			// ---- colours, makeup
			Node col;
			col.label = "Colours and makeup";
			c.where = "Makeup / tint layers";
			Ctx::Info(col, "Skin tone", Rgb(s.skinTone));
			if (s.hasHairColor) {
				Ctx::Info(col, "Hair colour", Rgb(s.hairRgb) + (s.hairColor.Valid() ? "  " + s.hairColor.Id() : ""));
				Ctx::Info(col, "Hair colour plugins", s.hairColor.Chain(), true);
			}
			for (auto& t : s.tints) {
				Ctx::Info(col, std::format("Tint layer {} ({})", t.index, t.kind.empty() ? "?" : t.kind), std::format("{} strength {:.2f}{}", Rgb(t.rgb), t.value, t.texture.empty() ? "" : "  " + t.texture));
				if (!Trim(t.texture).empty()) {
					const auto o = c.Org(WithRoot(t.texture, "textures"));
					if (!o.exists) {
						c.Missing(col, o, "T1", s.isPlayer ? Sev::Warn : Sev::Info, std::format("The makeup / tint mask '{}'", t.kind),
							s.isPlayer ? "That makeup layer does not show." : "Only matters if this face is built at runtime (the FaceGen tint normally holds the makeup).");
					}
				}
			}
			if (s.tints.empty()) {
				Ctx::Info(col, "Tint layers", "none in the NPC record (the FaceGen tint holds the makeup)", true);
			}
			head.children.push_back(std::move(col));
			return head;
		}

		Node SkinAndBody(Ctx& c, std::string& a_bodyFamily, const Nif::File*& a_bodyNif)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Body and skin";
			Ctx::RecLine(n, "Skin", s.skin);
			if (!s.skinFrom.empty()) {
				Ctx::Info(n, "Skin comes from", s.skinFrom);
			}
			std::map<int, std::string> family;
			std::map<int, std::string> diffuseSrc, normalSrc;
			for (auto& p : s.pieces) {
				if (p.kind != Piece::Kind::Skin) {
					continue;
				}
				auto pn = c.PieceNode(p);
				// family of this piece
				auto nif = c.NifOf(p.rec.model);
				if (nif && nif->error.empty()) {
					std::vector<std::string> names, bones;
					for (auto& sh : nif->shapes) {
						names.push_back(sh.name);
						bones.insert(bones.end(), sh.bones.begin(), sh.bones.end());
					}
					const auto fam = BodyFamily(p.rec.model, names, bones);
					if (!fam.empty()) {
						family[p.slot] = fam;
						Ctx::Info(pn, "Body family (guess)", fam);
					}
					if (p.slot == 32) {
						a_bodyNif = nif;
					}
				}
				// texture sources per piece (for seams)
				for (auto& sh : p.shapes) {
					if (!sh.lighting) {
						continue;
					}
					const auto d = c.Org(WithRoot(sh.textures[0], "textures"));
					const auto nm = c.Org(WithRoot(sh.textures[1], "textures"));
					if (d.exists && !diffuseSrc.contains(p.slot)) {
						diffuseSrc[p.slot] = SourceKey(d);
					}
					if (nm.exists && !normalSrc.contains(p.slot)) {
						normalSrc[p.slot] = SourceKey(nm);
					}
				}
				n.children.push_back(std::move(pn));
			}
			if (!s.SkinPiece(32)) {
				Add(n, "M0", Sev::Info, "No body is loaded right now (covered by armor that hides the body, or the character is not fully loaded).");
			}
			a_bodyFamily = family.contains(32) ? family[32] : "";
			// S2: hands / feet family vs body
			for (int slot : { 33, 37 }) {
				if (family.contains(32) && family.contains(slot) && BodyGroup(family[slot]) != BodyGroup(family[32])) {
					Add(n, "S2", Sev::Warn,
						std::format("The body is {} but the {} are {}. Expect a gap or a visible seam at the {}.", family[32], slot == 33 ? "hands" : "feet", family[slot], slot == 33 ? "wrists" : "ankles"),
						"Build body, hands and feet for the same body type (BodySlide), or install matching hands/feet.");
				}
			}
			// S1: texture seams
			auto seam = [&](int a_slot, const char* a_part, const char* a_where, std::map<int, std::string>& a_src, const char* a_kind) {
				if (a_src.contains(32) && a_src.contains(a_slot) && a_src[32] != a_src[a_slot]) {
					Add(n, "S1", Sev::Info,
						std::format("The body {} comes from '{}' but the {} {} from '{}'. If you see a colour or detail seam at the {}, this is the cause.", a_kind, a_src[32], a_part, a_kind, a_src[a_slot], a_where),
						"Let one skin texture mod win body, hands and feet.");
				}
			};
			seam(33, "hands", "wrists", diffuseSrc, "diffuse");
			seam(37, "feet", "ankles", diffuseSrc, "diffuse");
			seam(33, "hands", "wrists", normalSrc, "normal map");
			seam(37, "feet", "ankles", normalSrc, "normal map");
			// the skin's unused addons (for info)
			for (auto& a : s.skinArmas) {
				if (!a.raceOk) {
					continue;
				}
				Ctx::Info(n, "Skin addon " + a.arma.Id(), "slots " + SlotList(a.armaSlots) + " - " + (a.model.empty() ? "(no mesh)" : a.model), true);
			}
			return n;
		}

		Node Overlays(Ctx& c)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Overlays (RaceMenu)";
			c.where = "RaceMenu overlays";
			int count = 0;
			std::set<std::string> seen;
			for (auto& p : s.pieces) {
				for (auto& sh : p.shapes) {
					if (!(IStartsWith(sh.name, "[ovl") || IStartsWith(sh.name, "[sovl"))) {
						continue;
					}
					if (!seen.insert(Lower(sh.name) + "|" + Lower(sh.textures[0])).second) {
						continue;
					}
					const auto tex = NormPath(sh.textures[0]);
					if (tex.empty() || tex.ends_with("default.dds") || sh.culled) {
						continue;  // empty overlay slot
					}
					++count;
					Node on;
					on.label = sh.name + " on " + p.label;
					c.TextureSet(on, sh.name, sh.textures, sh.modelSpaceNormals, false, "The overlay (tattoo / makeup / dirt) shows PURPLE.");
					n.children.push_back(std::move(on));
				}
			}
			for (auto& sh : s.faceShapes) {
				if (!(IStartsWith(sh.name, "[ovl") || IStartsWith(sh.name, "[sovl"))) {
					continue;
				}
				const auto tex = NormPath(sh.textures[0]);
				if (tex.empty() || tex.ends_with("default.dds") || sh.culled) {
					continue;
				}
				++count;
				Node on;
				on.label = sh.name + " on the face";
				c.TextureSet(on, sh.name, sh.textures, sh.modelSpaceNormals, false, "The face overlay shows PURPLE.");
				n.children.push_back(std::move(on));
			}
			Ctx::Info(n, "Active overlays", std::to_string(count));
			if (count > 0 && !s.raceMenuLoaded) {
				Add(n, "O1", Sev::Warn, "Overlay shapes exist but RaceMenu (skee64.dll) is not loaded.");
			}
			return n;
		}

		Node Worn(Ctx& c, const std::string& a_bodyFamily)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Worn items";
			if (s.outfit.Valid()) {
				Ctx::RecLine(n, "Default outfit", s.outfit);
				std::set<std::uint32_t> outfitIds;
				for (auto& r : s.outfitItems) {
					outfitIds.insert(r.formId);
				}
				std::vector<std::string> extra;
				for (auto& w : s.wornItems) {
					if (!outfitIds.contains(w.formId)) {
						extra.push_back(w.Id());
					}
				}
				if (!extra.empty() && !s.isPlayer) {
					Add(n, "A0", Sev::Info,
						std::format("Worn but not in the default outfit: {}. Given at runtime (SPID / outfit mods / a follower framework / you) - that is often intended.", Join(extra)));
				}
			}
			for (auto& name : s.noAddonForRace) {
				Add(n, "A2", Sev::Warn, std::format("'{}' is worn but has no armor addon for the race '{}': it is invisible on this character.", name, s.race.label),
					"Use a patch that adds this race to the armor addon (common for custom races).");
			}
			std::map<std::uint32_t, std::vector<const Piece*>> byAddon;
			for (auto& p : s.pieces) {
				if (p.kind != Piece::Kind::Worn) {
					continue;
				}
				auto pn = c.PieceNode(p);
				if (!a_bodyFamily.empty() && (p.rec.armaSlots & (1u << 2))) {  // covers the body slot 32
					auto nif = c.NifOf(p.rec.model);
					if (nif && nif->error.empty()) {
						std::vector<std::string> names, bones;
						for (auto& sh : nif->shapes) {
							names.push_back(sh.name);
							bones.insert(bones.end(), sh.bones.begin(), sh.bones.end());
						}
						const auto fam = BodyFamily(p.rec.model, names, bones);
						if (!fam.empty()) {
							Ctx::Info(pn, "Made for body (guess)", fam);
						}
						if (!fam.empty() && BodyGroup(fam) != BodyGroup(a_bodyFamily)) {
							Add(pn, "A3", Sev::Info, std::format("This outfit looks made for {} but the body is {} (a guess from names). If skin pokes through or there are gaps, this is why.", fam, a_bodyFamily),
								"Build the outfit in BodySlide for your body, or use the version for your body type.");
						}
					}
				}
				n.children.push_back(std::move(pn));
			}
			if (n.children.empty()) {
				Ctx::Info(n, "Worn", "nothing visible is worn");
			}
			return n;
		}

		Node BodyShape(Ctx& c, const Nif::File* a_bodyNif)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Body shape (weight, morphs)";
			c.where = "Body morphs";
			Ctx::Info(n, "Weight", std::format("{:.0f} (0 = thin _0 mesh, 100 = full _1 mesh)", s.weight));
			if (!s.skeeReadable) {
				Ctx::Info(n, "Body morphs", s.raceMenuLoaded ? "RaceMenu morph interface not readable" : "RaceMenu not installed - no runtime body morphs");
			} else if (s.morphs.empty()) {
				Ctx::Info(n, "Body morphs", "none (the BodySlide preset of the mesh is the shape)");
			} else {
				std::map<std::string, std::vector<std::string>> byKey;
				for (auto& m : s.morphs) {
					byKey[m.key.empty() ? "(no key)" : m.key].push_back(std::format("{} {:.2f}", m.morph, m.value));
				}
				for (auto& [k, v] : byKey) {
					Ctx::Info(n, "Morphs set by '" + k + "'", std::format("{} morph(s)", v.size()));
					Ctx::Info(n, "  " + k, Join(v), true);
				}
				if (a_bodyNif && a_bodyNif->error.empty() && a_bodyNif->BodyTri().empty()) {
					Add(n, "B1", Sev::Warn,
						std::format("{} body morph(s) are set (by {}), but the body mesh was built without morphs (no BODYTRI): the morphs do nothing.", s.morphs.size(), Join([&] {
							std::vector<std::string> keys;
							for (auto& [k, v] : byKey) {
								keys.push_back(k);
							}
							return keys;
						}())),
						"Rebuild the body in BodySlide with 'Build Morphs' ticked.");
				}
				if (a_bodyNif && !a_bodyNif->BodyTri().empty()) {
					const auto o = c.FileLine(n, "Body morph file (BODYTRI)", WithRoot(a_bodyNif->BodyTri(), "meshes"), true);
					if (!o.exists) {
						c.Missing(n, o, "B1", Sev::Warn, "The body's morph file (.tri)", "OBody / RaceMenu body sliders do nothing on this body.");
					}
				}
			}
			return n;
		}

		Node Physics(Ctx& c)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Physics and collision";
			c.where = "Physics";
			Ctx::Info(n, "CBPC", s.cbpcLoaded ? "loaded" : "not loaded");
			Ctx::Info(n, "Faster HDT-SMP", s.smpLoaded ? "loaded" : "not loaded");
			const auto& cb = c.Cbpc();
			if (cb.found) {
				Ctx::Info(n, "CBPC config files", Join(cb.files), true);
				if (!s.cbpcLoaded) {
					Add(n, "P4", Sev::Info, "CBPC config files are installed but CBPC is not loaded. Fine if you use SMP only (many bodies ship CBPC configs); otherwise install CBPC for your game version.");
				} else {
					std::vector<std::string> moved, missing;
					for (auto& node : cb.bounceNodes) {
						(s.HasNode(node) ? moved : missing).push_back(node);
					}
					Ctx::Info(n, "CBPC bounce", std::format("{} of {} configured nodes exist on this character", moved.size(), cb.bounceNodes.size()));
					if (!missing.empty()) {
						Ctx::Info(n, "CBPC nodes not on this character", Join(missing), true);
					}
					std::vector<std::string> collMissing;
					for (auto& node : cb.affected) {
						if (!s.HasNode(node)) {
							collMissing.push_back(node);
						}
					}
					Ctx::Info(n, "CBPC collision", std::format("{} affected nodes, {} collider nodes", cb.affected.size(), cb.colliders.size()));
					if (!collMissing.empty()) {
						Ctx::Info(n, "Collision nodes not on this character", Join(collMissing), true);
					}
					if (!cb.bounceNodes.empty() && moved.empty() && s.female) {
						Add(n, "P3", Sev::Warn, "CBPC is configured, but none of its nodes exist on this character - no bounce physics.", "The skeleton or body has no physics bones (XPMSSE + a physics body like 3BA).");
					}
				}
			} else if (s.cbpcLoaded) {
				Ctx::Info(n, "CBPC config files", "none found in SKSE\\Plugins", false, Sev::Warn);
			}
			return n;
		}

		Node Skeleton(Ctx& c)
		{
			const auto& s = c.s;
			Node n;
			n.label = "Skeleton";
			c.where = "Skeleton";
			if (s.skeletonModel.empty()) {
				Ctx::Info(n, "Skeleton", "no skeleton model in the race");
				return n;
			}
			const auto path = WithRoot(s.skeletonModel, "meshes");
			const auto o = c.FileLine(n, "Skeleton", path);
			n.source = o.Short();
			if (!o.exists) {
				Add(n, "K2", Sev::Info, "The skeleton is not a loose file or in a known archive (the game may use the vanilla one from its archives).");
			}
			for (auto& [k, v] : s.skeletonNumbers) {
				Ctx::Info(n, "Loaded skeleton: " + k, std::format("{:g}", v));
			}
			auto version = [](const Nif::File& f) -> std::optional<float> {
				if (auto v = f.Number("XPMSE")) {
					return v;
				}
				for (auto& [k, v] : f.numbers) {
					if (IContains(k, "xpmse")) {
						return v;
					}
				}
				return std::nullopt;
			};
			const Nif::File* nif = o.exists ? c.NifOf(path) : nullptr;
			std::optional<float> winV;
			if (nif && nif->error.empty()) {
				winV = version(*nif);
				Ctx::Info(n, "XPMSSE", winV ? std::format("version {:g}", *winV) : "not an XPMSSE skeleton (or no version mark)");
				Ctx::Info(n, "Bones in file", std::to_string(nif->nodes.size()), true);
			}
			if (c.opt.compareLosers && o.loose && !o.losers.empty()) {
				for (auto& loser : o.losers) {
					Bytes b;
					if (!c.f.ReadFromMod(loser, path, b, 16u << 20)) {
						continue;
					}
					auto lf = Nif::Read(b);
					if (!lf.error.empty()) {
						continue;
					}
					auto lv = version(lf);
					Ctx::Info(n, "Lost: " + loser, lv ? std::format("XPMSSE {:g}", *lv) : "no XPMSSE mark", true);
					if (lv && winV && *lv > *winV + 0.001f) {
						Add(n, "K2", Sev::Warn,
							std::format("The skeleton that wins ('{}', XPMSSE {:g}) is older than the one in '{}' (XPMSSE {:g}). Physics bones and animations can break.", o.mod.empty() ? o.Short() : o.mod, *winV, loser, *lv),
							"Let XPMSSE (or its newest patch) win the skeleton files, unless the winning mod is a newer patch on purpose.");
						break;
					}
					if (lv && !winV) {
						Add(n, "K2", Sev::Info,
							std::format("The skeleton that wins ('{}') has no XPMSSE version mark, the one in '{}' has (XPMSSE {:g}). Fine for a skeleton patch built on XPMSSE; if physics bones are missing, let XPMSSE win.",
								o.mod.empty() ? o.Short() : o.mod, loser, *lv));
						break;
					}
				}
			}
			return n;
		}

		// ---- INIs and configs that can change this character at runtime (SPID, KID, Base Object Swapper,
		// SkyPatcher, BodyGen) + the global body / physics configs. Only distributor files that name this
		// character (or its outfit / race) are listed.
		bool WordAt(const std::string& a_line, std::size_t a_pos, std::size_t a_len)
		{
			auto isWord = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; };
			const bool before = a_pos == 0 || !isWord(a_line[a_pos - 1]);
			const bool after = a_pos + a_len >= a_line.size() || !isWord(a_line[a_pos + a_len]);
			return before && after;
		}

		bool HasWord(const std::string& a_lowerLine, const std::string& a_lowerWord)
		{
			if (a_lowerWord.empty()) {
				return false;
			}
			for (auto pos = a_lowerLine.find(a_lowerWord); pos != std::string::npos; pos = a_lowerLine.find(a_lowerWord, pos + 1)) {
				if (WordAt(a_lowerLine, pos, a_lowerWord.size())) {
					return true;
				}
			}
			return false;
		}

		// a hex number token ("1a696", "0x0001A696") that ends at a_end (exclusive) / starts at a_start
		std::optional<std::uint32_t> HexBefore(const std::string& a_low, std::size_t a_end)
		{
			std::size_t b = a_end;
			while (b > 0 && std::isxdigit(static_cast<unsigned char>(a_low[b - 1]))) {
				--b;
			}
			if (b == a_end || a_end - b > 8) {
				return std::nullopt;
			}
			const auto digits = a_low.substr(b, a_end - b);
			if (b >= 2 && a_low[b - 1] == 'x' && a_low[b - 2] == '0') {
				b -= 2;
			}
			if (b > 0 && (std::isalnum(static_cast<unsigned char>(a_low[b - 1])) || a_low[b - 1] == '_')) {
				return std::nullopt;
			}
			return static_cast<std::uint32_t>(std::stoul(digits, nullptr, 16));
		}

		std::optional<std::uint32_t> HexAfter(const std::string& a_low, std::size_t a_start)
		{
			std::size_t b = a_start;
			while (b < a_low.size() && a_low[b] == ' ') {
				++b;
			}
			if (b + 1 < a_low.size() && a_low[b] == '0' && a_low[b + 1] == 'x') {
				b += 2;
			}
			std::size_t e = b;
			while (e < a_low.size() && std::isxdigit(static_cast<unsigned char>(a_low[e]))) {
				++e;
			}
			if (e == b || e - b > 8 || (e < a_low.size() && (std::isalnum(static_cast<unsigned char>(a_low[e])) || a_low[e] == '_'))) {
				return std::nullopt;
			}
			return static_cast<std::uint32_t>(std::stoul(a_low.substr(b, e - b), nullptr, 16));
		}

		// a form written the way SPID / KID / BOS / SkyPatcher write it: "0x1A696~Skyrim.esm", "Skyrim.esm|1A696", "Skyrim.esm|0x1A696"
		bool HasFormRef(const std::string& a_low, std::uint32_t a_localId, const std::string& a_lowPlugin)
		{
			if (a_lowPlugin.empty()) {
				return false;
			}
			for (auto pos = a_low.find(a_lowPlugin); pos != std::string::npos; pos = a_low.find(a_lowPlugin, pos + 1)) {
				std::size_t before = pos;
				while (before > 0 && a_low[before - 1] == ' ') {
					--before;
				}
				if (before > 0 && a_low[before - 1] == '~') {
					std::size_t e = before - 1;
					while (e > 0 && a_low[e - 1] == ' ') {
						--e;
					}
					if (auto id = HexBefore(a_low, e); id && (*id & 0xFFFFFF) == a_localId) {
						return true;
					}
				}
				std::size_t after = pos + a_lowPlugin.size();
				while (after < a_low.size() && a_low[after] == ' ') {
					++after;
				}
				if (after < a_low.size() && a_low[after] == '|') {
					if (auto id = HexAfter(a_low, after + 1); id && (*id & 0xFFFFFF) == a_localId) {
						return true;
					}
				}
			}
			return false;
		}

		std::uint32_t LocalId(std::uint32_t a_formId)
		{
			return (a_formId >> 24) == 0xFE ? (a_formId & 0xFFF) : (a_formId & 0xFFFFFF);
		}

		Node Configs(Ctx& c)
		{
			const auto& s = c.s;
			Node n;
			n.label = "INIs and configs";
			struct Term
			{
				std::string word;    // editor id (lower)
				std::uint32_t id{ 0 };
				std::string plugin;  // lower, for id matches
				std::string what;
				bool direct{ true };
			};
			std::vector<Term> terms;
			auto addRec = [&](const Rec& r, const std::string& a_what, bool a_direct) {
				if (!r.Valid()) {
					return;
				}
				Term t;
				if (!(a_direct && s.isPlayer)) {  // the player's editor id / name ("Player", "Prisoner") is in many unrelated lines
					t.word = Lower(r.editorId);
					if (t.word.empty() && a_direct && s.unique && r.label.size() >= 4) {
						t.word = Lower(r.label);  // no editor id in game (without po3's Tweaks): a unique NPC's name
					}
				}
				t.id = LocalId(r.formId);
				t.plugin = Lower(r.Origin());
				t.what = a_what;
				t.direct = a_direct;
				terms.push_back(t);
			};
			addRec(s.base, "this NPC", true);
			if (s.faceNpc.formId != s.base.formId) {
				addRec(s.faceNpc, "its face template", true);
			}
			addRec(s.outfit, "its outfit", true);
			addRec(s.race, "its race", false);

			std::vector<std::string> candidates;
			for (auto& f : c.f.ListLoose("", "", ".ini")) {  // one listing of the Data root for all three kinds
				if (IEndsWith(f, "_distr.ini") || IEndsWith(f, "_kid.ini") || IEndsWith(f, "_swap.ini")) {
					candidates.push_back(f);
				}
			}
			for (auto& f : c.f.ListLoose("skse\\plugins\\skypatcher", "", ".ini", true)) {
				candidates.push_back(f);
			}
			int scanned = 0, named = 0;
			for (auto& file : candidates) {
				Bytes b;
				std::string err;
				if (!c.f.Read(file, b, err, 4u << 20)) {
					Trace(2, "config not readable: " + file + " (" + err + ")");
					continue;
				}
				++scanned;
				std::istringstream in(std::string(b.begin(), b.end()));
				std::string line;
				int lineNo = 0;
				std::vector<std::string> hits;
				bool direct = false;
				while (std::getline(in, line) && hits.size() < 8) {
					++lineNo;
					auto trimmed = Trim(line);
					if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') {
						continue;
					}
					const auto low = Lower(trimmed);
					for (auto& t : terms) {
						const bool byWord = HasWord(low, t.word);
						const bool byId = HasFormRef(low, t.id, t.plugin);
						if (byWord || byId) {
							if (trimmed.size() > 160) {
								trimmed = trimmed.substr(0, 157) + "...";
							}
							hits.push_back(std::format("line {} ({}): {}", lineNo, t.what, trimmed));
							direct |= t.direct;
							break;
						}
					}
				}
				if (hits.empty()) {
					continue;
				}
				++named;
				Trace(2, std::format("config {} names {} ({} line(s))", file, direct ? "this character" : "its race", hits.size()));
				c.where = direct ? "names this character" : "names its race";
				const auto o = c.FileLine(n, FileNameOf(file), file, !direct);
				for (auto& h : hits) {
					Ctx::Info(n, "  " + FileNameOf(file), h, !direct);
				}
				if (direct) {
					Add(n, "D1", Sev::Info,
						std::format("'{}' ({}) changes this character at runtime: {}", FileNameOf(file), o.Short(), hits.front()),
						"Outfits, items, keywords or stats from here are not in the NPC record - check this file when something looks different than in xEdit.");
				}
			}
			Ctx::Info(n, "Distribution INIs", std::format("{} read (SPID _DISTR, KID, Base Object Swapper, SkyPatcher), {} name this character or its race", scanned, named));
			// BodyGen
			c.where = "BodyGen (RaceMenu body shapes)";
			std::set<std::string> plugins{ Lower(s.base.Origin()), Lower(s.race.Origin()), "skyrim.esm" };
			for (auto& pl : plugins) {
				if (pl.empty()) {
					continue;
				}
				for (const char* f : { "morphs.ini", "templates.ini" }) {
					const auto path = std::format("meshes\\actors\\character\\bodygendata\\{}\\{}", pl, f);
					if (c.f.Find(path).exists) {
						c.FileLine(n, std::string("BodyGen ") + f, path);
					}
				}
			}
			// global configs that shape every character
			const std::pair<const char*, const char*> globals[] = {
				{ "skse\\plugins\\skee64.ini", "RaceMenu settings" },
				{ "skse\\plugins\\hdtskinnedmeshconfigs\\configs.xml", "Faster HDT-SMP settings" },
				{ "skse\\plugins\\obody_presetdistributionconfig.json", "OBody preset distribution" },
				{ "skse\\plugins\\obody.json", "OBody" },
			};
			for (auto& [path, what] : globals) {
				if (c.f.Find(path).exists) {
					c.where = what;
					c.FileLine(n, what, path);
				}
			}
			for (const char* dir : { "skse\\plugins\\nbcpp", "nbcpp" }) {
				c.where = "NBCPP settings";
				for (auto& f : c.f.ListLoose(dir, "", "", true, 200)) {
					c.FileLine(n, "NBCPP", f, true);
				}
			}
			return n;
		}

		void Gather(Node& a_node, const std::string& a_path, std::vector<Finding>& a_out)
		{
			const auto here = a_path.empty() ? a_node.label : a_path + " > " + a_node.label;
			for (auto& f : a_node.findings) {
				f.where = here;
				a_out.push_back(f);
			}
			for (auto& c : a_node.children) {
				Gather(c, here, a_out);
			}
		}
	}

	Result Analyze(const Snapshot& a_snap, Files& a_files, const AnalyzeOptions& a_opt)
	{
		Result r;
		r.actor = a_snap.name;
		r.refId = a_snap.refId;
		r.time = a_snap.time;
		if (!a_snap.ok) {
			r.error = a_snap.error.empty() ? "nothing captured" : a_snap.error;
			return r;
		}
		try {
			Ctx c(a_snap, a_files, a_opt);
			r.root.label = a_snap.name;
			auto timed = [&](const char* a_name, auto&& a_fn) {
				const auto t0 = std::chrono::steady_clock::now();
				r.root.children.push_back(a_fn());
				if (Tracing(3)) {
					const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
					Trace(3, std::format("analysis section '{}': {:.1f} ms", a_name, ms));
				}
			};
			timed("character", [&] { return Overview(c); });
			timed("head", [&] { return Head(c); });
			std::string bodyFamily;
			const Nif::File* bodyNif = nullptr;
			timed("body and skin", [&] { return SkinAndBody(c, bodyFamily, bodyNif); });
			timed("overlays", [&] { return Overlays(c); });
			timed("worn", [&] { return Worn(c, bodyFamily); });
			timed("body shape", [&] { return BodyShape(c, bodyNif); });
			timed("physics", [&] { return Physics(c); });
			timed("skeleton", [&] { return Skeleton(c); });
			timed("inis and configs", [&] { return Configs(c); });
			// every plugin that touches a record of this character
			auto plugins = [&](const Rec& a_rec, const std::string& a_what) {
				for (auto& p : a_rec.plugins) {
					c.where = a_what + " " + a_rec.Id();
					c.Org(p);
				}
			};
			plugins(a_snap.base, "NPC");
			plugins(a_snap.faceNpc, "Face from");
			plugins(a_snap.race, "Race");
			plugins(a_snap.skin, "Skin");
			plugins(a_snap.outfit, "Outfit");
			plugins(a_snap.hairColor, "Hair colour");
			for (auto& hp : a_snap.headParts) {
				plugins(hp.rec, "Head part");
				plugins(hp.textureSet, "Texture set");
			}
			for (auto& p : a_snap.pieces) {
				plugins(p.rec.armo, "Item");
				plugins(p.rec.arma, "Armor addon");
				plugins(p.rec.skinTexture, "Skin texture set");
			}
			// the archives that hold (or lost) any of these files
			{
				std::map<std::string, int> count;
				for (auto& [k, a] : c.assets) {
					for (auto& ar : a.origin.archives) {
						++count[ar];
					}
				}
				for (auto& [ar, n] : count) {
					c.where = std::format("holds {} file(s) of this character", n);
					c.Org(ar);
				}
			}
			for (auto& [k, a] : c.assets) {
				r.assets.push_back(a);
			}
			// files outside Data that decide what loads (skyrim.ini archive lists, plugins.txt ...)
			for (auto& [kind, path] : a_files.Settings().outsideFiles) {
				Asset a;
				std::error_code ec;
				a.path = Str(path.filename());
				a.kind = "Game INI / load order";
				a.origin.path = a.path;
				a.origin.exists = std::filesystem::exists(path, ec);
				a.origin.loose = true;
				a.origin.dataFolder = true;
				a.origin.mod = kind;
				a.origin.diskPath = Str(path);
				a.usedBy.push_back("decides which plugins / archives load");
				if (a.origin.exists) {
					r.assets.push_back(std::move(a));
				}
			}
			static const std::vector<std::string> order{ "Plugin", "Archive (BSA)", "FaceGen mesh", "FaceGen tint", "Mesh", "Morph (.tri)", "Texture", "Physics (SMP xml)", "Skeleton", "INI / config", "Game INI / load order", "Other" };
			auto rank = [&](const std::string& k) { return std::find(order.begin(), order.end(), k) - order.begin(); };
			std::stable_sort(r.assets.begin(), r.assets.end(), [&](const Asset& a, const Asset& b) {
				return rank(a.kind) != rank(b.kind) ? rank(a.kind) < rank(b.kind) : a.path < b.path;
			});
			for (auto& note : a_snap.notes) {
				r.root.lines.push_back({ "Note", note, true, Sev::Ok });
			}
			std::vector<Finding> gathered;
			for (auto& child : r.root.children) {
				Gather(child, {}, gathered);
			}
			// the same finding in several places (one texture used by many shapes ...) is listed once
			std::map<std::string, std::size_t> seen;
			std::vector<int> more;
			for (auto& f : gathered) {
				const auto key = f.rule + "|" + f.text;
				if (auto it = seen.find(key); it != seen.end()) {
					auto& kept = r.all[it->second];
					kept.sev = std::max(kept.sev, f.sev);
					++more[it->second];
					continue;
				}
				seen.emplace(key, r.all.size());
				r.all.push_back(f);
				more.push_back(0);
			}
			for (std::size_t i = 0; i < r.all.size(); ++i) {
				if (more[i] > 0) {
					r.all[i].where += std::format(" (+{} more place{})", more[i], more[i] > 1 ? "s" : "");
				}
			}
			std::stable_sort(r.all.begin(), r.all.end(), [](const Finding& a, const Finding& b) { return a.sev > b.sev; });
			for (auto& f : r.all) {
				r.errors += f.sev == Sev::Error;
				r.warnings += f.sev == Sev::Warn;
				r.notes += f.sev == Sev::Info;
			}
			r.ok = true;
		} catch (const std::exception& e) {
			r.error = std::string("analysis failed: ") + e.what();
		}
		return r;
	}
}
