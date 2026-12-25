/* Pocket80 simulator - ROM images, symbols and disassembly */

#include "loader.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

#include "z80dasm.h"

static constexpr size_t kRomSize = 0x8000;

bool read_file(const std::string &path, std::vector<uint8_t> &data)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		return false;
	}
	data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	return !file.bad();
}

bool write_file(const std::string &path, const uint8_t *data, size_t len)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file.write(reinterpret_cast<const char *>(data), len);
	file.close();
	return !file.fail();
}

static bool parse_hex(const std::vector<uint8_t> &data, std::vector<uint8_t> &image, std::string &error)
{
	std::istringstream in(std::string(data.begin(), data.end()));
	std::string line;
	uint32_t base = 0;
	int number = 0;

	while (std::getline(in, line)) {
		++number;
		while (!line.empty() && isspace(static_cast<unsigned char>(line.back()))) {
			line.pop_back();
		}
		if (line.empty()) {
			continue;
		}

		std::vector<uint8_t> rec;
		bool ok = line[0] == ':' && line.size() % 2 == 1;
		for (size_t i = 1; ok && i + 1 < line.size(); i += 2) {
			char byte[3] = { line[i], line[i + 1], 0 };
			char *end;
			rec.push_back(strtoul(byte, &end, 16));
			ok = isxdigit(static_cast<unsigned char>(byte[0])) && end == byte + 2;
		}
		uint8_t sum = 0;
		for (uint8_t b : rec) {
			sum += b;
		}
		if (!ok || rec.size() < 5 || rec.size() != rec[0] + 5u || sum != 0) {
			error = "Intel HEX: invalid record in line " + std::to_string(number);
			return false;
		}

		uint32_t addr = (rec[1] << 8) | rec[2];
		switch (rec[3]) {
		case 0:
			for (int i = 0; i < rec[0]; ++i) {
				uint32_t dest = base + addr + i;
				if (dest >= kRomSize) {
					error = "Intel HEX: data outside of the ROM in line " + std::to_string(number);
					return false;
				}
				image[dest] = rec[4 + i];
			}
			break;
		case 1:
			return true;
		case 2:
		case 4:
			if (rec[0] != 2) {
				error = "Intel HEX: invalid record in line " + std::to_string(number);
				return false;
			}
			base = ((rec[4] << 8) | rec[5]) << (rec[3] == 2 ? 4 : 16);
			break;
		default:
			break;
		}
	}

	error = "Intel HEX: no end of file record";
	return false;
}

bool load_rom(const std::string &path, std::vector<uint8_t> &image, std::string &error)
{
	std::vector<uint8_t> data;

	if (!read_file(path, data)) {
		error = "Cannot read " + path;
		return false;
	}
	if (data.empty()) {
		error = path + " is empty";
		return false;
	}

	std::vector<uint8_t> out(kRomSize, 0xff);

	std::string ext = path.substr(std::min(path.size(), path.find_last_of('.')));
	std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
	if (ext == ".hex" || ext == ".ihx" || ext == ".ihex") {
		if (!parse_hex(data, out, error)) {
			return false;
		}
	}
	else {
		if (data.size() > kRomSize) {
			error = path + " does not fit in the ROM (" + std::to_string(data.size()) + " bytes)";
			return false;
		}
		std::copy(data.begin(), data.end(), out.begin());
	}

	image = std::move(out);
	return true;
}

void Symbols::add(const std::string &name, uint16_t addr)
{
	/* Skip area bounds and linker internals */
	if (name.empty() || name[0] == '.' || name.compare(0, 3, "l__") == 0 || name.compare(0, 3, "s__") == 0) {
		return;
	}
	by_name_[name] = addr;
	by_addr_.emplace(addr, name);
}

bool Symbols::load(const std::string &path)
{
	std::ifstream file(path);
	if (!file) {
		return false;
	}

	clear();
	std::string line;
	while (std::getline(file, line)) {
		char name[256];
		unsigned addr;

		if (sscanf(line.c_str(), "DEF %255s 0x%x", name, &addr) == 2) {
			add(name, addr);
			continue;
		}

		/* .map: "     00000200  _main     main" */
		int digits = 0;
		if (line.size() > 5 && line[0] == ' ' &&
				sscanf(line.c_str(), " %8x%n %255s", &addr, &digits, name) == 2 &&
				digits >= 8 && !strchr("0123456789", name[0]) && line.find('=') == std::string::npos) {
			add(name, addr);
		}
	}

	return !empty();
}

std::string Symbols::load_for_rom(const std::string &rom_path)
{
	size_t slash = rom_path.find_last_of('/');
	size_t dot = rom_path.find_last_of('.');
	std::string stem = (dot != std::string::npos && (slash == std::string::npos || dot > slash)) ?
		rom_path.substr(0, dot) : rom_path;

	for (const char *ext : { ".noi", ".map" }) {
		if (load(stem + ext)) {
			return stem + ext;
		}
	}
	clear();
	return "";
}

const std::string *Symbols::at(uint16_t addr) const
{
	auto it = by_addr_.find(addr);
	return it == by_addr_.end() ? nullptr : &it->second;
}

std::string Symbols::nearest(uint16_t addr) const
{
	auto it = by_addr_.upper_bound(addr);
	if (it == by_addr_.begin()) {
		return "";
	}
	--it;

	unsigned offset = addr - it->first;
	if (offset == 0) {
		return it->second;
	}
	/* Do not name RAM after the last symbol in the ROM */
	if (offset > 0x400 || (it->first ^ addr) & 0x8000) {
		return "";
	}
	char text[16];
	snprintf(text, sizeof(text), "+0x%x", offset);
	return it->second + text;
}

bool Symbols::resolve(const std::string &text, uint16_t &addr) const
{
	for (const std::string &name : { text, "_" + text }) {
		auto it = by_name_.find(name);
		if (it != by_name_.end()) {
			addr = it->second;
			return true;
		}
	}

	char *end;
	unsigned long val = strtoul(text.c_str(), &end, 16);
	if (text.empty() || *end != '\0' || val > 0xffff) {
		return false;
	}
	addr = val;
	return true;
}

int disassemble(uint16_t pc, const std::function<uint8_t(uint16_t)> &read, std::string &text)
{
	struct Context {
		const std::function<uint8_t(uint16_t)> &read;
		uint16_t pc;
		std::string &text;
	} ctx = { read, pc, text };

	text.clear();
	uint16_t next = z80dasm_op(pc,
		[](void *arg) {
			Context *c = static_cast<Context *>(arg);
			return c->read(c->pc++);
		},
		[](char ch, void *arg) { static_cast<Context *>(arg)->text += ch; },
		&ctx);

	return static_cast<uint16_t>(next - pc);
}
