// SKSE Menu Framework pages. Same layout idea as NBCPP: a Dashboard first, simple pages for normal use,
// (Advanced) pages and details only with "Show advanced details".
#include "Core.h"
#include "Env.h"
#include "Files.h"
#include "Inspector.h"
#include "Report.h"
#include "Settings.h"

#include "SKSEMenuFramework.h"

namespace NSIM::UI
{
	namespace
	{
		using namespace ImGuiMCP;

		const ImVec4 kRed{ 1.0f, 0.42f, 0.42f, 1.0f };
		const ImVec4 kYellow{ 1.0f, 0.8f, 0.25f, 1.0f };
		const ImVec4 kGreen{ 0.45f, 0.9f, 0.45f, 1.0f };
		const ImVec4 kBlue{ 0.55f, 0.75f, 1.0f, 1.0f };
		const ImVec4 kGrey{ 0.62f, 0.62f, 0.62f, 1.0f };
		const ImVec4 kWhite{ 0.92f, 0.92f, 0.92f, 1.0f };

		std::string g_msg;  // last button result shown under the buttons
		char g_lookup[512]{};
		char g_assetFilter[128]{};
		int g_assetKind = 0;
		bool g_assetOnlyIssues = false;
		bool g_assetByMod = false;
		char g_mo2[512]{};
		char g_profile[128]{};
		bool g_bufsLoaded = false;

		ImVec4 Color(Sev a_sev)
		{
			switch (a_sev) {
			case Sev::Error: return kRed;
			case Sev::Warn: return kYellow;
			case Sev::Info: return kBlue;
			default: return kGreen;
			}
		}

		const char* Word(Sev a_sev)
		{
			switch (a_sev) {
			case Sev::Error: return "PROBLEM";
			case Sev::Warn: return "WARNING";
			case Sev::Info: return "note";
			default: return "OK";
			}
		}

		void Tip(const char* a_text)
		{
			if (a_text && *a_text && IsItemHovered()) {
				SetTooltip("%s", a_text);
			}
		}

		void Wrapped(const ImVec4& a_color, const std::string& a_text)
		{
			PushStyleColor(ImGuiCol_Text, a_color);
			TextWrapped("%s", a_text.c_str());
			PopStyleColor();
		}

		void Dot(Sev a_sev)
		{
			const auto c = Color(a_sev);
			auto dl = GetWindowDrawList();
			auto p = GetCursorScreenPos();
			ImDrawListManager::AddCircleFilled(dl, ImVec2(p.x + 6.0f, p.y + 9.0f), 5.0f,
				IM_COL32(static_cast<int>(c.x * 255), static_cast<int>(c.y * 255), static_cast<int>(c.z * 255), 255), 12);
			Dummy(ImVec2(14.0f, 16.0f));
			SameLine();
		}

		void Lamp(bool a_on, const std::string& a_text, const char* a_tip = nullptr, bool a_optional = true)
		{
			Dot(a_on ? Sev::Ok : a_optional ? Sev::Info : Sev::Error);
			TextUnformatted(a_text.c_str());
			Tip(a_tip);
		}

		bool Advanced() { return GetSettings().showAdvanced; }

		void AdvancedToggle()
		{
			auto s = GetSettings();
			if (Checkbox("Show advanced details", &s.showAdvanced)) {
				SetSettings(s);
			}
			Tip("Off: only what is wrong and where it comes from, in plain words.\nOn: full paths, every plugin that touches a record, file formats, vertex counts and the (Advanced) pages.\nNothing changes in the game - it only shows or hides information.");
		}

		bool AdvancedPage(const char* a_intro)
		{
			if (Advanced()) {
				return true;
			}
			TextWrapped("%s", a_intro);
			Spacing();
			TextColored(kGrey, "This is an advanced page. You do not need it for normal use.");
			AdvancedToggle();
			return false;
		}

		void InspectButtons(bool a_large)
		{
			const ImVec2 size = a_large ? ImVec2(270.0f, 34.0f) : ImVec2(0.0f, 0.0f);
			if (Button("Inspect NPC under crosshair", size)) {
				Inspector::Inspect(Inspector::Target::Crosshair);
			}
			Tip("Look at a character, open the menu, press this.\nThe crosshair target stays known while the menu is open.");
			SameLine();
			if (Button("Inspect console selection", size)) {
				Inspector::Inspect(Inspector::Target::Console);
			}
			Tip("Open the console (~), click a character, then press this. Also works for characters behind others.");
			SameLine();
			if (Button("Inspect me", size)) {
				Inspector::Inspect(Inspector::Target::Player);
			}
			Tip("Your own character.");
			const auto status = Inspector::Status();
			TextColored(Inspector::Busy() ? kYellow : kGrey, "%s", status.c_str());
		}

