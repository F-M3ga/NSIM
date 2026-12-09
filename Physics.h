#pragma once

#include "Files.h"

// SMP xml files and CBPC config files: which bones / nodes they drive. Read only, no game dependency.
namespace NSIM::Phys
{
	struct SmpXml
	{
		std::string error;
		std::vector<std::string> bones;   // <bone name="..."> (all)
		std::set<std::string> moving;     // lower case: bones with mass > 0 (the ones physics really moves)
		std::vector<std::string> shapes;  // <per-vertex-shape name> / <per-triangle-shape name> (mesh shapes it needs)
	};
	SmpXml ReadSmpXml(const std::string& a_text);
	// File bytes as text: handles UTF-16 (some SMP xml files are saved that way) and a UTF-8 BOM.
	std::string TextFromBytes(const Bytes& a_bytes);

	struct Cbpc
	{
		bool found{ false };                 // any CBPC config file exists
		std::set<std::string> bounceNodes;   // lower case: nodes CBPC moves ([ConfigMap] of CBPCMasterConfig*.txt)
		std::set<std::string> affected;      // lower case: collision [AffectedNodes]
		std::set<std::string> colliders;     // lower case: collision [ColliderNodes]
		std::vector<std::string> files;      // files read
	};
	// a_files: "skse\\plugins\\cbpcmasterconfig.txt" ... (relative), a_read: reads one file's text.
	Cbpc ReadCbpc(const std::vector<std::string>& a_files, const std::function<bool(const std::string&, std::string&)>& a_read);
}
