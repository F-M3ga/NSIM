#include "Inspector.h"
#include "Collect.h"
#include "Core.h"
#include "Env.h"
#include "Files.h"
#include "Report.h"
#include "Settings.h"

namespace NSIM::Inspector
{
	namespace
	{
		std::mutex g_lock;
		std::shared_ptr<const Result> g_current;
		std::deque<std::shared_ptr<const Result>> g_history;
		std::string g_status = "Nothing inspected yet.";
		std::atomic<int> g_pending{ 0 };

		std::vector<Row> g_rows;
		std::atomic<bool> g_scanning{ false };

		std::string g_lookup;

		void SetStatus(const std::string& a_text)
		{
			std::lock_guard l(g_lock);
			g_status = a_text;
		}

		AnalyzeOptions Options()
		{
			const auto s = GetSettings();
			AnalyzeOptions o;
			o.readTextures = s.readTextures;
			o.compareDisk = s.compareDisk;
			o.compareLosers = s.compareLosers;
			return o;
		}

		RE::Actor* Resolve(Target a_target, std::uint32_t a_refId, std::string& a_why)
		{
			switch (a_target) {
			case Target::Player:
				return RE::PlayerCharacter::GetSingleton();
			case Target::Console:
				if (auto ref = RE::Console::GetSelectedRef()) {
					if (auto a = ref->As<RE::Actor>()) {
						return a;
					}
					a_why = "The console selection is not a character";
					return nullptr;
				}
				a_why = "Nothing selected in the console (open the console and click a character)";
				return nullptr;
			case Target::Crosshair:
				if (auto pick = RE::CrosshairPickData::GetSingleton()) {
					if (auto ref = pick->GetActiveTarget().get()) {
						if (auto a = ref->As<RE::Actor>()) {
							return a;
						}
					}
				}
				a_why = "No character under the crosshair (look at an NPC, then open the menu)";
				return nullptr;
			case Target::Reference:
				if (auto a = RE::TESForm::LookupByID<RE::Actor>(a_refId)) {
					return a;
				}
				a_why = std::format("Character {:08X} is no longer loaded", a_refId);
				return nullptr;
			}
			return nullptr;
		}

		std::shared_ptr<const Result> Run(const Snapshot& a_snap)
		{
			const auto start = NowMs();
			auto r = std::make_shared<Result>(Analyze(a_snap, Files::Get(), Options()));
			r->ms = static_cast<double>(NowMs() - start);
			return r;
		}

		void Publish(const std::shared_ptr<const Result>& a_result)
		{
			{
				std::lock_guard l(g_lock);
				g_current = a_result;
				std::erase_if(g_history, [&](auto& h) { return h->refId == a_result->refId; });
				g_history.push_front(a_result);
				while (g_history.size() > 12) {
					g_history.pop_back();
				}
				g_status = Report::Summary(*a_result) + std::format("  ({:.0f} ms)", a_result->ms);
			}
			Log(Level::Info, std::format("Inspected {} ({:.0f} ms, {} files)", Report::Summary(*a_result), a_result->ms, a_result->assets.size()));
			if (LogOn(Level::Detail)) {
				for (auto& f : a_result->all) {
					Log(Level::Detail, std::format("  {} {} [{}] {}", SevName(f.sev), f.rule, f.where, f.text));
				}
			}
			if (LogOn(Level::Debug)) {
				for (auto& a : a_result->assets) {
					Log(Level::Debug, std::format("  file {} {} <- {} | {}", a.kind, a.path, a.origin.Short(), a.origin.diskPath));
				}
			}
			Notify(Note::Inspect, Report::Summary(*a_result), a_result->errors + a_result->warnings > 0);
			if (GetSettings().autoReport) {
				WriteReport(*a_result);
			}
		}
	}

	void Inspect(Target a_target, std::uint32_t a_refId)
	{
		++g_pending;
		SetStatus("Inspecting ...");
		GameTask([a_target, a_refId]() {
			std::string why;
			auto actor = Resolve(a_target, a_refId, why);
			if (!actor) {
				--g_pending;
				SetStatus(why);
				Log(Level::Detail, "inspect: " + why);
				return;
			}
			const auto t0 = NowMs();
			auto snap = std::make_shared<Snapshot>(Collect::Capture(actor));
			Log(Level::Debug, std::format("captured {} on the game thread in {} ms: {} head parts, {} pieces, {} live face shapes, {} nodes, {} morphs{}", snap->name,
								  NowMs() - t0, snap->headParts.size(), snap->pieces.size(), snap->faceShapes.size(), snap->nodes.size(), snap->morphs.size(),
								  snap->ok ? "" : " - " + snap->error));
			SetStatus("Inspecting " + snap->name + " (reading files) ...");
			WorkerTask([snap]() {
				auto r = Run(*snap);
				Publish(r);
				--g_pending;
			});
		});
	}

	bool Busy() { return g_pending.load() > 0; }