		// ------------------------------------------------------------------ result drawing
		void DrawFinding(const Finding& f, bool a_where)
		{
			PushID(&f);
			Dot(f.sev);
			PushStyleColor(ImGuiCol_Text, Color(f.sev));
			TextUnformatted(Word(f.sev));
			PopStyleColor();
			SameLine();
			TextColored(kGrey, "%s", f.rule.c_str());
			if (a_where && !f.where.empty()) {
				SameLine();
				TextColored(kGrey, "- %s", f.where.c_str());
			}
			Indent(22.0f);
			Wrapped(kWhite, f.text);
			if (!f.fix.empty()) {
				Wrapped(kGreen, "Fix: " + f.fix);
			}
			Unindent(22.0f);
			PopID();
		}

		void DrawNode(const Node& a_node, bool a_onlyProblems, bool a_adv, int a_depth)
		{
			const auto worst = a_node.Worst();
			if (a_onlyProblems && worst <= Sev::Info && a_depth > 0) {
				return;
			}
			PushID(&a_node);
			Dot(worst);
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
			if (worst >= Sev::Warn || a_depth == 0) {
				flags |= ImGuiTreeNodeFlags_DefaultOpen;
			}
			const std::string label = a_node.label + (a_node.source.empty() ? "" : "   <- " + a_node.source);
			const bool open = TreeNodeEx("##node", flags, "%s", label.c_str());
			if (open) {
				for (auto& l : a_node.lines) {
					if (l.advanced && !a_adv) {
						continue;
					}
					TextColored(kGrey, "%s:", l.key.c_str());
					SameLine();
					if (l.sev == Sev::Error) {
						Wrapped(kRed, l.value + "   (MISSING)");
					} else {
						Wrapped(kWhite, l.value);
					}
				}
				for (auto& f : a_node.findings) {
					if (f.sev == Sev::Info && !a_adv && a_onlyProblems) {
						continue;
					}
					DrawFinding(f, false);
				}
				for (auto& c : a_node.children) {
					DrawNode(c, a_onlyProblems, a_adv, a_depth + 1);
				}
				TreePop();
			}
			PopID();
		}

		void DrawProblems(const Result& r, bool a_adv)
		{
			int shown = 0;
			for (auto& f : r.all) {
				if (f.sev == Sev::Info && !a_adv) {
					continue;
				}
				DrawFinding(f, true);
				Spacing();
				++shown;
			}
			if (shown == 0) {
				TextColored(kGreen, "Nothing wrong found on this character.");
			}
			if (!a_adv && r.notes > 0) {
				TextColored(kGrey, "%d note(s) hidden - tick 'Show advanced details' to see them.", r.notes);
			}
		}

		void ResultHeader(const Result& r)
		{
			const auto sev = r.errors ? Sev::Error : r.warnings ? Sev::Warn : Sev::Ok;
			Dot(sev);
			PushStyleColor(ImGuiCol_Text, Color(sev));
			TextUnformatted(Report::Summary(r).c_str());
			PopStyleColor();
			TextColored(kGrey, "Inspected at %s, %.0f ms. Reference %08X.", r.time.c_str(), r.ms, r.refId);
		}

		void ReportButtons(const Result& r)
		{
			if (Button("Write report file")) {
				g_msg = Inspector::WriteReport(r, true);
				if (!g_msg.empty() && g_msg[0] != '!') {
					g_msg = "Written: " + g_msg;
				}
			}
			Tip("Writes everything (also the advanced details) to Documents\\My Games\\Skyrim Special Edition\\SKSE\\NSIM\\<name>.txt - handy for bug reports.");
			SameLine();
			if (Button("Copy problems")) {
				SetClipboardText(Report::Text(r, false).c_str());
				g_msg = "Copied to the clipboard.";
			}
			Tip("Copies the problem list and the short tree, ready to paste in a forum post or Discord.");
			SameLine();
			if (Button("Inspect again")) {
				Inspector::Inspect(Inspector::Target::Reference, r.refId);
			}
			Tip("After changing your load order or files: restart the game first, then inspect again (the game keeps loaded files in memory).");
			if (!g_msg.empty()) {
				TextColored(g_msg[0] == '!' ? kRed : kGrey, "%s", g_msg[0] == '!' ? g_msg.c_str() + 1 : g_msg.c_str());
			}
		}

