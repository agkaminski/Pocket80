/* Pocket80 simulator - Z80 SIO (asynchronous modes) */

#include "sio.h"

static int parity_of(unsigned v)
{
	return __builtin_parity(v);
}

void Sio::reset()
{
	reset_channel(0);
	reset_channel(1);
	in_service_ = 0;
}

void Sio::reset_channel(int ch)
{
	/* DCD and CTS are tied low (active), SYNC is pulled up (inactive) */
	uint8_t vector = c_[ch].wr[2];
	bool prev = c_[ch].rx_prev;

	c_[ch] = Channel();
	c_[ch].wr[2] = vector;
	c_[ch].rx_prev = prev;

	if (ch == 0) {
		in_service_ = 0;
	}
}

Sio::Format Sio::format(int ch, uint8_t size) const
{
	static const uint8_t bits[] = { 5, 7, 6, 8 };
	static const uint8_t div[] = { 1, 16, 32, 64 };
	uint8_t wr4 = c_[ch].wr[4];

	return { bits[size & 3], (wr4 & 1) != 0, (wr4 & 2) != 0, ((wr4 >> 2) & 3) + 1, div[wr4 >> 6] };
}

Sio::Format Sio::rx_format(int ch) const
{
	return format(ch, c_[ch].wr[3] >> 6);
}

Sio::Format Sio::tx_format(int ch) const
{
	return format(ch, c_[ch].wr[5] >> 5);
}

bool Sio::special(const Channel &c) const
{
	if (c.count == 0) {
		return false;
	}

	uint8_t mask = kOverrun | kFramingError;
	if (((c.wr[1] >> 3) & 3) == 2) {
		mask |= kParityError;
	}

	return ((c.error[0] | c.latched_error) & mask) != 0;
}

bool Sio::irq_pending(int s) const
{
	const Channel &c = c_[s / 3];

	switch (s % 3) {
	case kRx: {
		int mode = (c.wr[1] >> 3) & 3;
		if (mode == 0 || c.count == 0) {
			return false;
		}
		return mode != 1 || c.first_irq || special(c);
	}
	case kTx:
		return c.tx_irq && (c.wr[1] & 0x02);
	default:
		return c.ext_irq && (c.wr[1] & 0x01);
	}
}

uint8_t Sio::irq_vector(int s) const
{
	uint8_t vector = c_[1].wr[2];

	if (!(c_[1].wr[1] & 0x04)) {
		return vector;
	}

	uint8_t code;
	switch (s % 3) {
	case kRx:
		code = special(c_[s / 3]) ? 3 : 2;
		break;
	case kTx:
		code = 0;
		break;
	default:
		code = 1;
		break;
	}
	if (s < 3) {
		code |= 4;
	}

	return (vector & 0xf1) | (code << 1);
}

uint8_t Sio::rr0(int ch) const
{
	const Channel &c = c_[ch];
	uint8_t val = c.ext_status;

	if (c.count) {
		val |= kRxAvailable;
	}
	if (!c.tx_full) {
		val |= kTxEmpty;
	}
	if (ch == 0) {
		for (int i = 0; i < 6; ++i) {
			if (irq_pending(i)) {
				val |= kIrqPending;
				break;
			}
		}
	}

	return val;
}

uint8_t Sio::rr1(int ch) const
{
	const Channel &c = c_[ch];
	uint8_t val = kResidue | c.latched_error;

	if (c.count) {
		val |= c.error[0];
	}
	if (!c.tx_full && !c.tx_busy) {
		val |= kAllSent;
	}

	return val;
}

uint8_t Sio::rr2() const
{
	for (int i = 0; i < 6; ++i) {
		if (irq_pending(i)) {
			return irq_vector(i);
		}
	}

	uint8_t vector = c_[1].wr[2];
	return (c_[1].wr[1] & 0x04) ? (vector & 0xf1) | 0x06 : vector;
}

uint8_t Sio::read_data(int ch)
{
	Channel &c = c_[ch];

	if (c.count) {
		c.last = c.fifo[0];
		c.latched_error |= c.error[0] & (kParityError | kOverrun);
		c.fifo[0] = c.fifo[1];
		c.fifo[1] = c.fifo[2];
		c.error[0] = c.error[1];
		c.error[1] = c.error[2];
		--c.count;
	}
	c.first_irq = false;

	return c.last;
}

void Sio::write_data(int ch, uint8_t val)
{
	c_[ch].tx_buffer = val;
	c_[ch].tx_full = true;
	c_[ch].tx_irq = false;
}

uint8_t Sio::read_control(int ch)
{
	uint8_t reg = c_[ch].pointer;
	c_[ch].pointer = 0;

	switch (reg) {
	case 0:
		return rr0(ch);
	case 1:
		return rr1(ch);
	case 2:
		return (ch == 1) ? rr2() : 0x00;
	default:
		return 0x00;
	}
}

void Sio::write_control(int ch, uint8_t val)
{
	Channel &c = c_[ch];
	uint8_t reg = c.pointer;

	if (reg != 0) {
		c.pointer = 0;
		c.wr[reg] = val;

		if (reg == 1 && ((val >> 3) & 3) == 1) {
			c.first_armed = true;
		}
		if (reg == 3 && !(val & 0x01)) {
			c.rx_busy = false;
		}
		return;
	}

	c.wr[0] = val;
	c.pointer = val & 7;

	switch ((val >> 3) & 7) {
	case 2: /* Reset external/status interrupts */
		c.ext_irq = false;
		c.ext_latched = false;
		c.ext_status = (c.ext_status & ~kBreak) | (c.in_break ? kBreak : 0);
		break;
	case 3:
		reset_channel(ch);
		break;
	case 4: /* Enable interrupt on next Rx character */
		c.first_armed = true;
		break;
	case 5: /* Reset Tx interrupt pending */
		c.tx_irq = false;
		break;
	case 6: /* Error reset */
		c.latched_error = 0;
		c.error[0] = 0;
		break;
	case 7: /* Return from interrupt */
		if (ch == 0) {
			irq_reti();
		}
		break;
	default:
		break;
	}

	if ((val >> 6) == 3) {
		c.ext_status &= ~kUnderrun;
	}
}

