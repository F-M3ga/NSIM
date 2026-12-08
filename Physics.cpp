#include "Physics.h"

namespace NSIM::Phys
{
	namespace
	{
		// value of attribute a_attr inside the tag that starts at a_pos ("<bone name="x" ...>")
		std::string Attr(const std::string& a_text, std::size_t a_pos, const char* a_attr)
		{
			const auto end = a_text.find('>', a_pos);
			if (end == std::string::npos) {
				return {};
			}
			const std::string tag = a_text.substr(a_pos, end - a_pos);
			const std::string key = std::string(a_attr) + "=";
			auto k = tag.find(key);
			if (k == std::string::npos) {
				return {};
			}
			k += key.size();
			if (k >= tag.size()) {
				return {};
			}
			const char q = tag[k];
			if (q != '"' && q != '\'') {
				return {};
			}
			const auto close = tag.find(q, k + 1);
			return close == std::string::npos ? std::string{} : tag.substr(k + 1, close - k - 1);
		}

		void Collect(const std::string& a_text, const char* a_tag, std::vector<std::string>& a_out)
		{
			const std::string open = std::string("<") + a_tag;
			std::size_t pos = 0;
			while ((pos = a_text.find(open, pos)) != std::string::npos) {
				const char next = pos + open.size() < a_text.size() ? a_text[pos + open.size()] : '\0';
				if (next == ' ' || next == '\t' || next == '\r' || next == '\n') {
					auto n = Attr(a_text, pos, "name");
					if (!n.empty() && std::find(a_out.begin(), a_out.end(), n) == a_out.end()) {
						a_out.push_back(std::move(n));
					}
				}
				pos += open.size();
			}
		}

		std::string StripComment(std::string a_line)
		{
			for (const char* c : { "#", ";", "//" }) {
				if (auto p = a_line.find(c); p != std::string::npos) {
					a_line.erase(p);
				}
			}
			return Trim(a_line);
		}
	}

	SmpXml ReadSmpXml(const std::string& a_text)
	{
		SmpXml x;
		if (a_text.find("<system") == std::string::npos) {
			x.error = "not an SMP physics xml (no <system>)";
			return x;
		}
		Collect(a_text, "bone", x.bones);
		Collect(a_text, "per-vertex-shape", x.shapes);
		Collect(a_text, "per-triangle-shape", x.shapes);
		return x;
	}

	Cbpc ReadCbpc(const std::vector<std::string>& a_files, const std::function<bool(const std::string&, std::string&)>& a_read)
	{
		Cbpc c;
		for (auto& f : a_files) {
			const auto name = Lower(FileNameOf(f));
			const bool master = name.starts_with("cbpcmasterconfig");
			const bool collision = name.starts_with("cbpcollisionconfig");
			const bool bounce = !master && !collision && name.starts_with("cbpconfig");
			if (!master && !collision && !bounce) {
				continue;
			}
			std::string text;
			if (!a_read(f, text)) {
				continue;
			}
			c.found = true;
			c.files.push_back(FileNameOf(f));
			if (bounce) {
				continue;  // values only; the nodes come from the master config
			}
			std::istringstream in(text);
			std::string line, section;
			while (std::getline(in, line)) {
				line = StripComment(line);
				if (line.empty()) {
					continue;
				}
				if (line.front() == '[') {
					const auto close = line.find(']');
					section = Lower(Trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
					continue;
				}
				if (master && section == "configmap") {
					const auto eq = line.find('=');
					if (eq != std::string::npos) {
						const auto node = Lower(Trim(line.substr(0, eq)));
						if (!node.empty()) {
							c.bounceNodes.insert(node);
						}
					}
				} else if (collision && (section == "affectednodes" || section == "collidernodes")) {
					const auto node = Lower(Trim(line.substr(0, line.find('='))));
					if (!node.empty()) {
						(section == "affectednodes" ? c.affected : c.colliders).insert(node);
					}
				}
			}
		}
		return c;
	}
}