		// ------------------------------------------------------------------ pages
		void __stdcall RenderDashboard()
		{
			NSIM_TRY_BEGIN
			TextColored(kBlue, "NSIM - Npc Source Inspect Menu");
			TextColored(kGrey, "Shows where every part of a character comes from (which mod, which file, what it overrides) and what is wrong with it.");
			AdvancedToggle();

			SeparatorText("Inspect a character");
			InspectButtons(true);

			if (auto r = Inspector::Current()) {
				SeparatorText("Last result");
				ResultHeader(*r);
				int n = 0;
				for (auto& f : r->all) {
					if (f.sev < Sev::Warn || n >= 3) {
						continue;
					}
					DrawFinding(f, true);
					++n;
				}
				if (r->errors + r->warnings > 3) {
					TextColored(kGrey, "... and %d more - see the 'Inspect NPC' page.", r->errors + r->warnings - 3);
				}
			}

			SeparatorText("Your setup");
			if (BeginTable("lamps", 2, ImGuiTableFlags_SizingStretchSame)) {
				TableNextColumn();
				const auto brief = Files::Get().GetBrief();
				Lamp(brief.mo2, brief.mo2 ? std::format("Mod Organizer 2: profile '{}' ({} mods)", brief.profile, brief.activeMods) : "MO2 not found (sources show file / archive only)",
					brief.mo2 ? nullptr : "Start the game from MO2, or set the instance on the Settings page (Advanced).");
				TableNextColumn();
				Lamp(Env::Skee() != nullptr, Env::Skee() ? "RaceMenu morphs readable" : "RaceMenu morphs not readable", "Needed to show body morphs (OBody, BodyGen, RaceMenu).");
				TableNextColumn();
				Lamp(IsDllLoaded(L"cbp.dll"), IsDllLoaded(L"cbp.dll") ? "CBPC found" : "CBPC not loaded");
				TableNextColumn();
				Lamp(IsDllLoaded(L"hdtSMP64.dll"), IsDllLoaded(L"hdtSMP64.dll") ? "Faster HDT-SMP found" : "FSMP not loaded");
				TableNextColumn();
				Lamp(IsDllLoaded(L"NBCPP.dll"), IsDllLoaded(L"NBCPP.dll") ? "NBCPP found" : "NBCPP not installed", "NSIM points to NBCPP for physics presets per NPC.");
				TableNextColumn();
				const auto st = GetSettings();
				Lamp(st.readTextures && st.compareDisk, st.readTextures && st.compareDisk ? "All file checks on" : "Some file checks are off (Settings)");
				TableNextColumn();
				Lamp(st.notifications, st.notifications ? "Notifications on" : "Notifications off", "Settings > Notifications. Each kind (inspect, scan, report, errors, setup) has its own switch.");
				TableNextColumn();
				static const char* levels[] = { "errors only", "normal", "detailed", "debug" };
				Lamp(true, std::format("Log level: {} ({})", st.logLevel, levels[std::clamp(st.logLevel, 0, 3)]), "Log page: change the level, read and filter the log, open NSIM.log.");
				EndTable();
			}
			if (Advanced()) {
				TextColored(kGrey, "%s", Files::Get().Status().c_str());
			}
			Spacing();
			TextColored(kGrey, "Pages: Inspect NPC (full tree), NPC Files (every file + folder on disk), Nearby NPCs (check everyone around you), Settings, Help.%s",
				Advanced() ? " Files and Mods (Advanced): look up any file." : "");
			NSIM_TRY_END("Dashboard")
		}

		void __stdcall RenderInspect()
		{
			NSIM_TRY_BEGIN
			InspectButtons(false);
			auto hist = Inspector::History();
			auto r = Inspector::Current();
			if (hist.size() > 1) {
				SetNextItemWidth(320.0f);
				if (BeginCombo("Earlier", r ? r->actor.c_str() : "")) {
					for (auto& h : hist) {
						if (Selectable(std::format("{} [{:08X}] - {}##{}", h->actor, h->refId, h->time, static_cast<const void*>(h.get())).c_str(), h == r)) {
							Inspector::Show(h);
						}
					}
					EndCombo();
				}
			}
			if (!r) {
				Spacing();
				TextWrapped("Nothing inspected yet. Look at a character (or select one in the console) and press a button above.");
				return;
			}
			Separator();
			if (!r->ok) {
				Wrapped(kRed, r->actor + ": " + r->error);
				return;
			}
			ResultHeader(*r);
			ReportButtons(*r);
			const bool adv = Advanced();
			auto s = GetSettings();
			if (Checkbox("Only parts with problems", &s.onlyProblems)) {
				SetSettings(s);
			}
			SameLine();
			AdvancedToggle();

			SeparatorText("What is wrong");
			DrawProblems(*r, adv);

			SeparatorText("Everything on this character");
			TextColored(kGrey, "'<-' = where it comes from. Open a part to see its files and what they override. Every file with its folder on disk: page 'NPC Files'.");
			for (auto& c : r->root.children) {
				DrawNode(c, s.onlyProblems, adv, 1);
			}
			if (adv) {
				for (auto& l : r->root.lines) {
					TextColored(kGrey, "%s: %s", l.key.c_str(), l.value.c_str());
				}
			}
			NSIM_TRY_END("Inspect")
		}

