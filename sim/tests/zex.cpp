/* Pocket80 simulator - runs a CP/M instruction exerciser on the bare CPU */

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "loader.h"
#include "z80.h"

int main(int argc, char *argv[])
{
	std::vector<uint8_t> image, mem(0x10000);

	if (argc != 2 || !read_file(argv[1], image) || image.size() > 0xf000) {
		fprintf(stderr, "Usage: zex IMAGE\n");
		return 1;
	}
	std::copy(image.begin(), image.end(), mem.begin() + 0x100);

	/* BDOS call is trapped at address 5, jump to 0 ends the program */
	mem[0x0005] = 0xc9;
	mem[0x0006] = 0x00;
	mem[0x0007] = 0xf0;

	z80_t cpu;
	(void)z80_init(&cpu);
	uint64_t pins = z80_prefetch(&cpu, 0x100);
	std::string out;

	auto put = [&out](char c) {
		out += c;
		putchar(c);
		if (c == '\n') {
			fflush(stdout);
		}
	};

	for (;;) {
		pins = z80_tick(&cpu, pins);
		if (pins & Z80_MREQ) {
			uint16_t addr = Z80_GET_ADDR(pins);
			if (pins & Z80_RD) {
				Z80_SET_DATA(pins, static_cast<uint64_t>(mem[addr]));
			}
			else if (pins & Z80_WR) {
				mem[addr] = Z80_GET_DATA(pins);
			}
		}
		if (!(pins & Z80_M1) || Z80_GET_ADDR(pins) > 5 || !z80_opdone(&cpu)) {
			continue;
		}
		if (Z80_GET_ADDR(pins) == 0) {
			break;
		}
		if (Z80_GET_ADDR(pins) == 5) {
			if (cpu.c == 2) {
				put(cpu.e);
			}
			else if (cpu.c == 9) {
				for (uint16_t p = cpu.de; mem[p] != '$'; ++p) {
					put(mem[p]);
				}
			}
		}
	}

	bool ok = out.find("ERROR") == std::string::npos && out.find("Tests complete") != std::string::npos;
	printf("\n%s\n", ok ? "PASSED" : "FAILED");
	return ok ? 0 : 1;
}
