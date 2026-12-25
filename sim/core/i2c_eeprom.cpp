/* Pocket80 simulator - 24C512 I2C EEPROM */

#include "i2c_eeprom.h"

void I2cEeprom::power_loss()
{
	state_ = State::kIdle;
	sda_out_ = true;
	scl_ = sda_in_ = true;
	dirty_ = false;
	loaded_.fill(false);
	addr_ = 0;
	busy_until_ = 0;
}

void I2cEeprom::commit(uint64_t now)
{
	if (!dirty_) {
		return;
	}
	for (size_t i = 0; i < kPage; ++i) {
		if (loaded_[i]) {
			data[page_ | i] = latch_[i];
			++writes;
		}
	}
	loaded_.fill(false);
	dirty_ = false;
	modified = true;
	busy_until_ = now + cycle_ticks;
}

void I2cEeprom::byte_received(uint64_t now)
{
	nack_ = false;

	switch (state_) {
	case State::kDevice:
		/* A2..A0 are grounded */
		if ((shift_ & 0xfe) != 0xa0 || busy(now)) {
			nack_ = true;
			state_ = State::kIdle;
		}
		else {
			state_ = (shift_ & 1) ? State::kRead : State::kAddrHigh;
		}
		break;

	case State::kAddrHigh:
		addr_ = (addr_ & 0x00ff) | (shift_ << 8);
		state_ = State::kAddrLow;
		break;

	case State::kAddrLow:
		addr_ = (addr_ & 0xff00) | shift_;
		page_ = addr_ & ~(kPage - 1);
		loaded_.fill(false);
		state_ = State::kWrite;
		break;

	case State::kWrite:
		latch_[addr_ & (kPage - 1)] = shift_;
		loaded_[addr_ & (kPage - 1)] = true;
		dirty_ = true;
		addr_ = page_ | ((addr_ + 1) & (kPage - 1));
		break;

	default:
		break;
	}
}

void I2cEeprom::set_lines(bool scl, bool sda, uint64_t now)
{
	bool old_scl = scl_, old_sda = sda_in_;
	scl_ = scl;
	sda_in_ = sda;

	if (old_scl && scl && old_sda != sda) {
		if (!sda) {
			/* START, an unfinished write is dropped */
			dirty_ = false;
			loaded_.fill(false);
			state_ = State::kDevice;
			bit_ = 0;
			shift_ = 0;
			ack_phase_ = false;
			sda_out_ = true;
		}
		else {
			/* STOP. Write is valid only on a byte boundary */
			if (state_ == State::kWrite && bit_ <= 1 && !ack_phase_) {
				commit(now);
			}
			state_ = State::kIdle;
			sda_out_ = true;
		}
		return;
	}

	if (old_scl == scl) {
		return;
	}

	if (scl) {
		/* Rising edge: sample */
		if (state_ == State::kIdle) {
			return;
		}
		if (ack_phase_) {
			if (state_ == State::kRead && bit_ == 9 && sda) {
				/* Master is done */
				state_ = State::kIdle;
			}
			return;
		}
		if (state_ != State::kRead) {
			shift_ = (shift_ << 1) | (sda ? 1 : 0);
		}
		++bit_;
		return;
	}

	/* Falling edge: drive */
	if (ack_phase_) {
		ack_phase_ = false;
		sda_out_ = true;
		bit_ = 0;
		if (state_ == State::kRead) {
			shift_ = data[addr_++];
			++reads;
			sda_out_ = (shift_ & 0x80) != 0;
		}
		return;
	}

	if (state_ == State::kIdle) {
		sda_out_ = true;
		return;
	}

	if (state_ == State::kRead) {
		if (bit_ == 8) {
			/* Release the line for the master to acknowledge */
			sda_out_ = true;
			ack_phase_ = true;
			bit_ = 9;
		}
		else {
			sda_out_ = ((shift_ << bit_) & 0x80) != 0;
		}
	}
	else if (bit_ == 8) {
		byte_received(now);
		if (!nack_) {
			sda_out_ = false;
			ack_phase_ = true;
			bit_ = 0;
		}
	}
}
