/* Pocket80 simulator - device on the other end of the serial line
 *
 * Plays the role of the CH340 or anything connected to the expansion port.
 */

#ifndef SIM_UART_PEER_H_
#define SIM_UART_PEER_H_

#include <cstdint>
#include <deque>

class UartPeer {
public:
	struct Line {
		double bit_ticks; /* CLK ticks per bit, 0 - not known */
		int bits;
		bool parity, even;
		int stop_halves;
		bool ready;       /* receiver on the board is enabled */
	};

	/* Follow the settings of the SIO, or use fixed 8N1 with the given baud rate */
	bool automatic = true;
	double baud = 14400;

	std::deque<uint8_t> tx; /* to the board */
	std::deque<uint8_t> rx; /* from the board */
	uint32_t framing_errors = 0;

	/* Cheap check if tick() has anything to do */
	bool active(bool level) const { return receiving_ || !level || sending_ || !tx.empty(); }

	/* level - TxD of the board. Returns level of the RxD of the board */
	bool tick(uint64_t now, bool level, const Line &to_board, const Line &from_board)
	{
		if (receiving_ || !level) {
			receive(now, level, from_board);
		}
		if (sending_ || !tx.empty()) {
			return send(now, to_board);
		}
		return true;
	}

	void reset();

private:
	Line resolve(const Line &line) const;
	void receive(uint64_t now, bool level, const Line &line);
	bool send(uint64_t now, const Line &line);

	bool receiving_ = false, wait_idle_ = false;
	Line rx_line_ {};
	double rx_next_ = 0;
	int rx_pos_ = 0;
	uint16_t rx_shift_ = 0;

	bool sending_ = false;
	double tx_next_ = 0;
	int tx_bits_ = 0;
	double tx_bit_ = 0, tx_stop_ = 0;
	uint16_t tx_shift_ = 0;
};

#endif
