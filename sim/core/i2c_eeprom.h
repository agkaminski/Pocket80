/* Pocket80 simulator - 24C512 I2C EEPROM */

#ifndef SIM_I2C_EEPROM_H_
#define SIM_I2C_EEPROM_H_

#include <array>
#include <cstdint>
#include <vector>

class I2cEeprom {
public:
	static constexpr size_t kSize = 0x10000;
	static constexpr size_t kPage = 128;

	I2cEeprom() { data.fill(0xff); }

	/* Line levels as seen on the bus */
	void set_lines(bool scl, bool sda, uint64_t now);
	/* False if the chip pulls SDA low */
	bool sda() const { return sda_out_; }

	bool busy(uint64_t now) const { return now < busy_until_; }
	void power_loss();

	std::array<uint8_t, kSize> data;
	bool modified = false;
	uint32_t reads = 0, writes = 0; /* bytes, for the UI */
	uint16_t address() const { return addr_; }

	uint64_t cycle_ticks = 18432; /* tWR, 5 ms */

private:
	enum class State { kIdle, kDevice, kAddrHigh, kAddrLow, kWrite, kRead };

	void byte_received(uint64_t now);
	void commit(uint64_t now);

	State state_ = State::kIdle;
	bool scl_ = true, sda_in_ = true, sda_out_ = true;
	int bit_ = 0;
	uint8_t shift_ = 0;
	bool ack_phase_ = false;
	bool nack_ = false;
	uint16_t addr_ = 0;
	uint16_t page_ = 0;
	std::array<uint8_t, kPage> latch_ {};
	std::array<bool, kPage> loaded_ {};
	bool dirty_ = false;
	uint64_t busy_until_ = 0;
};

#endif
