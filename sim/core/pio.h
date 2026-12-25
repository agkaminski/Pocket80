/* Pocket80 simulator - Z80 PIO */

#ifndef SIM_PIO_H_
#define SIM_PIO_H_

#include "irq.h"

class Pio : public IrqDevice {
public:
	enum Mode { kOutput = 0, kInput = 1, kBidirectional = 2, kBitControl = 3 };

	struct Port {
		uint8_t mode = kInput;
		uint8_t output = 0;
		uint8_t input = 0;       /* latched by the strobe */
		uint8_t pins = 0xff;     /* levels on the port lines */
		uint8_t inputs = 0xff;   /* mode 3: 1 - line is an input */
		uint8_t mask = 0xff;     /* mode 3: 0 - line is monitored */
		uint8_t irq_control = 0; /* D7 enable, D6 AND, D5 active high */
		uint8_t vector = 0;
		bool inputs_follow = false;
		bool mask_follows = false;
		bool condition = false;
		bool ready = false;
		bool strobe = true; /* level, active low */
		bool irq = false;
	};

	void reset();

	uint8_t read_data(int port);
	void write_data(int port, uint8_t val);
	uint8_t read_control() const { return 0xff; } /* write only */
	void write_control(int port, uint8_t val);

	/* Lines actively driven by the chip and their levels */
	uint8_t driven(int port) const;
	uint8_t output(int port) const { return p_[port].output; }

	void set_pins(int port, uint8_t levels);
	void set_strobe(int port, bool level);
	bool ready(int port) const { return p_[port].ready; }

	const Port &port(int i) const { return p_[i]; }

protected:
	int irq_count() const override { return 2; }
	bool irq_pending(int s) const override { return p_[s].irq && (p_[s].irq_control & 0x80); }
	uint8_t irq_vector(int s) const override { return p_[s].vector; }
	void irq_accept(int s) override { p_[s].irq = false; }

private:
	bool match(const Port &p) const;
	void check(Port &p);

	Port p_[2];
};

#endif
