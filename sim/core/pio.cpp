/* Pocket80 simulator - Z80 PIO */

#include "pio.h"

void Pio::reset()
{
	for (Port &p : p_) {
		/* Vector is not affected by the reset */
		uint8_t vector = p.vector;
		uint8_t pins = p.pins;
		bool strobe = p.strobe;

		p = Port();
		p.vector = vector;
		p.pins = pins;
		p.strobe = strobe;
	}
	in_service_ = 0;
}

uint8_t Pio::read_data(int port)
{
	Port &p = p_[port];

	switch (p.mode) {
	case kOutput:
		return p.output;

	case kInput:
		if (!p.strobe) {
			p.input = p.pins;
		}
		p.ready = true;
		return p.input;

	case kBidirectional:
		/* Input half of the port A uses the port B handshake */
		p_[1].ready = true;
		return p.input;

	default:
		return (p.pins & p.inputs) | (p.output & ~p.inputs);
	}
}

void Pio::write_data(int port, uint8_t val)
{
	Port &p = p_[port];

	p.output = val;
	if (p.mode == kOutput || p.mode == kBidirectional) {
		p.ready = true;
	}
	else if (p.mode == kBitControl) {
		check(p);
	}
}

void Pio::write_control(int port, uint8_t val)
{
	Port &p = p_[port];

	if (p.inputs_follow) {
		p.inputs_follow = false;
		p.inputs = val;
		p.condition = match(p);
		return;
	}

	if (p.mask_follows) {
		p.mask_follows = false;
		p.mask = val;
		p.condition = false;
		check(p);
		return;
	}

	if (!(val & 0x01)) {
		p.vector = val;
		return;
	}

	switch (val & 0x0f) {
	case 0x0f:
		/* Only port A can be bidirectional */
		if ((val >> 6) == kBidirectional && port != 0) {
			break;
		}
		p.mode = val >> 6;
		p.ready = false;
		p.condition = false;
		p.inputs_follow = (p.mode == kBitControl);
		break;

	case 0x07:
		p.irq_control = val & 0xe0;
		if (val & 0x10) {
			p.irq = false;
			p.mask_follows = true;
		}
		else {
			check(p);
		}
		break;

	case 0x03:
		p.irq_control = (p.irq_control & 0x7f) | (val & 0x80);
		break;

	default:
		break;
	}
}

uint8_t Pio::driven(int port) const
{
	const Port &p = p_[port];

	switch (p.mode) {
	case kOutput:
		return 0xff;
	case kBidirectional:
		return p.strobe ? 0x00 : 0xff;
	case kBitControl:
		return p.inputs_follow ? 0x00 : static_cast<uint8_t>(~p.inputs);
	default:
		return 0x00;
	}
}

void Pio::set_pins(int port, uint8_t levels)
{
	Port &p = p_[port];

	if (p.pins != levels) {
		p.pins = levels;
		check(p);
	}
}

void Pio::set_strobe(int port, bool level)
{
	Port &p = p_[port];

	if (p.strobe == level) {
		return;
	}
	p.strobe = level;

	/* Port B strobe loads the port A when it is bidirectional */
	bool bidir_in = (port == 1 && p_[0].mode == kBidirectional);
	Port &data = bidir_in ? p_[0] : p;

	if (!bidir_in && p.mode == kBitControl) {
		return;
	}

	bool is_input = bidir_in || p.mode == kInput;
	if (is_input) {
		data.input = data.pins;
	}

	if (level) {
		p.ready = false;
		p.irq = true;
	}
}

bool Pio::match(const Port &p) const
{
	uint8_t monitored = ~p.mask;
	uint8_t level = (p.pins & p.inputs) | (p.output & ~p.inputs);

	if (!(p.irq_control & 0x20)) {
		level = ~level;
	}
	level &= monitored;

	return monitored && ((p.irq_control & 0x40) ? level == monitored : level != 0);
}

void Pio::check(Port &p)
{
	if (p.mode != kBitControl || p.inputs_follow || p.mask_follows) {
		return;
	}

	/* Only a transition to the active state requests an interrupt */
	bool now = match(p);
	if (now && !p.condition) {
		p.irq = true;
	}
	p.condition = now;
}
