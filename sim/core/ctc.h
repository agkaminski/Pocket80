/* Pocket80 simulator - Z80 CTC */

#ifndef SIM_CTC_H_
#define SIM_CTC_H_

#include "irq.h"

class Ctc : public IrqDevice {
public:
	enum : uint8_t {
		kControl = 0x01,
		kReset = 0x02,
		kConstFollows = 0x04,
		kTrigger = 0x08,
		kRisingEdge = 0x10,
		kPrescale256 = 0x20,
		kCounter = 0x40,
		kIrqEnable = 0x80,
	};

	struct Channel {
		uint8_t control = kReset;
		uint16_t constant = 256; /* 1..256 */
		bool const_follows = false;
		bool const_loaded = false;
		bool running = false;
		bool wait_trigger = false;
		bool irq = false;
		uint32_t left = 0; /* clocks (timer) or edges (counter) to zero count */

		uint32_t prescale() const { return (control & kCounter) ? 1 : (control & kPrescale256) ? 256 : 16; }
	};

	void reset();
	uint8_t read(int channel) const;
	void write(int channel, uint8_t val);

	/* One CLK period. Returns a mask of channels that reached zero (ZC/TO pulse) */
	uint8_t tick()
	{
		uint8_t zc = 0;
		for (int i = 0; i < 4; ++i) {
			Channel &c = ch_[i];
			if (c.running && !(c.control & kCounter) && --c.left == 0) {
				zero_count(c);
				zc |= 1u << i;
			}
		}
		return zc;
	}

	/* Active edge on CLK/TRG. Returns true on zero count */
	bool trigger(int channel);

	/* ZC/TO period in CLK ticks, 0 if the channel does not generate one */
	uint32_t period(int channel) const;

	const Channel &channel(int i) const { return ch_[i]; }
	uint8_t vector() const { return vector_; }

protected:
	int irq_count() const override { return 4; }
	bool irq_pending(int s) const override { return ch_[s].irq; }
	uint8_t irq_vector(int s) const override { return vector_ | (s << 1); }
	void irq_accept(int s) override { ch_[s].irq = false; }

private:
	void zero_count(Channel &c)
	{
		c.left = c.constant * c.prescale();
		if (c.control & kIrqEnable) {
			c.irq = true;
		}
	}

	Channel ch_[4];
	uint8_t vector_ = 0;
};

#endif