		bool AssetMatches(const Asset& a)
		{
			static const char* kinds[] = { "All", "Plugin", "Archive (BSA)", "FaceGen mesh", "FaceGen tint", "Mesh", "Morph (.tri)", "Texture", "Physics (SMP xml)", "Skeleton", "INI / config", "Game INI / load order" };
			if (g_assetKind > 0 && a.kind != kinds[g_assetKind]) {
				return false;
			}
			if (g_assetOnlyIssues && a.origin.exists && a.origin.losers.empty()) {
				return false;
			}
			if (g_assetFilter[0]) {
				const std::string f = g_assetFilter;
				if (!IContains(a.path, f) && !IContains(a.origin.Short(), f) && !IContains(Join(a.usedBy), f)) {
					return false;
				}
			}
			return true;
		}

		void AssetRow(const Asset& a, bool a_adv)
		{
			const auto& o = a.origin;
			PushID(&a);
			TableNextRow();
			TableNextColumn();
			Dot(!o.exists ? Sev::Error : o.losers.empty() ? Sev::Ok : Sev::Info);
			TableNextColumn();
			TextUnformatted(a.kind.c_str());
			TableNextColumn();
			TextWrapped("%s", a.path.c_str());
			if (!a.usedBy.empty()) {
				Tip(("Used by: " + Join(a.usedBy)).c_str());
			}
			TableNextColumn();
			if (!o.exists) {
				Wrapped(kRed, "MISSING" + (o.disabled.empty() ? std::string{} : " - in switched-off mod: " + Join(o.disabled)) + (o.known.empty() ? std::string{} : " - usually from " + o.known));
			} else {
				TextWrapped("%s", o.Short().c_str());
				if (!o.losers.empty()) {
					TextColored(kBlue, "overrides: %s", Join(o.losers).c_str());
				}
			}
			TableNextColumn();
			if (!o.diskPath.empty()) {
				TextColored(kGreen, "wins:");
				SameLine();
				TextWrapped("%s", o.diskPath.c_str());
			}
			for (std::size_t i = 0; i < o.loserDisk.size(); ++i) {
				PushID(static_cast<int>(i));
				TextColored(kGrey, "lost:");
				SameLine();
				TextWrapped("%s", o.loserDisk[i].c_str());
				SameLine();
				if (SmallButton("Open##lost")) {
					g_msg = OpenInExplorer(o.loserDisk[i]) ? "Opened in Explorer (alt-tab)." : "!Could not open Explorer for " + o.loserDisk[i];
				}
				PopID();
			}
			if (a_adv) {
				TableNextColumn();
				TextWrapped("%s", Join(a.usedBy).c_str());
			}
			TableNextColumn();
			if (!o.diskPath.empty()) {
				if (SmallButton("Open")) {
					g_msg = OpenInExplorer(o.diskPath) ? "Opened in Explorer (alt-tab)." : "!Could not open Explorer for " + o.diskPath;
				}
				Tip("Opens Windows Explorer with this file selected (archives: the .bsa is selected).");
				SameLine();
				if (SmallButton("Copy")) {
					SetClipboardText(o.diskPath.c_str());
					g_msg = "Copied: " + o.diskPath;
				}
				Tip("Copies the full path on disk.");
			}
			PopID();
		}

