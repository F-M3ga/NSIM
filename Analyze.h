#pragma once

#include "Files.h"
#include "Snapshot.h"

// Turns a Snapshot into the NSIM tree: every part with its source, what it overrides and every problem found.
// No game dependency (runs on the worker thread and in unit tests).

namespace NSIM
{
	enum class Sev : int
	{
		Ok = 0,
		Info = 1,
		Warn = 2,
		Error = 3
	};
	const char* SevName(Sev a_sev);  // "OK", "note", "warning", "problem"

	struct Finding
	{
		std::string rule;  // "T1", "F1" ...
		Sev sev{ Sev::Info };
		std::string text;  // what is wrong, in plain words (what you see in game)
		std::string fix;   // what to do
		std::string where; // tree path, filled by the analysis ("Head > FaceGen")
	};

	struct Line
	{
		std::string key;
		std::string value;
		bool advanced{ false };  // only shown with "Show advanced"
		Sev sev{ Sev::Ok };      // colours the value (missing file = Error)
	};

	struct Node
	{
		std::string label;
		std::string source;  // short "where from" for the tree row
		std::vector<Line> lines;
		std::vector<Finding> findings;
		std::vector<Node> children;

		Sev Worst() const;  // worst finding here or below
		int Count(Sev a_sev) const;
	};

	// One file the character uses (mesh, texture, FaceGen, morph, physics xml, skeleton, plugin, config).
	struct Asset
	{
		std::string path;   // relative game path
		std::string kind;   // "Mesh", "Texture", "FaceGen mesh", "Plugin" ...
		std::vector<std::string> usedBy;  // which parts use it
		Origin origin;      // source, disk path, losers
	};
	std::string AssetKind(const std::string& a_path);

	struct Result
	{
		bool ok{ false };
		std::string error;
		std::string actor;
		std::uint32_t refId{ 0 };
		std::string time;
		double ms{ 0 };
		Node root;
		std::vector<Finding> all;  // every finding, worst first
		std::vector<Asset> assets; // every file this character uses, sorted by kind and path
		int errors{ 0 };
		int warnings{ 0 };
		int notes{ 0 };
	};

	struct AnalyzeOptions
	{
		bool readTextures{ true };   // DDS headers (size, mipmaps, format)
		bool compareDisk{ true };    // read nifs: bones, SMP, vertex counts, loaded vs file
		bool compareLosers{ true };  // read losing copies of the skeleton (version check)
		std::size_t maxNifBytes{ 64u << 20 };
	};

	Result Analyze(const Snapshot& a_snap, Files& a_files, const AnalyzeOptions& a_opt);

	// Body family guess from shape names / bones / path: "3BA", "CBBE", "BHUNP", "UNP", "HIMBO", "SOS", "TNG", "vanilla" or "".
	std::string BodyFamily(const std::string& a_path, const std::vector<std::string>& a_shapeNames, const std::vector<std::string>& a_bones);
	// families whose meshes fit each other share a group ("3BA" -> "CBBE", "BHUNP" -> "UNP")
	std::string BodyGroup(const std::string& a_family);
	// Head family guess: "High Poly Head", "vanilla" or "".
	std::string HeadFamily(const std::string& a_path);
}