	std::string Status()
	{
		std::lock_guard l(g_lock);
		return g_status;
	}

	std::shared_ptr<const Result> Current()
	{
		std::lock_guard l(g_lock);
		return g_current;
	}

	std::vector<std::shared_ptr<const Result>> History()
	{
		std::lock_guard l(g_lock);
		return { g_history.begin(), g_history.end() };
	}

	void Show(const std::shared_ptr<const Result>& a_result)
	{
		std::lock_guard l(g_lock);
		g_current = a_result;
	}

	void ScanNearby()
	{
		if (g_scanning.exchange(true)) {
			return;
		}
		Log(Level::Detail, "nearby scan started");
		GameTask([]() {
			const auto s = GetSettings();
			struct Hit
			{
				RE::Actor* actor;
				float distance;
			};
			std::vector<Hit> hits;
			auto player = RE::PlayerCharacter::GetSingleton();
			auto lists = RE::ProcessLists::GetSingleton();
			if (player && lists) {
				const auto pos = player->GetPosition();
				for (auto& h : lists->highActorHandles) {
					auto a = h.get();
					if (!a || a->IsDisabled() || !a->Is3DLoaded()) {
						continue;
					}
					const float d = pos.GetDistance(a->GetPosition());
					if (d <= static_cast<float>(s.scanRadius)) {
						hits.push_back({ a.get(), d });
					}
				}
			}
			std::sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.distance < b.distance; });
			if (hits.size() > static_cast<std::size_t>(s.scanMax)) {
				hits.resize(static_cast<std::size_t>(s.scanMax));
			}
			auto snaps = std::make_shared<std::vector<Snapshot>>();
			std::vector<Row> rows;
			for (auto& h : hits) {
				snaps->push_back(Collect::Capture(h.actor));
				Row r;
				r.refId = h.actor->GetFormID();
				r.name = snaps->back().name;
				r.distance = h.distance;
				rows.push_back(std::move(r));
			}
			{
				std::lock_guard l(g_lock);
				g_rows = rows;
			}
			SetStatus(std::format("Scanning {} nearby character(s) ...", rows.size()));
			WorkerTask([snaps]() {
				for (std::size_t i = 0; i < snaps->size(); ++i) {
					auto r = Run((*snaps)[i]);
					std::lock_guard l(g_lock);
					if (i < g_rows.size()) {
						auto& row = g_rows[i];
						row.done = true;
						row.errors = r->errors;
						row.warnings = r->warnings;
						row.notes = r->notes;
						row.top = r->all.empty() ? std::string{} : r->all.front().text;
						row.result = r;
					}
				}
				g_scanning = false;
				int bad = 0;
				{
					std::lock_guard l(g_lock);
					for (auto& row : g_rows) {
						bad += (row.errors + row.warnings) > 0 ? 1 : 0;
						Log(Level::Detail, std::format("  scan: {} - {} problem(s), {} warning(s){}", row.name, row.errors, row.warnings, row.top.empty() ? "" : " - " + row.top));
					}
				}
				const auto msg = std::format("Nearby scan done: {} character(s), {} with problems", snaps->size(), bad);
				SetStatus(msg);
				Log(Level::Info, msg);
				Notify(Note::Scan, msg);
			});
		});
	}

	std::vector<Row> Nearby()
	{
		std::lock_guard l(g_lock);
		return g_rows;
	}

	bool Scanning() { return g_scanning.load(); }

	std::string WriteReport(const Result& a_result, bool a_full)
	{
		const auto path = OutputDir() / U8(Report::FileStem(a_result) + ".txt");
		std::ofstream f(path, std::ios::trunc | std::ios::binary);
		if (!f) {
			Log(Level::Warn, "Could not write the report " + Str(path));
			return "!Could not write " + Str(path);
		}
		f << Report::Text(a_result, a_full);
		f.close();
		Log(Level::Info, "Report written: " + Str(path));
		Notify(Note::Report, "report written: " + Str(path.filename()));
		return Str(path);
	}

	void RefreshFiles()
	{
		Log(Level::Info, "Re-reading MO2 and archive setup");
		Files::Get().ClearCache();
		Env::Reload();
		SetStatus("File setup re-read (MO2, archives).");
	}

	void LookupFile(const std::string& a_path)
	{
		{
			std::lock_guard l(g_lock);
			g_lookup = "looking up ...";
		}
		WorkerTask([p = a_path]() {
			const auto o = Files::Get().Find(p);
			std::string t = o.path + "\n" + o.Long();
			if (!o.exists && !o.disabled.empty()) {
				t += "\nIn switched-off mod(s): " + Join(o.disabled);
			}
			if (!o.exists && !o.known.empty()) {
				t += "\nUsually from: " + o.known;
			}
			std::lock_guard l(g_lock);
			g_lookup = t;
		});
	}

	std::string LookupResult()
	{
		std::lock_guard l(g_lock);
		return g_lookup;
	}
}
