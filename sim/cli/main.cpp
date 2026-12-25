/* Pocket80 simulator - command line runner, for scripts and CI */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <getopt.h>

#include "board.h"
#include "loader.h"
#include "pty.h"

static const char usage[] =
	"Usage: pocket80-cli [options] ROM\n"
	"Run a ROM image (.bin, .hex, .ihx) without a window.\n"
	"\n"
	"  -t, --time MS           simulated time to run after the reset (default 1000)\n"
	"  -k, --key KEY@MS[+LEN]  press KEY at MS for LEN ms (default 100), can be repeated\n"
	"                          keys: 0-9 A-F F1-F4 INC DEC SEL GO!\n"
	"  -i, --uart-in FILE      send FILE to the USB serial port\n"
	"  -I, --uart-in-at MS     when to start sending (default 0)\n"
	"  -o, --uart-out FILE     save data sent by the USB serial port, - for stdout\n"
	"  -d, --dump FILE         save 64 KB of memory at the end\n"
	"      --eeprom FILE       I2C EEPROM contents, loaded at start and saved if changed\n"
	"  -b, --break ADDR        stop at an address or a symbol, can be repeated\n"
	"      --expect TEXT       fail unless the display shows TEXT at the end\n"
	"      --until-halt        stop when the CPU executes HALT with interrupts disabled\n"
	"      --unprotected       start with ROM write protection off\n"
	"      --ram FILL          RAM at power up: random (default), 00..ff\n"
	"      --seed N            seed of the random RAM contents (default 1)\n"
	"      --pty               run in real time with serial ports as pseudo terminals\n"
	"  -r, --regs              print CPU registers at the end\n"
	"  -v, --verbose           print warnings from the simulated hardware\n"
	"  -h, --help\n"
	"\n"
	"The display contents are printed at the end.\n"
	"Exit code: 0 - ok, 1 - error, 2 - the display differs from --expect.\n";

struct KeyEvent {
	uint64_t time;
	int key;
	bool pressed;
};

static uint64_t ms_to_ticks(double ms)
{
	return static_cast<uint64_t>(ms * Board::kClock / 1000);
}

static int fail(const std::string &text)
{
	fprintf(stderr, "pocket80-cli: %s\n", text.c_str());
	return 1;
}

static bool parse_ms(const char *text, double &out)
{
	char *end;
	out = strtod(text, &end);
	return end != text && *end == '\0' && out >= 0;
}

static bool parse_key(const std::string &text, std::vector<KeyEvent> &events)
{
	size_t at = text.find('@');
	if (at == std::string::npos) {
		return false;
	}
	size_t plus = text.find('+', at);
	double start, len = 100;
	int key = Keyboard::find(text.substr(0, at).c_str());

	if (key < 0 || !parse_ms(text.substr(at + 1, plus == std::string::npos ? plus : plus - at - 1).c_str(), start) ||
			(plus != std::string::npos && !parse_ms(text.c_str() + plus + 1, len))) {
		return false;
	}
	events.push_back({ ms_to_ticks(start), key, true });
	events.push_back({ ms_to_ticks(start + len), key, false });
	return true;
}

