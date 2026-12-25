/* Pocket80 simulator - Z80 SIO (asynchronous modes)
 *
 * The serial lines are simulated bit by bit, clocked by the CTC, so a wrong
 * baud rate or frame format gives the same errors as the real chip.
 */

#ifndef SIM_SIO_H_
#define SIM_SIO_H_

#include "irq.h"

class Sio : public IrqDevice {
public:
	enum Rr0 : uint8_t {
		kRxAvailable = 0x01,
		kIrqPending = 0x02,
		kTxEmpty = 0x04,
		kDcd = 0x08,
		kSync = 0x10,
		kCts = 0x20,
		kUnderrun = 0x40,
		kBreak = 0x80,
	};

	enum Rr1 : uint8_t {
		kAllSent = 0x01,
		kResidue = 0x06,
		kParityError = 0x10,
		kOverrun = 0x20,
		kFramingError = 0x40,
	};

	struct Channel {
		uint8_t wr[8] = {};
		uint8_t pointer = 0;

		/* Receiver */
		uint8_t fifo[3] = {};
		uint8_t error[3] = {};
		uint8_t count = 0;
		uint8_t last = 0;
		uint8_t latched_error = 0;
		bool first_armed = false;
		bool first_irq = false;
		bool rx_busy = false;
		bool rx_prev = true;
		bool in_break = false;
		uint8_t rx_clocks = 0, rx_target = 0, rx_pos = 0;
		uint16_t rx_shift = 0;

		/* Transmitter */
		uint8_t tx_buffer = 0;
		bool tx_full = false;
		bool tx_busy = false;
		bool tx_irq = false;
		uint16_t tx_shift = 0;
		uint8_t tx_bits = 0;
		uint8_t tx_clocks = 0;

		/* External/status */
		bool ext_irq = false;
		bool ext_latched = false;
		uint8_t ext_status = kDcd | kCts | kUnderrun;
	};

	struct Format {
		int bits;
		bool parity, even;
		int stop_halves; /* stop bits * 2 */
		int clock_div;
	};

	void reset();

	uint8_t read_data(int ch);
	void write_data(int ch, uint8_t val);
	uint8_t read_control(int ch);
	void write_control(int ch, uint8_t val);

	/* One RxC/TxC period */
	void clock(int ch, bool rxd);
	bool txd(int ch) const;

	Format rx_format(int ch) const;
	Format tx_format(int ch) const;
	bool rx_enabled(int ch) const { return (c_[ch].wr[3] & 0x01) != 0; }
	bool async(int ch) const { return (c_[ch].wr[4] & 0x0c) != 0; }

	const Channel &channel(int i) const { return c_[i]; }
	uint8_t rr0(int ch) const;
	uint8_t rr1(int ch) const;
	uint8_t rr2() const;

	uint32_t overruns = 0;
	uint32_t framing_errors = 0;

protected:
	enum Source { kRx = 0, kTx = 1, kExt = 2 };

	int irq_count() const override { return 6; }
	bool irq_pending(int s) const override;
	uint8_t irq_vector(int s) const override;

private:
	bool special(const Channel &c) const;
	void reset_channel(int ch);
	void rx_clock(int ch, bool rxd);
	void rx_done(int ch, bool stop);
	void tx_clock(int ch);
	void ext_change(int ch, uint8_t status);
	Format format(int ch, uint8_t size) const;

	Channel c_[2];
};

#endif