bool Sio::txd(int ch) const
{
	const Channel &c = c_[ch];

	if (c.wr[5] & 0x10) {
		return false; /* Send break */
	}
	return !c.tx_busy || (c.tx_shift & 1);
}

void Sio::clock(int ch, bool rxd)
{
	if (async(ch)) {
		tx_clock(ch);
		rx_clock(ch, rxd);
	}
}

void Sio::tx_clock(int ch)
{
	Channel &c = c_[ch];

	if (c.tx_busy && --c.tx_clocks == 0) {
		Format f = tx_format(ch);
		c.tx_shift >>= 1;
		if (--c.tx_bits == 0) {
			c.tx_busy = false;
		}
		else {
			c.tx_clocks = f.clock_div;
			if (c.tx_bits == 1) {
				/* Stop: 1, 1.5 or 2 bits */
				int clocks = f.clock_div * f.stop_halves / 2;
				c.tx_clocks = clocks ? clocks : 1;
			}
		}
	}

	if (!c.tx_busy && c.tx_full && (c.wr[5] & 0x08)) {
		Format f = tx_format(ch);
		int bits = f.bits;
		uint8_t data = c.tx_buffer;

		if (bits == 5) {
			/* "5 or less" mode, the character size is coded in the data */
			if ((data & 0xf0) == 0xf0) {
				bits = 1;
			}
			else if ((data & 0xf0) == 0xe0) {
				bits = 2;
			}
			else if ((data & 0xe0) == 0xc0) {
				bits = 3;
			}
			else if ((data & 0xc0) == 0x80) {
				bits = 4;
			}
		}
		data &= (1u << bits) - 1;

		/* Start bit (0) first, then data LSB first, parity and stop */
		uint16_t frame = data << 1;
		int len = bits + 1;
		if (f.parity) {
			frame |= (parity_of(data) ^ (f.even ? 0 : 1)) << len++;
		}
		frame |= 1u << len++;

		c.tx_shift = frame;
		c.tx_bits = len;
		c.tx_clocks = f.clock_div;
		c.tx_busy = true;
		c.tx_full = false;
		if (c.wr[1] & 0x02) {
			c.tx_irq = true;
		}
	}
}

void Sio::rx_clock(int ch, bool rxd)
{
	Channel &c = c_[ch];
	bool falling = c.rx_prev && !rxd;
	c.rx_prev = rxd;

	if (c.in_break && rxd) {
		c.in_break = false;
		ext_change(ch, c.ext_status & ~kBreak);
	}

	if (!(c.wr[3] & 0x01)) {
		return;
	}

	Format f = rx_format(ch);

	if (!c.rx_busy) {
		if (falling) {
			c.rx_busy = true;
			c.rx_pos = (f.clock_div == 1) ? 1 : 0;
			c.rx_shift = 0;
			c.rx_clocks = 0;
			c.rx_target = (f.clock_div == 1) ? 1 : f.clock_div / 2;
		}
		return;
	}

	if (++c.rx_clocks < c.rx_target) {
		return;
	}
	c.rx_clocks = 0;
	c.rx_target = f.clock_div;

	if (c.rx_pos == 0) {
		/* Middle of the start bit: reject glitches */
		if (rxd) {
			c.rx_busy = false;
		}
		++c.rx_pos;
		return;
	}

	int len = f.bits + (f.parity ? 1 : 0);
	if (c.rx_pos <= len) {
		c.rx_shift |= (rxd ? 1u : 0u) << (c.rx_pos - 1);
		++c.rx_pos;
		return;
	}

	c.rx_busy = false;
	rx_done(ch, rxd);
}

void Sio::rx_done(int ch, bool stop)
{
	Channel &c = c_[ch];
	Format f = rx_format(ch);
	uint8_t error = 0;

	if (f.parity && (parity_of(c.rx_shift) != (f.even ? 0 : 1))) {
		error |= kParityError;
	}
	if (!stop) {
		error |= kFramingError;
		++framing_errors;
	}

	/* Short characters come with the parity bit, unused bits are ones */
	int len = f.bits + (f.parity ? 1 : 0);
	uint8_t data = c.rx_shift;
	if (len < 8) {
		data |= 0xff << len;
	}

	if (c.count == 3) {
		error |= kOverrun;
		++overruns;
		--c.count;
	}
	c.fifo[c.count] = data;
	c.error[c.count] = error;
	++c.count;

	if (c.first_armed) {
		c.first_armed = false;
		c.first_irq = true;
	}

	if (!stop && c.rx_shift == 0) {
		c.in_break = true;
		ext_change(ch, c.ext_status | kBreak);
	}
}

void Sio::ext_change(int ch, uint8_t status)
{
	Channel &c = c_[ch];

	if (c.ext_latched || c.ext_status == status) {
		return;
	}
	c.ext_status = status;
	c.ext_latched = true;
	c.ext_irq = true;
}