int main(int argc, char *argv[])
{
	enum { kEeprom = 256, kExpect, kUntilHalt, kUnprotected, kRam, kSeed, kPty };
	static const struct option options[] = {
		{ "time", required_argument, nullptr, 't' },
		{ "key", required_argument, nullptr, 'k' },
		{ "uart-in", required_argument, nullptr, 'i' },
		{ "uart-in-at", required_argument, nullptr, 'I' },
		{ "uart-out", required_argument, nullptr, 'o' },
		{ "dump", required_argument, nullptr, 'd' },
		{ "eeprom", required_argument, nullptr, kEeprom },
		{ "break", required_argument, nullptr, 'b' },
		{ "expect", required_argument, nullptr, kExpect },
		{ "until-halt", no_argument, nullptr, kUntilHalt },
		{ "unprotected", no_argument, nullptr, kUnprotected },
		{ "ram", required_argument, nullptr, kRam },
		{ "seed", required_argument, nullptr, kSeed },
		{ "pty", no_argument, nullptr, kPty },
		{ "regs", no_argument, nullptr, 'r' },
		{ "verbose", no_argument, nullptr, 'v' },
		{ "help", no_argument, nullptr, 'h' },
		{ nullptr, 0, nullptr, 0 },
	};

	Board board;
	std::vector<KeyEvent> keys;
	std::vector<std::string> breaks;
	std::vector<uint8_t> uart_in;
	std::string uart_out, dump, eeprom, expect;
	double time_ms = 1000, uart_in_at = 0;
	bool regs = false, verbose = false, until_halt = false, use_pty = false, check = false;

	board.skip_reset_delay = true;

	int opt;
	while ((opt = getopt_long(argc, argv, "t:k:i:I:o:d:b:rvh", options, nullptr)) != -1) {
		switch (opt) {
		case 't':
			if (!parse_ms(optarg, time_ms)) {
				return fail("invalid time");
			}
			break;
		case 'k':
			if (!parse_key(optarg, keys)) {
				return fail(std::string("invalid key event ") + optarg);
			}
			break;
		case 'i':
			if (!read_file(optarg, uart_in)) {
				return fail(std::string("cannot read ") + optarg);
			}
			break;
		case 'I':
			if (!parse_ms(optarg, uart_in_at)) {
				return fail("invalid time");
			}
			break;
		case 'o': uart_out = optarg; break;
		case 'd': dump = optarg; break;
		case 'b': breaks.push_back(optarg); break;
		case kEeprom: eeprom = optarg; break;
		case kExpect: expect = optarg; check = true; break;
		case kUntilHalt: until_halt = true; break;
		case kUnprotected: board.rom.protect = false; break;
		case kRam:
			if (strcmp(optarg, "random") != 0) {
				char *end;
				unsigned long val = strtoul(optarg, &end, 16);
				if (end == optarg || *end || val > 0xff) {
					return fail("invalid RAM fill");
				}
				board.ram_init = Board::RamInit::kFill;
				board.ram_fill = val;
			}
			break;
		case kSeed: board.seed = strtoul(optarg, nullptr, 0); break;
		case kPty: use_pty = true; break;
		case 'r': regs = true; break;
		case 'v': verbose = true; break;
		case 'h': fputs(usage, stdout); return 0;
		default: fputs(usage, stderr); return 1;
		}
	}
	if (optind != argc - 1) {
		fputs(usage, stderr);
		return 1;
	}

	std::string rom = argv[optind], error;
	std::vector<uint8_t> image;
	if (!load_rom(rom, image, error)) {
		return fail(error);
	}
	std::copy(image.begin(), image.end(), board.rom.data.begin());

	Symbols symbols;
	symbols.load_for_rom(rom);
	for (const std::string &name : breaks) {
		uint16_t addr;
		if (!symbols.resolve(name, addr)) {
			return fail("unknown address or symbol " + name);
		}
		board.flags[addr] |= Board::kExec;
	}

	if (!eeprom.empty()) {
		std::vector<uint8_t> data;
		if (read_file(eeprom, data)) {
			std::copy_n(data.begin(), std::min(data.size(), board.eeprom.data.size()), board.eeprom.data.begin());
		}
	}

	Pty pty[2];
	if (use_pty) {
		static const char *const names[] = { "/tmp/pocket80-usb", "/tmp/pocket80-exp" };
		for (int i = 0; i < 2; ++i) {
			if (!pty[i].open(names[i], error)) {
				return fail(error);
			}
			fprintf(stderr, "%s: %s\n", i ? "Expansion UART" : "USB UART", pty[i].path().c_str());
		}
	}

	board.set_power(true);

	std::stable_sort(keys.begin(), keys.end(), [](const KeyEvent &a, const KeyEvent &b) { return a.time < b.time; });
	std::vector<uint8_t> out;
	const uint64_t end = ms_to_ticks(time_ms), slice = Board::kClock / 1000;
	size_t next_key = 0;
	bool sent = uart_in.empty();
	auto wall = std::chrono::steady_clock::now();

	while (board.now() < end) {
		while (next_key < keys.size() && keys[next_key].time <= board.now()) {
			board.keyboard.set(keys[next_key].key, keys[next_key].pressed, board.now());
			++next_key;
		}
		if (!sent && board.now() >= ms_to_ticks(uart_in_at)) {
			board.uart[0].tx.insert(board.uart[0].tx.end(), uart_in.begin(), uart_in.end());
			sent = true;
		}

		board.run(std::min(slice, end - board.now()));

		out.insert(out.end(), board.uart[0].rx.begin(), board.uart[0].rx.end());
		for (int i = 0; i < 2; ++i) {
			std::vector<uint8_t> data(board.uart[i].rx.begin(), board.uart[i].rx.end());
			board.uart[i].rx.clear();
			if (use_pty) {
				pty[i].write(data.data(), data.size());
				pty[i].read(board.uart[i].tx);
			}
		}
		if (board.stop_reason() != Board::Stop::kNone) {
			break;
		}
		if (until_halt && !board.cpu.iff1 && (board.cpu.pins & Z80_HALT)) {
			break;
		}
		if (use_pty) {
			wall += std::chrono::milliseconds(1);
			std::this_thread::sleep_until(wall);
		}
	}

	std::string text(board.display.begin(), board.display.end());
	for (char &c : text) {
		if (c < 0x20 || c > 0x5f) {
			c = ' ';
		}
	}

	bool ok = true;
	if (uart_out == "-") {
		fwrite(out.data(), 1, out.size(), stdout);
		puts("");
	}
	else if (!uart_out.empty()) {
		ok = write_file(uart_out, out.data(), out.size()) && ok;
	}
	if (!dump.empty()) {
		std::vector<uint8_t> data = board.dump();
		ok = write_file(dump, data.data(), data.size()) && ok;
	}
	if (!eeprom.empty() && board.eeprom.modified) {
		ok = write_file(eeprom, board.eeprom.data.data(), board.eeprom.data.size()) && ok;
	}

	printf("|%s|\n", text.c_str());
	if (board.stop_reason() == Board::Stop::kBreakpoint) {
		printf("breakpoint at %04x %s\n", board.pc(), symbols.nearest(board.pc()).c_str());
	}
	if (regs) {
		const z80_t &c = board.cpu;
		printf("PC=%04x SP=%04x AF=%04x BC=%04x DE=%04x HL=%04x IX=%04x IY=%04x I=%02x R=%02x IM%d IFF%d\n",
			board.pc(), c.sp, c.af, c.bc, c.de, c.hl, c.ix, c.iy, c.i, c.r, c.im, c.iff1);
		printf("time %.3f ms\n", board.now() * 1000.0 / Board::kClock);
	}
	if (verbose) {
		for (const Board::Event &e : board.events) {
			fprintf(stderr, "%10.3f ms  %04x  %s", e.time * 1000.0 / Board::kClock, e.pc, e.text.c_str());
			fprintf(stderr, e.count > 1 ? " (x%u)\n" : "\n", e.count);
		}
	}
	if (!ok) {
		return fail("cannot write an output file");
	}
	if (check) {
		expect.resize(std::max<size_t>(expect.size(), Board::kDigits), ' ');
		if (expect != text) {
			fprintf(stderr, "expected |%s|\n", expect.c_str());
			return 2;
		}
	}
	return 0;
}
