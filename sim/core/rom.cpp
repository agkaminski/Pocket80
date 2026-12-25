/* Pocket80 simulator - AT28C256 parallel EEPROM */

#include "rom.h"

void Rom::update(uint64_t now)
{
	if (state_ == State::kLoad && now >= deadline_) {
		state_ = State::kProgram;
		deadline_ += cycle_ticks;
	}
	if (state_ == State::kProgram && now >= deadline_) {
		commit();
		state_ = State::kIdle;
	}
}

void Rom::abort()
{
	state_ = State::kIdle;
	writes_.clear();
}

uint8_t Rom::read(uint16_t addr, uint64_t now, bool *busy)
{
	update(now);
	*busy = state_ != State::kIdle;

	if (*busy) {
		/* DATA polling on D7, toggle bit on D6 */
		toggle_ ^= 0x40;
		return ((last_ ^ 0x80) & 0x80) | toggle_ | (last_ & 0x3f);
	}
	return data[addr & (kSize - 1)];
}

bool Rom::write(uint16_t addr, uint8_t val, uint64_t now)
{
	update(now);

	if (state_ == State::kProgram) {
		return false;
	}
	if (state_ == State::kIdle) {
		state_ = State::kLoad;
		writes_.clear();
	}

	/* The longest legal load is a protection command and a full page */
	if (writes_.size() < 4096) {
		writes_.push_back({ static_cast<uint16_t>(addr & (kSize - 1)), val });
	}
	last_ = val;
	deadline_ = now + load_ticks;

	return true;
}

void Rom::commit()
{
	static const Write enable[] = { { 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0xa0 } };
	static const Write disable[] = { { 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0x80 },
		{ 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0x20 } };

	auto starts_with = [this](const Write *cmd, size_t len) {
		if (writes_.size() < len) {
			return false;
		}
		for (size_t i = 0; i < len; ++i) {
			if (writes_[i].addr != cmd[i].addr || writes_[i].val != cmd[i].val) {
				return false;
			}
		}
		return true;
	};

	size_t skip = 0;
	if (starts_with(disable, 6)) {
		protect = false;
		skip = 6;
	}
	else if (starts_with(enable, 3)) {
		protect = true;
		skip = 3;
	}
	else if (protect) {
		++rejected;
		writes_.clear();
		return;
	}

	if (writes_.size() > skip) {
		/* All bytes land in the page selected by the last address */
		uint16_t page = writes_.back().addr & ~(kPage - 1);
		for (size_t i = skip; i < writes_.size(); ++i) {
			data[page | (writes_[i].addr & (kPage - 1))] = writes_[i].val;
		}
		modified = true;
	}
	writes_.clear();
}
