#include "Collect.h"
#include "Core.h"
#include "Env.h"
#include "Skee.h"

namespace NSIM::Collect
{
	namespace
	{
		std::string S(const char* a_text) { return a_text ? std::string(a_text) : std::string{}; }

		Rec MakeRec(const RE::TESForm* a_form)
		{
			Rec r;
			if (!a_form) {
				return r;
			}
			r.formId = a_form->GetFormID();
			r.editorId = S(a_form->GetFormEditorID());
			r.label = S(a_form->GetName());
			if (r.label.empty()) {
				r.label = r.editorId;
			}
			if (auto arr = a_form->sourceFiles.array) {
				for (auto file : *arr) {
					if (file) {
						r.plugins.emplace_back(file->GetFilename());
					}
				}
			}
			return r;
		}

		std::uint32_t Mask(const RE::BGSBipedObjectForm* a_form)
		{
			return a_form ? static_cast<std::uint32_t>(a_form->GetSlotMask().underlying()) : 0u;
		}

		Textures TexturesOf(RE::BGSTextureSet* a_set)
		{
			Textures t;
			if (!a_set) {
				return t;
			}
			for (std::size_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
				t[i] = S(a_set->textures[i].textureName.c_str());
			}
			return t;
		}

		LiveShape ShapeOf(RE::BSGeometry* a_geom)
		{
			LiveShape s;
			s.name = S(a_geom->name.c_str());
			if (auto rtti = a_geom->GetRTTI()) {
				s.type = S(rtti->GetName());
			}
			s.culled = a_geom->GetAppCulled();
			auto& data = a_geom->GetGeometryRuntimeData();
			s.skinned = data.skinInstance != nullptr;
			if (auto tri = netimmerse_cast<RE::BSTriShape*>(a_geom)) {
				const int n = tri->GetTrishapeRuntimeData().vertexCount;
				s.vertices = n > 0 ? n : -1;
			}
			auto shader = data.shaderProperty.get();
			if (auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(shader)) {
				s.lighting = true;
				s.modelSpaceNormals = lsp->flags.all(RE::BSShaderProperty::EShaderPropertyFlag::kModelSpaceNormals);
				if (auto mat = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material)) {
					s.shaderFeature = static_cast<std::uint32_t>(mat->GetFeature());
					if (auto set = mat->textureSet.get()) {
						for (std::size_t i = 0; i < RE::BSTextureSet::Textures::kUsedTotal; ++i) {
							s.textures[i] = S(set->GetTexturePath(static_cast<RE::BSTextureSet::Texture>(i)));
						}
					}
				}
			} else if (auto esp = netimmerse_cast<RE::BSEffectShaderProperty*>(shader)) {
				s.effect = true;
				if (auto mat = static_cast<RE::BSEffectShaderMaterial*>(esp->material)) {
					s.effectTexture = S(mat->sourceTexturePath.c_str());
				}
			}
			return s;
		}

		template <class Fn>
		void Walk(RE::NiAVObject* a_obj, const Fn& a_fn, int a_depth = 0)
		{
			if (!a_obj || a_depth > 64) {
				return;
			}
			a_fn(a_obj);
			if (auto node = a_obj->AsNode()) {
				for (auto& child : node->GetChildren()) {
					Walk(child.get(), a_fn, a_depth + 1);
				}
			}
		}

		std::vector<LiveShape> ShapesUnder(RE::NiAVObject* a_root)
		{
			std::vector<LiveShape> out;
			Walk(a_root, [&](RE::NiAVObject* o) {
				if (auto g = o->AsGeometry()) {
					out.push_back(ShapeOf(g));
				}
			});
			return out;
		}

		void ExtraData(RE::NiAVObject* a_obj, std::vector<std::pair<std::string, std::string>>& a_strings, std::vector<std::pair<std::string, float>>* a_numbers)
		{
			if (!a_obj) {
				return;
			}
			const auto n = a_obj->GetExtraDataSize();
			for (std::uint16_t i = 0; i < n; ++i) {
				auto ed = a_obj->GetExtraDataAt(i);
				if (!ed) {
					continue;
				}
				const std::string name = S(ed->GetName().c_str());
				if (auto str = netimmerse_cast<RE::NiStringExtraData*>(ed)) {
					a_strings.emplace_back(name, S(str->value));
				} else if (a_numbers) {
					if (auto fl = netimmerse_cast<RE::NiFloatExtraData*>(ed)) {
						a_numbers->emplace_back(name, fl->value);
					} else if (auto in = netimmerse_cast<RE::NiIntegerExtraData*>(ed)) {
						a_numbers->emplace_back(name, static_cast<float>(in->value));
					}
				}
			}
		}

