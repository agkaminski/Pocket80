/* Pocket80 simulator - ROM images, symbols and disassembly */

#ifndef SIM_LOADER_H_
#define SIM_LOADER_H_

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

/* Load a raw binary or an Intel HEX file into a 32 KB image. Unused space is
 * filled with 0xff. On failure returns false and sets the error */
bool load_rom(const std::string &path, std::vector<uint8_t> &image, std::string &error);

bool read_file(const std::string &path, std::vector<uint8_t> &data);
bool write_file(const std::string &path, const uint8_t *data, size_t len);

class Symbols {
public:
	/* SDCC .noi or .map */
	bool load(const std::string &path);
	/* Find .noi or .map next to the ROM image. Returns the path or "" */
	std::string load_for_rom(const std::string &rom_path);
	void clear() { by_addr_.clear(); by_name_.clear(); }

	bool empty() const { return by_addr_.empty(); }
	const std::string *at(uint16_t addr) const;
	/* "main+0x12" or "" if there is no symbol close enough */
	std::string nearest(uint16_t addr) const;
	/* Symbol (with or without the leading underscore) or a hex number */
	bool resolve(const std::string &text, uint16_t &addr) const;
	const std::map<std::string, uint16_t> &all() const { return by_name_; }

private:
	void add(const std::string &name, uint16_t addr);

	std::map<uint16_t, std::string> by_addr_;
	std::map<std::string, uint16_t> by_name_;
};

/* Disassemble one instruction, returns its length */
int disassemble(uint16_t pc, const std::function<uint8_t(uint16_t)> &read, std::string &text);

#endif
