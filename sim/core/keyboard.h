/* Pocket80 simulator - 4x6 keyboard matrix
 *
 * Columns are selected by low A0..A3 (through diodes), rows are read on
 * D0..D5. Rows and columns follow the physical layout.
 */

#ifndef SIM_KEYBOARD_H_
#define SIM_KEYBOARD_H_

#include <cstdint>

class Keyboard {
public:
	static constexpr int kRows = 6;
	static constexpr int kCols = 4;
	static constexpr int kKeys = kRows * kCols;

	static const char *name(int key);
	/* Case insensitive, -1 if not found */
	static int find(const char *name);

	void set(int key, bool pressed, uint64_t now);
	bool pressed(int key) const { return pressed_ & (1u << key); }
	void release_all(uint64_t now);

	uint8_t read(uint16_t addr, uint64_t now) const;

	uint64_t bounce_ticks = 0;

private:
	bool contact(int key, uint64_t now) const;

	uint32_t pressed_ = 0;
	uint64_t changed_[kKeys] = {};
};

#endif
