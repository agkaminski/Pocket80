/* Pocket80 simulator - Z80 CTC */

#include "ctc.h"

void Ctc::reset()
{
	for (Channel &c : ch_) {
		c = Channel();
	}
	in_service_ = 0;
}

uint8_t Ctc::read(int channel) const
{
	const Channel &c = ch_[channel & 3];
	uint32_t prescale = c.prescale();
	/* 256 reads back as 0 */
	return static_cast<uint8_t>((c.left + prescale - 1) / prescale);
}

void Ctc::write(int channel, uint8_t val)
{
	channel &= 3;
	Channel &c = ch_[channel];

	if (c.const_follows) {
		c.const_follows = false;
		c.const_loaded = true;
		c.constant = val ? val : 256;
		c.control &= ~kReset;

		/* A running channel picks the new constant up at the next zero count */
		if (!c.running) {
			c.left = c.constant * c.prescale();
			if (!(c.control & kCounter) && (c.control & kTrigger)) {
				c.wait_trigger = true;
			}
			else {
				c.running = true;
			}
		}
		return;
	}

	if (!(val & kControl)) {
		/* The vector register is available through channel 0 only */
		if (channel == 0) {
			vector_ = val & 0xf8;
		}
		return;
	}

	uint32_t old_prescale = c.prescale();
	bool edge_changed = ((c.control ^ val) & kRisingEdge) != 0;

	c.control = val;
	c.const_follows = (val & kConstFollows) != 0;

	if (!(val & kIrqEnable)) {
		c.irq = false;
	}

	if (val & kReset) {
		c.running = false;
		c.wait_trigger = false;
		return;
	}

	if (c.running && c.prescale() != old_prescale) {
		c.left = ((c.left + old_prescale - 1) / old_prescale) * c.prescale();
	}

	/* Changing the active slope is seen by the channel as an active edge */
	if (edge_changed) {
		(void)trigger(channel);
	}
}

bool Ctc::trigger(int channel)
{
	Channel &c = ch_[channel & 3];

	if (c.wait_trigger) {
		c.wait_trigger = false;
		c.running = true;
		return false;
	}

	if (c.running && (c.control & kCounter) && --c.left == 0) {
		zero_count(c);
		return true;
	}

	return false;
}

uint32_t Ctc::period(int channel) const
{
	const Channel &c = ch_[channel & 3];
	return (c.running && !(c.control & kCounter)) ? c.constant * c.prescale() : 0;
}
