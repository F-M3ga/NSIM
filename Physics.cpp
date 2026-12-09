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

	std::string TextFromBytes(const Bytes& a_bytes)
	{
		if (a_bytes.size() >= 2 && ((a_bytes[0] == 0xFF && a_bytes[1] == 0xFE) || (a_bytes[0] == 0xFE && a_bytes[1] == 0xFF))) {
			const bool little = a_bytes[0] == 0xFF;
			std::string out;
			out.reserve(a_bytes.size() / 2);
			for (std::size_t i = 2; i + 1 < a_bytes.size(); i += 2) {
				const std::uint16_t ch = little ? (a_bytes[i] | (a_bytes[i + 1] << 8)) : ((a_bytes[i] << 8) | a_bytes[i + 1]);
				out += ch < 0x80 ? static_cast<char>(ch) : '?';
			}
			return out;
		}
		std::size_t start = 0;
		if (a_bytes.size() >= 3 && a_bytes[0] == 0xEF && a_bytes[1] == 0xBB && a_bytes[2] == 0xBF) {
			start = 3;
		}
		return std::string(a_bytes.begin() + static_cast<std::ptrdiff_t>(start), a_bytes.end());
	}

	namespace
	{
		// <tag ...> ... </tag> (or self-closing): returns the inner text, sets a_end past the element
		std::string ElementBody(const std::string& a_text, std::size_t a_open, const char* a_tag, std::size_t& a_end)
		{
			const auto gt = a_text.find('>', a_open);
			if (gt == std::string::npos) {
				a_end = a_text.size();
				return {};
			}
			if (gt > a_open && a_text[gt - 1] == '/') {
				a_end = gt + 1;
				return {};
			}
			const std::string close = std::string("</") + a_tag;
			const auto c = a_text.find(close, gt);
			if (c == std::string::npos) {
				a_end = gt + 1;
				return {};
			}
			a_end = c + close.size();
			return a_text.substr(gt + 1, c - gt - 1);
		}

		std::optional<float> MassIn(const std::string& a_body)
		{
			const auto m = a_body.find("<mass>");
			if (m == std::string::npos) {
				return std::nullopt;
			}
			try {
				return std::stof(a_body.substr(m + 6, 32));
			} catch (...) {
				return std::nullopt;
			}
		}
	}

	SmpXml ReadSmpXml(const std::string& a_text)
	{
		SmpXml x;
		if (a_text.find("<system") == std::string::npos) {
			x.error = "not an SMP physics xml (no <system>)";
			return x;
		}
		Collect(a_text, "per-vertex-shape", x.shapes);
		Collect(a_text, "per-triangle-shape", x.shapes);
		// bones in file order; mass from the bone, else its template / the current <bone-default> (FSMP rules)
		float current = 0.0f;
		std::map<std::string, float> named;
		std::size_t pos = 0;
		while (pos < a_text.size()) {
			const auto b = a_text.find("<bone", pos);
			if (b == std::string::npos) {
				break;
			}
			const auto after = b + 5;
			const bool isDefault = a_text.compare(after, 8, "-default") == 0;
			const bool isBone = !isDefault && after < a_text.size() && (a_text[after] == ' ' || a_text[after] == '\t' || a_text[after] == '\r' || a_text[after] == '\n');
			if (!isDefault && !isBone) {
				pos = after;
				continue;
			}
			std::size_t end = 0;
			const auto body = ElementBody(a_text, b, isDefault ? "bone-default" : "bone", end);
			const auto mass = MassIn(body);
			if (isDefault) {
				const auto name = Attr(a_text, b, "name");
				const auto extends = Attr(a_text, b, "extends");
				float base = current;
				if (!extends.empty()) {
					if (auto it = named.find(extends); it != named.end()) {
						base = it->second;
					}
				}
				const float value = mass.value_or(base);
				if (!name.empty()) {
					named[name] = value;
				} else {
					current = value;
				}
			} else {
				const auto name = Attr(a_text, b, "name");
				float value = current;
				if (const auto tpl = Attr(a_text, b, "template"); !tpl.empty()) {
					if (auto it = named.find(tpl); it != named.end()) {
						value = it->second;
					}
				}
				value = mass.value_or(value);
				if (!name.empty()) {
					if (std::find(x.bones.begin(), x.bones.end(), name) == x.bones.end()) {
						x.bones.push_back(name);
					}
					if (value > 0.0f) {
						x.moving.insert(Lower(name));
					}
				}
			}
			pos = std::max(end, after);
		}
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
