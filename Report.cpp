#include "Report.h"

namespace NSIM::Report
{
	namespace
	{
		const char* Mark(Sev a_sev)
		{
			switch (a_sev) {
			case Sev::Error: return "[!!]";
			case Sev::Warn: return "[! ]";
			case Sev::Info: return "[i ]";
			default: return "[ok]";
			}
		}

		void Walk(const Node& a_node, int a_depth, bool a_full, std::string& a_out)
		{
			const std::string pad(static_cast<std::size_t>(a_depth) * 2, ' ');
			a_out += pad + Mark(a_node.Worst()) + " " + a_node.label;
			if (!a_node.source.empty()) {
				a_out += "   <- " + a_node.source;
			}
			a_out += "\n";
			for (auto& l : a_node.lines) {
				if (l.advanced && !a_full) {
					continue;
				}
				a_out += pad + "      " + l.key + ": " + l.value + (l.sev == Sev::Error ? "   <-- MISSING" : "") + "\n";
			}
			for (auto& f : a_node.findings) {
				a_out += pad + "      " + Mark(f.sev) + " " + f.rule + " " + f.text + "\n";
				if (!f.fix.empty()) {
					a_out += pad + "           Fix: " + f.fix + "\n";
				}
			}
			for (auto& c : a_node.children) {
				Walk(c, a_depth + 1, a_full, a_out);
			}
		}
	}

	std::string Summary(const Result& a_result)
	{
		if (!a_result.ok) {
			return a_result.actor + ": " + (a_result.error.empty() ? "not inspected" : a_result.error);
		}
		if (a_result.errors == 0 && a_result.warnings == 0) {
			return std::format("{}: no problems found{}", a_result.actor, a_result.notes ? std::format(" ({} note{})", a_result.notes, a_result.notes == 1 ? "" : "s") : "");
		}
		return std::format("{}: {} problem{}, {} warning{}, {} note{}", a_result.actor, a_result.errors, a_result.errors == 1 ? "" : "s", a_result.warnings,
			a_result.warnings == 1 ? "" : "s", a_result.notes, a_result.notes == 1 ? "" : "s");
	}

	std::string FileStem(const Result& a_result)
	{
		std::string name;
		for (char ch : a_result.actor) {
			const auto u = static_cast<unsigned char>(ch);
			name += (std::isalnum(u) || ch == '-' || ch == '_') ? ch : '_';
		}
		if (name.empty()) {
			name = "NPC";
		}
		if (name.size() > 40) {
			name.resize(40);
		}
		return std::format("{}_{:08X}", name, a_result.refId);
	}

	std::string Assets(const Result& a_result, bool a_tabs)
	{
		std::string out;
		if (a_tabs) {
			out += "Status\tType\tFile\tSource\tOn disk\tOverrides\tUsed by\n";
		}
		for (auto& a : a_result.assets) {
			const auto& o = a.origin;
			const char* status = !o.exists ? "MISSING" : o.losers.empty() ? "ok" : "overrides";
			if (a_tabs) {
				out += std::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\n", status, a.kind, a.path, o.Short(), o.diskPath, Join(o.losers), Join(a.usedBy));
				continue;
			}
			out += std::format("  [{}] {:<18} {}\n", !o.exists ? "!!" : "ok", a.kind, a.path);
			out += "         from: " + o.Short() + "\n";
			if (!o.diskPath.empty()) {
				out += "         on disk: " + o.diskPath + "\n";
			}
			for (std::size_t i = 0; i < o.losers.size(); ++i) {
				out += "         overrides: " + o.losers[i] + (i < o.loserDisk.size() ? "  (" + o.loserDisk[i] + ")" : std::string{}) + "\n";
			}
			if (!o.exists && !o.disabled.empty()) {
				out += "         in switched-off mod: " + Join(o.disabled) + "\n";
			}
			if (!a.usedBy.empty()) {
				out += "         used by: " + Join(a.usedBy) + "\n";
			}
		}
		return out;
	}

	std::string Text(const Result& a_result, bool a_full)
	{
		std::string out;
		out += "NSIM - Npc Source Inspect Menu report\n";
		out += std::format("Time: {}   Character: {}   Reference: {:08X}\n", a_result.time, a_result.actor, a_result.refId);
		out += Summary(a_result) + "\n";
		if (!a_result.ok) {
			return out;
		}
		out += "\n==== Problems (worst first) ====\n";
		if (a_result.all.empty()) {
			out += "  none\n";
		}
		for (auto& f : a_result.all) {
			out += std::format("  {} {} [{}] {}\n", Mark(f.sev), f.rule, f.where, f.text);
			if (!f.fix.empty()) {
				out += "        Fix: " + f.fix + "\n";
			}
		}
		out += "\n==== Everything on this character ====\n";
		out += "  [!!] problem   [! ] warning   [i ] note   [ok] fine;   '<-' = where it comes from\n\n";
		Walk(a_result.root, 0, a_full, out);
		out += std::format("\n==== All files and assets ({}) ====\n", a_result.assets.size());
		out += Assets(a_result, false);
		out += "\nRule ids: F = FaceGen/head, H = head family, T = textures, S = seams, W = weight _0/_1, B = body morphs, A = armor/outfit, "
		       "M = missing/broken mesh, P = physics/collision, K = skeleton, N = loaded vs file, O = overlays.\n";
		return out;
	}
}
