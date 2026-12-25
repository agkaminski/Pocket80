/* Pocket80 simulator - AT28C256 parallel EEPROM
 *
 * WR is wired to the chip on the board, so the firmware can reprogram itself.
 * Page load, write cycle time, DATA polling, toggle bit and software data
 * protection (SDP) are simulated.
 */

#ifndef SIM_ROM_H_
#define SIM_ROM_H_

#include <array>
#include <cstdint>
#include <vector>

class Rom {
public:
	static constexpr size_t kSize = 0x8000;
	static constexpr size_t kPage = 64;

	enum class Result { kOk, kBusy, kProtected };

	Rom() { data.fill(0xff); }

	/* now - time in CLK ticks */
	uint8_t read(uint16_t addr, uint64_t now, bool *busy);
	/* Returns false if the write was ignored because of a write cycle in progress */
	bool write(uint16_t addr, uint8_t val, uint64_t now);
	/* Finish cycles that ended before now */
	void update(uint64_t now);
	/* Power loss: abort everything in progress */
	void abort();

	bool busy(uint64_t now) { update(now); return state_ != State::kIdle; }

	std::array<uint8_t, kSize> data;
	bool protect = true;
	bool modified = false;          /* changed by the program since load */
	uint32_t rejected = 0;          /* write cycles rejected by SDP */

	uint64_t load_ticks = 553;      /* tBLC, 150 us */
	uint64_t cycle_ticks = 36864;   /* tWC, 10 ms */

private:
	enum class State { kIdle, kLoad, kProgram };
	struct Write {
		uint16_t addr;
		uint8_t val;
	};

	void commit();

	State state_ = State::kIdle;
	uint64_t deadline_ = 0;
	std::vector<Write> writes_;
	uint8_t last_ = 0;
	uint8_t toggle_ = 0;
};

#endif