		void __stdcall RenderAssets()
		{
			NSIM_TRY_BEGIN
			auto r = Inspector::Current();
			if (!r || !r->ok) {
				TextWrapped("Inspect a character first (Dashboard or 'Inspect NPC'). This page then lists every file that character uses: plugins, archives (BSA), FaceGen, meshes, morphs, textures, physics xml, skeleton, the INIs / configs that change it (SPID, KID, SkyPatcher, BodyGen, RaceMenu, FSMP, CBPC, OBody, NBCPP) and your game INIs / load order - each with the winning and the losing copies on disk.");
				InspectButtons(false);
				return;
			}
			const bool adv = Advanced();
			int missing = 0, overriding = 0;
			std::set<std::string> mods;
			for (auto& a : r->assets) {
				missing += a.origin.exists ? 0 : 1;
				overriding += a.origin.losers.empty() ? 0 : 1;
				if (a.origin.exists) {
					mods.insert(a.origin.mod.empty() ? a.origin.Short() : a.origin.mod);
				}
			}
			TextColored(kBlue, "%s", r->actor.c_str());
			SameLine();
			TextColored(kGrey, "- %d files from %d mods/sources, %d missing, %d override another copy", static_cast<int>(r->assets.size()), static_cast<int>(mods.size()), missing, overriding);
			if (Button("Copy whole list")) {
				SetClipboardText(Report::Assets(*r, true).c_str());
				g_msg = "Copied (tab separated - pastes into Excel / Sheets as a table).";
			}
			SameLine();
			if (Button("Write report file")) {
				g_msg = Inspector::WriteReport(*r, true);
				if (!g_msg.empty() && g_msg[0] != '!') {
					g_msg = "Written: " + g_msg;
				}
			}
			SameLine();
			AdvancedToggle();
			if (!g_msg.empty()) {
				TextColored(g_msg[0] == '!' ? kRed : kGrey, "%s", g_msg[0] == '!' ? g_msg.c_str() + 1 : g_msg.c_str());
			}
			SetNextItemWidth(260.0f);
			InputTextWithHint("##filter", "filter: path, mod or part (e.g. hair, 3BA, .xml)", g_assetFilter, sizeof(g_assetFilter));
			SameLine();
			SetNextItemWidth(170.0f);
			Combo("Type", &g_assetKind, "All\0Plugin\0Archive (BSA)\0FaceGen mesh\0FaceGen tint\0Mesh\0Morph (.tri)\0Texture\0Physics (SMP xml)\0Skeleton\0INI / config\0Game INI / load order\0\0");
			SameLine();
			Checkbox("Only missing / overriding", &g_assetOnlyIssues);
			SameLine();
			Checkbox("Group by mod", &g_assetByMod);

			auto table = [&](const char* a_id, const std::vector<const Asset*>& a_rows) {
				const int cols = adv ? 7 : 6;
				if (!BeginTable(a_id, cols, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp)) {
					return;
				}
				TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 18.0f);
				TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 110.0f);
				TableSetupColumn("File (in Data)", ImGuiTableColumnFlags_WidthFixed, 380.0f);
				TableSetupColumn("From");
				TableSetupColumn("On disk (winning + losing copies)");
				if (adv) {
					TableSetupColumn("Used by");
				}
				TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 95.0f);
				TableHeadersRow();
				for (auto a : a_rows) {
					AssetRow(*a, adv);
				}
				EndTable();
			};
			if (!g_assetByMod) {
				std::vector<const Asset*> rows;
				for (auto& a : r->assets) {
					if (AssetMatches(a)) {
						rows.push_back(&a);
					}
				}
				table("assets", rows);
			} else {
				std::map<std::string, std::vector<const Asset*>> byMod;
				for (auto& a : r->assets) {
					if (AssetMatches(a)) {
						byMod[!a.origin.exists ? std::string("(missing)") : a.origin.mod.empty() ? a.origin.Short() : a.origin.mod].push_back(&a);
					}
				}
				for (auto& [mod, rows] : byMod) {
					PushID(mod.c_str());
					if (CollapsingHeader(std::format("{} ({})", mod, rows.size()).c_str(), mod == "(missing)" ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
						table("assets", rows);
					}
					PopID();
				}
			}
			NSIM_TRY_END("NPC Files")
		}

		void __stdcall RenderNearby()
		{
			NSIM_TRY_BEGIN
			TextWrapped("Checks every loaded character around you at once and lists who has problems. Click a name to see the full result.");
			const auto st = GetSettings();
			BeginDisabled(Inspector::Scanning());
			if (Button(Inspector::Scanning() ? "Scanning ..." : "Scan nearby characters", ImVec2(280.0f, 30.0f))) {
				Inspector::ScanNearby();
			}
			EndDisabled();
			SameLine();
			TextColored(kGrey, "up to %d characters within %d units (Settings)", st.scanMax, st.scanRadius);
			auto rows = Inspector::Nearby();
			if (rows.empty()) {
				return;
			}
			if (BeginTable("nearby", Advanced() ? 5 : 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
				TableSetupColumn("Character");
				TableSetupColumn("Distance");
				TableSetupColumn("Result");
				TableSetupColumn("Worst problem");
				if (Advanced()) {
					TableSetupColumn("Id");
				}
				TableHeadersRow();
				for (auto& row : rows) {
					TableNextRow();
					TableNextColumn();
					PushID(static_cast<int>(row.refId));
					if (Selectable(row.name.c_str(), false, ImGuiSelectableFlags_SpanAllColumns) && row.result) {
						Inspector::Show(row.result);
						g_msg = "Showing " + row.name + " on the 'Inspect NPC' page.";
					}
					PopID();
					TableNextColumn();
					Text("%.0f", row.distance);
					TableNextColumn();
					if (!row.done) {
						TextColored(kGrey, "checking ...");
					} else if (row.errors || row.warnings) {
						TextColored(row.errors ? kRed : kYellow, "%d problem(s), %d warning(s)", row.errors, row.warnings);
					} else {
						TextColored(kGreen, "OK");
					}
					TableNextColumn();
					TextWrapped("%s", row.top.c_str());
					if (Advanced()) {
						TableNextColumn();
						Text("%08X", row.refId);
					}
				}
				EndTable();
			}
			if (!g_msg.empty()) {
				TextColored(kGrey, "%s", g_msg.c_str());
			}
			NSIM_TRY_END("Nearby")
		}

		void __stdcall RenderFiles()
		{
			NSIM_TRY_BEGIN
			if (!AdvancedPage("Look up any game file: which mod supplies it, which mods lost, or which switched-off mod has it.")) {
				return;
			}
			SeparatorText("Setup");
			TextWrapped("%s", Env::Describe().c_str());
			TextWrapped("%s", Files::Get().Status().c_str());
			if (Button("Re-read MO2 and archives")) {
				Inspector::RefreshFiles();
			}
			Tip("After changing NSIM's MO2 settings. Changes in MO2 itself need a game restart anyway.");

			SeparatorText("Look up a file");
			SetNextItemWidth(520.0f);
			InputTextWithHint("##path", "textures\\actors\\character\\female\\femalebody_1.dds", g_lookup, sizeof(g_lookup));
			SameLine();
			if (Button("Look up")) {
				Inspector::LookupFile(g_lookup);
			}
			const auto res = Inspector::LookupResult();
			if (!res.empty()) {
				Wrapped(kWhite, res);
			}
			NSIM_TRY_END("Files")
		}

		void LogLevelCombo(Settings& s, bool& a_changed)
		{
			SetNextItemWidth(320.0f);
			if (Combo("Log level", &s.logLevel, "0 - only errors and warnings\0" "1 - normal (default)\0" "2 - detailed: every finding, config file, MO2 step\0" "3 - debug: every file lookup and timing\0\0")) {
				a_changed = true;
			}
			Tip("Written to Documents\\My Games\\Skyrim Special Edition\\SKSE\\NSIM.log.\nLevel 3 makes the log big (thousands of lines per inspect) - use it to find out why NSIM says something, then go back to 1.");
		}

		char g_logFilter[128]{};
		int g_logShow = 1;  // 0 errors, 1 normal, 2 detailed, 3 debug

		void __stdcall RenderLog()
		{
			NSIM_TRY_BEGIN
			auto s = GetSettings();
			bool changed = false;
			LogLevelCombo(s, changed);
			SameLine();
			if (Checkbox("Console too", &s.logToConsole)) {
				changed = true;
			}
			if (changed) {
				SetSettings(s);
			}
			const auto file = LogFile();
			TextColored(kGrey, "Log file: %s", Str(file).c_str());
			if (Button("Open log file")) {
				g_msg = OpenInExplorer(Str(file)) ? "Opened in Explorer (alt-tab)." : "!Could not open Explorer";
			}
			SameLine();
			if (Button("Copy shown lines")) {
				std::string all;
				for (auto& e : RecentLog()) {
					all += std::format("[{}] {}\n", e.time, e.text);
				}
				SetClipboardText(all.c_str());
				g_msg = "Copied.";
			}
			SameLine();
			if (Button("Clear view")) {
				ClearRecentLog();
			}
			if (!g_msg.empty()) {
				TextColored(g_msg[0] == '!' ? kRed : kGrey, "%s", g_msg[0] == '!' ? g_msg.c_str() + 1 : g_msg.c_str());
			}
			SetNextItemWidth(260.0f);
			InputTextWithHint("##logfilter", "filter (e.g. lydia, mo2, error)", g_logFilter, sizeof(g_logFilter));
			SameLine();
			SetNextItemWidth(200.0f);
			Combo("Show", &g_logShow, "errors / warnings\0normal\0detailed\0debug\0\0");
			Separator();
			const auto entries = RecentLog();
			int shown = 0;
			for (auto it = entries.rbegin(); it != entries.rend() && shown < 400; ++it) {
				const auto& e = *it;
				const int lvl = e.level == Level::Debug ? 3 : e.level == Level::Detail ? 2 : e.level == Level::Info ? 1 : 0;
				if (lvl > g_logShow) {
					continue;
				}
				if (g_logFilter[0] && !IContains(e.text, g_logFilter)) {
					continue;
				}
				const auto col = e.level == Level::Error ? kRed : e.level == Level::Warn ? kYellow : e.level == Level::Info ? kWhite : kGrey;
				TextColored(kGrey, "%s", e.time.c_str());
				SameLine();
				PushStyleColor(ImGuiCol_Text, col);
				TextWrapped("%s", e.text.c_str());
				PopStyleColor();
				++shown;
			}
			if (shown == 0) {
				TextColored(kGrey, "Nothing to show (newest first; the view keeps the last 800 lines, the file keeps everything).");
			}
			NSIM_TRY_END("Log")
		}

		void __stdcall RenderSettings()
		{
			NSIM_TRY_BEGIN
			auto s = GetSettings();
			bool changed = false;
			SeparatorText("View");
			AdvancedToggle();
			s = GetSettings();

			SeparatorText("Notifications (top-left messages)");
			changed |= Checkbox("Notifications on", &s.notifications);
			Tip("Master switch. Off by default. Each kind below has its own switch.");
			BeginDisabled(!s.notifications);
			Indent(16.0f);
			changed |= Checkbox("Inspect done (summary)", &s.notifyInspect);
			SameLine();
			changed |= Checkbox("... only when something is wrong", &s.notifyProblemsOnly);
			changed |= Checkbox("Nearby scan done", &s.notifyScan);
			changed |= Checkbox("Report file written", &s.notifyReport);
			changed |= Checkbox("NSIM errors", &s.notifyErrors);
			Tip("When NSIM itself fails (a file it cannot read, a crash it caught). The details are in the log.");
			changed |= Checkbox("Setup at game start (MO2 profile / archives read)", &s.notifySetup);
			SetNextItemWidth(240.0f);
			changed |= SliderInt("Min. time between messages (ms)", &s.notifyCooldownMs, 0, 10000);
			Tip("Messages that come faster are bundled into the next one: '... (+2 more)'.");
			Unindent(16.0f);
			EndDisabled();

			SeparatorText("Logging");
			LogLevelCombo(s, changed);
			changed |= Checkbox("Also print log lines in the game console (~)", &s.logToConsole);
			Tip("Normal / warning / error lines (not detailed or debug) are printed in the console as well.");

			SeparatorText("Checks");
			changed |= Checkbox("Read textures (size, mipmaps, format)", &s.readTextures);
			Tip("Off = only checks that textures exist. Faster with huge texture packs.");
			changed |= Checkbox("Read meshes (bones, SMP, _0/_1, loaded vs file)", &s.compareDisk);
			Tip("Off = only checks that meshes exist. Most checks need this.");
			if (Advanced()) {
				changed |= Checkbox("Compare losing skeletons (XPMSSE version check)", &s.compareLosers);
				changed |= Checkbox("Write a report file after every inspect", &s.autoReport);
			}

			SeparatorText("Nearby scan");
			SetNextItemWidth(240.0f);
			changed |= SliderInt("Radius (game units)", &s.scanRadius, 500, 10000);
			SetNextItemWidth(240.0f);
			changed |= SliderInt("Max characters", &s.scanMax, 1, 40);

			if (Advanced()) {
				SeparatorText("Mod Organizer 2 (Advanced)");
				if (!g_bufsLoaded) {
					std::snprintf(g_mo2, sizeof(g_mo2), "%s", s.mo2Instance.c_str());
					std::snprintf(g_profile, sizeof(g_profile), "%s", s.mo2Profile.c_str());
					g_bufsLoaded = true;
				}
				TextWrapped("Normally found by itself. Set it only when NSIM shows 'MO2 not found' while you use MO2.");
				SetNextItemWidth(420.0f);
				if (InputTextWithHint("Instance folder", "C:\\Modding\\MO2  (the folder with ModOrganizer.ini)", g_mo2, sizeof(g_mo2))) {
					s.mo2Instance = g_mo2;
					changed = true;
				}
				SetNextItemWidth(220.0f);
				if (InputTextWithHint("Profile", "(the selected profile)", g_profile, sizeof(g_profile))) {
					s.mo2Profile = g_profile;
					changed = true;
				}
				if (Button("Apply MO2 settings")) {
					Inspector::RefreshFiles();
				}
			}
			if (changed) {
				SetSettings(s);
			}
			Spacing();
			TextColored(kGrey, "Saved at once to Data\\SKSE\\Plugins\\NSIM_User.ini (delete it to go back to NSIM.ini).");
			NSIM_TRY_END("Settings")
		}

		void __stdcall RenderHelp()
		{
			NSIM_TRY_BEGIN
			SeparatorText("How to use");
			BulletText("Look at a character (or click it in the console), open this menu, press 'Inspect'.");
			BulletText("'What is wrong' lists every problem in plain words with a fix. The tree shows every part and where it comes from.");
			BulletText("'<- mod X (loose)' = the file that wins comes from MO2 mod X. 'overrides: A, B' = mods whose copy lost.");
			BulletText("Missing files also show if a switched-off MO2 mod has them.");
			BulletText("NSIM only reads. It never changes your game, files or saves.");
			SeparatorText("What you see -> what NSIM checks");
			const std::pair<const char*, const char*> rows[] = {
				{ "Purple skin / hair / eyes", "T1 missing texture (and which switched-off mod has it)" },
				{ "Invisible body part, hair or item", "M0 missing mesh, A2 no addon for this race, M1 old (LE) mesh" },
				{ "Dark face / wrong head", "F1 FaceGen vs NPC record, F3 FaceGen made for another head mesh, F2 FaceGen missing" },
				{ "Seam at wrists / ankles / neck", "S1 textures from different mods, S2 hands/feet for another body type" },
				{ "Mesh explodes / stretches", "W1 missing _0/_1, W2 _0 and _1 do not match, K1 bones missing in the skeleton" },
				{ "Blotchy or wrongly lit skin", "T2 normal map type does not fit the mesh, T3 diffuse/normal from different mods" },
				{ "Body sliders do nothing", "B1 morphs set but body built without morphs" },
				{ "No physics / jitter", "P1 SMP xml missing, P2 CBPC and SMP on the same bone, P3 bones missing, P4 DLL not loaded" },
				{ "Clipping outfit", "A3 outfit made for another body type, A1 slot mismatch" },
				{ "Old or wrong skeleton", "K2 XPMSSE lost to an older skeleton" },
				{ "Changed at runtime", "N1 loaded mesh/texture differs from the file (RaceMenu, NiOverride, skin swaps)" },
			};
			if (BeginTable("help", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
				TableSetupColumn("In game");
				TableSetupColumn("Checks");
				TableHeadersRow();
				for (auto& [a, b] : rows) {
					TableNextRow();
					TableNextColumn();
					TextWrapped("%s", a);
					TableNextColumn();
					TextWrapped("%s", b);
				}
				EndTable();
			}
			SeparatorText("Good to know");
			BulletText("Files are checked as they are on disk now. After changing mods, restart the game before you inspect again.");
			BulletText("Body family / head type are guesses from names and bones; treat S2 / A3 / H1 as hints.");
			BulletText("Console: nsim (crosshair or selection), nsim me, nsim show, nsim report, nsim scan, nsim log 0-3, nsim notify on|off, nsim help.");
			BulletText("Something odd? Set the log level to 2 or 3 on the 'Log' page, inspect again, and look at the log (or send NSIM.log with the report).");
			NSIM_TRY_END("Help")
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			Log(Level::Warn, "SKSE Menu Framework not installed - no menu. The console command 'nsim' still works.");
			return;
		}
		SKSEMenuFramework::SetSection("NSIM - Npc Source Inspect Menu");
		SKSEMenuFramework::AddSectionItem("Dashboard", RenderDashboard);
		SKSEMenuFramework::AddSectionItem("Inspect NPC", RenderInspect);
		SKSEMenuFramework::AddSectionItem("NPC Files", RenderAssets);
		SKSEMenuFramework::AddSectionItem("Nearby NPCs", RenderNearby);
		SKSEMenuFramework::AddSectionItem("Files and Mods (Advanced)", RenderFiles);
		SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
		SKSEMenuFramework::AddSectionItem("Log", RenderLog);
		SKSEMenuFramework::AddSectionItem("Help", RenderHelp);
		Log(Level::Info, "Menu registered in SKSE Menu Framework");
	}
}
