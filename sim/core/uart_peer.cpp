/* Pocket80 simulator - device on the other end of the serial line */

#include "uart_peer.h"

#include "board.h"

void UartPeer::reset()
{
	receiving_ = wait_idle_ = sending_ = false;
	tx.clear();
}

UartPeer::Line UartPeer::resolve(const Line &line) const
{
	if (automatic) {
		return line;
	}
	return { Board::kClock / baud, 8, false, false, 2, true };
}

void UartPeer::receive(uint64_t now, bool level, const Line &line)
{
	if (!receiving_) {
		/* Start bit */
		rx_line_ = resolve(line);
		if (rx_line_.bit_ticks <= 0) {
			return;
		}
		receiving_ = true;
		wait_idle_ = false;
		rx_pos_ = 0;
		rx_shift_ = 0;
		rx_next_ = now + rx_line_.bit_ticks / 2;
		return;
	}

	if (wait_idle_) {
		if (level) {
			receiving_ = false;
		}
		return;
	}

	if (now < rx_next_) {
		return;
	}
	rx_next_ += rx_line_.bit_ticks;

	int len = rx_line_.bits + (rx_line_.parity ? 1 : 0);
	if (rx_pos_ == 0) {
		if (level) {
			receiving_ = false;
			return;
		}
	}
	else if (rx_pos_ <= len) {
		rx_shift_ |= (level ? 1u : 0u) << (rx_pos_ - 1);
	}
	else {
		rx.push_back(rx_shift_ & ((1u << rx_line_.bits) - 1));
		if (level) {
			receiving_ = false;
		}
		else {
			++framing_errors;
			wait_idle_ = true;
		}
		return;
	}
	++rx_pos_;
}

bool UartPeer::send(uint64_t now, const Line &line)
{
	if (sending_ && now >= tx_next_) {
		tx_shift_ >>= 1;
		if (--tx_bits_ == 0) {
			sending_ = false;
		}
		else {
			tx_next_ += (tx_bits_ == 1) ? tx_stop_ : tx_bit_;
		}
	}

	if (!sending_ && !tx.empty()) {
		Line l = resolve(line);
		if (l.bit_ticks <= 0 || !l.ready) {
			return true;
		}

		uint8_t data = tx.front() & ((1u << l.bits) - 1);
		tx.pop_front();

		int len = l.bits + 1;
		tx_shift_ = data << 1;
		if (l.parity) {
			tx_shift_ |= (__builtin_parity(data) ^ (l.even ? 0 : 1)) << len++;
		}
		tx_shift_ |= 1u << len++;
		tx_bits_ = len;
		tx_bit_ = l.bit_ticks;
		tx_stop_ = l.bit_ticks * l.stop_halves / 2;
		tx_next_ = now + tx_bit_;
		sending_ = true;
	}

	return !sending_ || (tx_shift_ & 1);
}
