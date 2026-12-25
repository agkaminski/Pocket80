/* Pocket80 simulator - the whole computer, hardware revision C
 *
 * Everything runs from one 3.6864 MHz clock and is deterministic. The class
 * has no dependency on the user interface.
 */

#ifndef SIM_BOARD_H_
#define SIM_BOARD_H_

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "z80.h"

#include "ctc.h"
#include "i2c_eeprom.h"
#include "keyboard.h"
#include "pio.h"
#include "rom.h"
#include "sio.h"
#include "uart_peer.h"

class Board {
public:
	static constexpr uint32_t kClock = 3686400;
	static constexpr uint64_t kResetTicks = 892109; /* NE555: 1.1 * 1M * 220n = 242 ms */
	static constexpr int kDigits = 12;

	enum class RamInit { kZero, kFill, kRandom };
	enum class Ext { kFloating, kLow, kHigh }; /* expansion connector inputs */
	enum class Stop { kNone, kBreakpoint, kWatchpoint, kIoBreakpoint, kStep };
	enum Flag : uint8_t { kExec = 1, kRead = 2, kWrite = 4 };

	struct Event {
		uint64_t time;
		uint16_t pc;
		std::string text;
		uint32_t count;
	};

	Board();

	/* Power switch. Turning on loses the RAM contents and resets the board */
	void set_power(bool on);
	bool power() const { return power_; }
	/* RESET button, the pulse is stretched by the NE555 */
	void set_reset_button(bool pressed);
	bool in_reset() const { return reset_button_ || reset_left_ > 0; }

	/* Run for the given number of CLK ticks or until a stop condition.
	 * Returns the number of ticks done, check stop_reason() afterwards */
	uint64_t run(uint64_t ticks);
	Stop stop_reason() const { return stop_; }
	uint16_t stop_address() const { return stop_addr_; }

	/* Single stepping, all of them need run() to make progress */
	void step_into();
	void step_over();
	void step_out();
	void run_to(uint16_t addr);
	void cancel_step() { step_ = Step::kNone; }
	bool stepping() const { return step_ != Step::kNone; }

	uint64_t now() const { return now_; }

	/* Memory access without side effects */
	uint8_t peek(uint16_t addr) { return addr < 0x8000 ? rom_peek(addr) : ram[addr - 0x8000]; }
	void poke(uint16_t addr, uint8_t val);
	std::vector<uint8_t> dump();

	/* Address of the instruction that is about to be executed */
	uint16_t pc() const { return pc_; }
	void set_pc(uint16_t pc);

	void set_ext(int port, int bit, Ext state);
	Ext ext(int port, int bit) const { return ext_[port][bit]; }
	void set_strobe(bool level);

	/* PIO lines after all drivers are resolved */
	uint8_t lines(int port) const { return pio.port(port).pins; }

	/* Speaker frequency, 0 if silent */
	double tone() const;
	double baud() const;

	/* Average brightness since the last call, 0..1 */
	struct Leds {
		float heartbeat, halt;
	};
	Leds take_leds();

	bool led_battery_high() const { return power_ && battery / 2 >= 4.962 * 120 / 300; }
	bool led_battery_medium() const { return power_ && battery / 2 >= 4.962 * 100 / 300; }
	bool led_charge() const { return usb && battery < 4.2f; }

	void log(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

	/* Configuration */
	RamInit ram_init = RamInit::kRandom;
	uint8_t ram_fill = 0xff;
	uint32_t seed = 1;
	bool skip_reset_delay = false;
	bool loopback_b = false; /* TX and RX shorted on the expansion connector */
	float battery = 3.9f;
	bool usb = true;

	/* Audio: samples are produced every audio_step ticks, 0 - disabled */
	double audio_step = 0;
	std::vector<float> audio;

	/* Breakpoints, a mask of Flag for each address */
	std::array<uint8_t, 0x10000> flags {};
	std::array<uint8_t, 0x100> io_flags {};

	/* Last executed instructions, newest at history[history_pos - 1] */
	std::array<uint16_t, 256> history {};
	uint8_t history_pos = 0;

	std::deque<Event> events;

	z80_t cpu;
	Rom rom;
	std::array<uint8_t, 0x8000> ram {};
	std::array<uint8_t, kDigits> display {}; /* left to right */
	Ctc ctc;
	Sio sio;
	Pio pio;
	Keyboard keyboard;
	I2cEeprom eeprom;
	UartPeer uart[2]; /* 0 - USB (channel A), 1 - expansion (channel B) */

private:
	enum class Step { kNone, kInto, kOver, kOut, kTo };

	uint8_t rom_peek(uint16_t addr) { rom.update(now_); return rom.data[addr]; }

	void tick();
	void reset_chips();
	void instruction_boundary();
	void memory_cycle();
	void io_cycle();
	void intack();
	void reti();
	void update_lines();
	void sample_audio();
	UartPeer::Line line(int ch, bool to_board) const;
	void halt_at(Stop reason, uint16_t addr) { stop_ = reason; stop_addr_ = addr; }

	uint64_t pins_ = 0;
	uint64_t now_ = 0;
	bool power_ = false;
	bool reset_button_ = false;
	uint64_t reset_left_ = 0;
	uint16_t pc_ = 0;
	uint8_t opcode_[2] = {};

	Stop stop_ = Stop::kNone;
	uint16_t stop_addr_ = 0;
	Step step_ = Step::kNone;
	uint16_t step_addr_ = 0;
	uint16_t step_sp_ = 0;

	Ext ext_[2][8] = {};

	bool speaker_ = false;
	double audio_pos_ = 0;
	uint32_t audio_high_ = 0, audio_count_ = 0;
	float audio_x_ = 0, audio_y_ = 0;

	bool heartbeat_ = false;
	uint32_t led_ticks_ = 0, led_heartbeat_ = 0, led_halt_ = 0;
};

#endif