		// the game also accepts addons made for the race's "armor race" (RNAM), as custom races use it
		bool ValidForRace(RE::TESObjectARMA* a_arma, RE::TESRace* a_race)
		{
			if (!a_arma || !a_race) {
				return true;
			}
			if (a_arma->IsValidRace(a_race)) {
				return true;
			}
			return a_race->armorParentRace && a_race->armorParentRace != a_race && a_arma->IsValidRace(a_race->armorParentRace);
		}

		ArmaRec ArmaOf(RE::TESObjectARMO* a_armo, RE::TESObjectARMA* a_arma, RE::TESRace* a_race, bool a_female)
		{
			ArmaRec r;
			const auto sex = a_female ? RE::SEXES::kFemale : RE::SEXES::kMale;
			r.armo = MakeRec(a_armo);
			r.armoSlots = Mask(a_armo);
			if (!a_arma) {
				return r;
			}
			r.arma = MakeRec(a_arma);
			r.armaSlots = Mask(a_arma);
			auto usedSex = sex;
			r.model = S(a_arma->bipedModels[sex].GetModel());
			if (r.model.empty()) {  // no model for this sex: the game uses the other one
				usedSex = a_female ? RE::SEXES::kMale : RE::SEXES::kFemale;
				r.model = S(a_arma->bipedModels[usedSex].GetModel());
			}
			auto& model = a_arma->bipedModels[usedSex];
			r.weightSlider = (a_arma->data.modelRange[usedSex] & 0x02) != 0;  // xEdit: "Weight slider - Male/Female", 0x02 = Enabled
			r.raceOk = ValidForRace(a_arma, a_race);
			if (auto txst = a_arma->skinTextures[sex]) {
				r.skinTexture = MakeRec(txst);
				r.skinTextures = TexturesOf(txst);
			}
			if (model.alternateTextures) {
				for (std::uint32_t i = 0; i < model.numAlternateTextures && i < 64; ++i) {
					const auto& alt = model.alternateTextures[i];
					if (alt.textureSet) {
						r.swaps.emplace_back(S(alt.name3D.c_str()), S(alt.textureSet->textures[0].textureName.c_str()));
					}
				}
			}
			return r;
		}

		HeadPartRec HeadPartOf(RE::BGSHeadPart* a_part, bool a_fromRace, bool a_extra)
		{
			HeadPartRec h;
			h.rec = MakeRec(a_part);
			if (h.rec.editorId.empty()) {
				h.rec.editorId = S(a_part->formEditorID.c_str());
			}
			h.type = static_cast<int>(a_part->type.get());
			h.fromRace = a_fromRace;
			h.extraPart = a_extra;
			h.model = S(a_part->GetModel());
			if (a_part->textureSet) {
				h.textureSet = MakeRec(a_part->textureSet);
				h.textures = TexturesOf(a_part->textureSet);
			}
			for (auto& m : a_part->morphs) {
				auto p = S(m.GetModel());
				if (!p.empty()) {
					h.tris.push_back(p);
				}
			}
			if (a_part->color) {
				h.color = MakeRec(a_part->color);
			}
			return h;
		}

		void AddHeadPart(Snapshot& s, RE::BGSHeadPart* a_part, bool a_fromRace, bool a_extra, std::set<std::uint32_t>& a_seen, int a_depth = 0)
		{
			if (!a_part || a_depth > 4 || !a_seen.insert(a_part->GetFormID()).second) {
				return;
			}
			s.headParts.push_back(HeadPartOf(a_part, a_fromRace, a_extra));
			for (auto extra : a_part->extraParts) {
				AddHeadPart(s, extra, a_fromRace, true, a_seen, a_depth + 1);
			}
		}

		const char* ToneName(int a_tone)
		{
			static const char* names[] = { "none", "Lip color", "Cheek color", "Eyeliner", "Eye socket upper", "Eye socket lower", "Skin tone", "Paint",
				"Laugh lines", "Cheek color lower", "Nose", "Chin", "Neck", "Forehead", "Dirt" };
			return a_tone >= 0 && a_tone < 15 ? names[a_tone] : "?";
		}

