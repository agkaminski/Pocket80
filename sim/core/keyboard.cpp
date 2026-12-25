/* Pocket80 simulator - 4x6 keyboard matrix */

#include "keyboard.h"

#include <strings.h>

static const char *const key_names[Keyboard::kKeys] = {
	"F1", "F2", "F3", "F4",
	"C", "D", "E", "F",
	"8", "9", "A", "B",
	"4", "5", "6", "7",
	"0", "1", "2", "3",
	"INC", "DEC", "SEL", "GO!",
};

const char *Keyboard::name(int key)
{
	return key_names[key];
}

int Keyboard::find(const char *name)
{
	for (int i = 0; i < kKeys; ++i) {
		if (strcasecmp(name, key_names[i]) == 0) {
			return i;
		}
	}
	return strcasecmp(name, "GO") == 0 ? kKeys - 1 : -1;
}

void Keyboard::set(int key, bool pressed, uint64_t now)
{
	if (this->pressed(key) != pressed) {
		pressed_ ^= 1u << key;
		changed_[key] = now;
	}
}

void Keyboard::release_all(uint64_t now)
{
	for (int i = 0; i < kKeys; ++i) {
		set(i, false, now);
	}
}

bool Keyboard::contact(int key, uint64_t now) const
{
	uint64_t age = now - changed_[key];

	if (bounce_ticks && changed_[key] && age < bounce_ticks) {
		/* Contact chatters in ~70 us slices */
		uint64_t x = (changed_[key] + (age >> 8)) * 0x9e3779b97f4a7c15ull;
		return (x >> 60) & 1;
	}
	return pressed(key);
}

uint8_t Keyboard::read(uint16_t addr, uint64_t now) const
{
	uint8_t cols_low = ~addr & 0x0f;
	uint8_t rows_low = 0;

	if (pressed_ == 0 && bounce_ticks == 0) {
		return 0xff;
	}

	/* Diodes are only at the column drivers, so three keys in a rectangle
	 * produce a ghost, as in the real matrix */
	for (bool changed = true; changed;) {
		changed = false;
		for (int i = 0; i < kKeys; ++i) {
			if (!contact(i, now)) {
				continue;
			}
			uint8_t row = 1u << (i / kCols), col = 1u << (i % kCols);
			bool low = (cols_low & col) || (rows_low & row);
			if (low && (!(cols_low & col) || !(rows_low & row))) {
				cols_low |= col;
				rows_low |= row;
				changed = true;
			}
		}
	}

	/* D6 and D7 are not connected */
	return ~rows_low;
}