		class MorphCollector : public SKEE::IBodyMorphInterface::MorphValueVisitor
		{
		public:
			std::vector<Morph> out;
			void Visit(RE::TESObjectREFR*, const char* a_morph, const char* a_key, float a_value) override
			{
				if (std::fabs(a_value) > 0.0001f && out.size() < 400) {
					out.push_back({ S(a_morph), S(a_key), a_value });
				}
			}
		};
	}

	Snapshot Capture(RE::Actor* a_actor)
	{
		Snapshot s;
		s.time = TimeNow();
		if (!a_actor) {
			s.error = "no character";
			return s;
		}
		s.refId = a_actor->GetFormID();
		s.name = S(a_actor->GetDisplayFullName());
		if (s.name.empty()) {
			s.name = "(no name)";
		}
		s.isPlayer = a_actor->IsPlayerRef();
		if (!a_actor->Is3DLoaded()) {
			s.error = "the character is not loaded (too far away or disabled)";
			return s;
		}
		auto base = a_actor->GetActorBase();
		auto race = a_actor->GetRace();
		if (!base || !race) {
			s.error = "no NPC record or race";
			return s;
		}
		// the record the reference was placed with (leveled characters get a temporary copy at runtime)
		RE::TESNPC* record = base;
		if (base->IsDynamicForm()) {
			if (auto tb = a_actor->GetTemplateBase()) {
				record = tb;
			}
			s.notes.push_back("Leveled / generated character: the game made a temporary copy of the NPC record; the record shown is its template.");
		}
		auto face = const_cast<RE::TESNPC*>(base->GetRootFaceNPC());
		if (!face) {
			face = record;
		}
		s.female = base->GetSex() == RE::SEX::kFemale;
		const auto sex = s.female ? RE::SEXES::kFemale : RE::SEXES::kMale;
		s.weight = base->weight;
		s.height = base->height;
		s.base = MakeRec(record);
		s.unique = record->IsUnique();
		s.faceNpc = MakeRec(face);
		s.race = MakeRec(race);
		if (s.race.editorId.empty()) {
			s.race.editorId = S(race->formEditorID.c_str());
		}
		if (auto file = face->GetFile(0)) {
			s.facePlugin = std::string(file->GetFilename());
			s.faceLocalId = face->GetLocalFormID();
		}

		// ---- skin
		RE::TESObjectARMO* skin = base->skin;
		s.skinFrom = "NPC record (WNAM)";
		if (!skin) {
			skin = race->skin;
			s.skinFrom = "race";
		}
		s.skin = MakeRec(skin);
		if (skin) {
			for (auto arma : skin->armorAddons) {
				if (arma) {
					s.skinArmas.push_back(ArmaOf(skin, arma, race, s.female));
				}
			}
		}

		// ---- head parts: NPC parts, then race defaults for types the NPC does not have
		std::set<std::uint32_t> seen;
		std::set<int> types;
		auto npcFace = face;
		for (std::int8_t i = 0; npcFace->headParts && i < npcFace->numHeadParts; ++i) {
			if (auto hp = npcFace->headParts[i]) {
				types.insert(static_cast<int>(hp->type.get()));
				AddHeadPart(s, hp, false, false, seen);
			}
		}
		if (auto frd = race->faceRelatedData[sex]; frd && frd->headParts) {
			for (auto hp : *frd->headParts) {
				if (hp && !types.contains(static_cast<int>(hp->type.get()))) {
					AddHeadPart(s, hp, true, false, seen);
				}
			}
		}

		// ---- colours and tint layers
		const auto& tone = face->bodyTintColor;
		s.skinTone = { tone.red, tone.green, tone.blue };
		if (face->headRelatedData && face->headRelatedData->hairColor) {
			auto hc = face->headRelatedData->hairColor;
			s.hasHairColor = true;
			s.hairColor = MakeRec(hc);
			s.hairRgb = { hc->color.red, hc->color.green, hc->color.blue };
		}
		if (face->tintLayers) {
			auto frd = race->faceRelatedData[sex];
			for (auto layer : *face->tintLayers) {
				if (!layer) {
					continue;
				}
				TintLayer t;
				t.index = layer->tintIndex;
				t.rgb = { layer->tintColor.red, layer->tintColor.green, layer->tintColor.blue };
				t.value = static_cast<float>(layer->interpolationValue) / 100.0f;
				if (frd && frd->tintMasks) {
					for (auto asset : *frd->tintMasks) {
						if (asset && asset->texture.index == layer->tintIndex) {
							t.texture = S(asset->texture.file.textureName.c_str());
							t.kind = ToneName(static_cast<int>(asset->texture.skinTone.get()));
							break;
						}
					}
				}
				s.tints.push_back(std::move(t));
			}
		}

		// ---- live 3D
		auto root = a_actor->Get3D(false);
		Walk(root, [&](RE::NiAVObject* o) {
			if (o->name.c_str() && *o->name.c_str()) {
				s.AddNode(o->name.c_str());
			}
		});
		ExtraData(root, s.skeletonStrings, &s.skeletonNumbers);
		if (auto fn = a_actor->GetFaceNodeSkinned()) {
			s.hasFaceNode = true;
			s.faceShapes = ShapesUnder(fn);
			Walk(fn, [&](RE::NiAVObject* o) {
				if (o->name.c_str() && *o->name.c_str()) {
					s.AddNode(o->name.c_str());
				}
			});
		}
		s.skeletonModel = S(race->skeletonModels[sex].GetModel());

		// ---- worn / skin pieces
		std::set<const void*> done;
		std::set<std::uint32_t> wornIds;
		const auto& biped = a_actor->GetBiped(false);
		if (biped) {
			for (std::uint32_t i = 0; i < 32; ++i) {
				auto& obj = biped->objects[i];
				auto armo = obj.item ? obj.item->As<RE::TESObjectARMO>() : nullptr;
				if (!armo || !obj.addon) {
					continue;
				}
				if (!done.insert(obj.addon).second) {
					continue;  // same addon on more slots
				}
				Piece p;
				const bool isSkin = armo == skin;
				p.kind = isSkin ? Piece::Kind::Skin : Piece::Kind::Worn;
				p.slot = static_cast<int>(30 + i);
				p.rec = ArmaOf(armo, obj.addon, race, s.female);
				if (obj.skinTexture && !p.rec.skinTexture.Valid()) {
					p.rec.skinTexture = MakeRec(obj.skinTexture);
					p.rec.skinTextures = TexturesOf(obj.skinTexture);
				}
				const char* what = nullptr;
				switch (p.slot) {
				case 32: what = "Body"; break;
				case 33: what = "Hands"; break;
				case 34: what = "Forearms"; break;
				case 37: what = "Feet"; break;
				case 38: what = "Calves"; break;
				case 52: what = "Slot 52 addon (genitals / underwear)"; break;
				default: break;
				}
				if (isSkin) {
					p.label = what ? what : std::format("Skin addon (slot {})", p.slot);
				} else {
					p.label = std::format("{} (slot {})", p.rec.armo.label.empty() ? p.rec.armo.Id() : p.rec.armo.label, p.slot);
					wornIds.insert(armo->GetFormID());
				}
				if (auto clone = obj.partClone.get()) {
					p.shapes = ShapesUnder(clone);
					ExtraData(clone, p.rootStrings, nullptr);
				}
				s.pieces.push_back(std::move(p));
			}
		}
		// RaceMenu overlay shapes live on the actor root
		{
			Piece ov;
			ov.kind = Piece::Kind::Overlay;
			ov.label = "Body overlays";
			Walk(root, [&](RE::NiAVObject* o) {
				if (auto g = o->AsGeometry()) {
					const auto n = S(g->name.c_str());
					if (IStartsWith(n, "[ovl") || IStartsWith(n, "[sovl")) {
						ov.shapes.push_back(ShapeOf(g));
					}
				}
			});
			if (!ov.shapes.empty()) {
				s.pieces.push_back(std::move(ov));
			}
		}

		// ---- outfit + worn items (also items that show nothing)
		if (auto outfit = record->defaultOutfit) {
			s.outfit = MakeRec(outfit);
			for (auto item : outfit->outfitItems) {
				if (item) {
					s.outfitItems.push_back(MakeRec(item));
				}
			}
		}
		std::set<std::uint32_t> checked;
		for (std::uint32_t i = 0; i < 32; ++i) {
			auto armo = a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << i));
			if (!armo || armo == skin || !checked.insert(armo->GetFormID()).second) {
				continue;
			}
			s.wornItems.push_back(MakeRec(armo));
			bool any = false;
			for (auto arma : armo->armorAddons) {
				if (arma && ValidForRace(arma, race)) {
					any = true;
					break;
				}
			}
			if (!any && !armo->armorAddons.empty()) {
				s.noAddonForRace.push_back(MakeRec(armo).Id());
			}
		}

		// ---- runtime morphs and environment
		if (auto skee = Env::Skee()) {
			s.skeeReadable = true;
			MorphCollector mc;
			skee->VisitMorphValues(a_actor, mc);
			s.morphs = std::move(mc.out);
		}
		s.cbpcLoaded = IsDllLoaded(L"cbp.dll") || SksePluginLoaded([](const std::string& n) { return n.starts_with("cbp"); });
		s.smpLoaded = IsDllLoaded(L"hdtSMP64.dll") || SksePluginLoaded([](const std::string& n) { return n.find("hdtsmp") != std::string::npos || (n.find("smp") != std::string::npos && n.find("phys") != std::string::npos); });
		s.raceMenuLoaded = IsDllLoaded(L"skee64.dll") || IsDllLoaded(L"skeevr.dll");
		s.ok = true;
		return s;
	}
}
