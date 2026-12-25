/* Pocket80 simulator - the whole computer, hardware revision C */

#include "board.h"

#include <cstdarg>
#include <cstdio>
#include <random>

Board::Board()
{
	z80_init(&cpu);
	display.fill(' ');
}

void Board::log(const char *fmt, ...)
{
	char text[160];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);

	/* Collapse repeated events */
	size_t recent = events.size() > 8 ? events.size() - 8 : 0;
	for (size_t i = events.size(); i-- > recent;) {
		if (events[i].text == text) {
			++events[i].count;
			events[i].time = now_;
			events[i].pc = pc_;
			return;
		}
	}

	events.push_back({ now_, pc_, text, 1 });
	if (events.size() > 500) {
		events.pop_front();
	}
}

void Board::reset_chips()
{
	ctc.reset();
	sio.reset();
	pio.reset();
	update_lines();
}

void Board::set_power(bool on)
{
	if (power_ == on) {
		return;
	}
	power_ = on;
	step_ = Step::kNone;

	reset_chips();
	pins_ = z80_reset(&cpu);
	pc_ = 0;
	rom.abort();
	eeprom.power_loss();
	uart[0].reset();
	uart[1].reset();
	speaker_ = false;
	display.fill(' ');

	if (!on) {
		return;
	}

	std::mt19937 rng(seed);
	for (uint8_t &b : ram) {
		b = (ram_init == RamInit::kZero) ? 0 : (ram_init == RamInit::kFill) ? ram_fill : rng();
	}
	if (ram_init == RamInit::kRandom) {
		for (uint8_t &c : display) {
			c = 0x20 + rng() % 64;
		}
	}
	reset_left_ = skip_reset_delay ? 1 : kResetTicks;
}

void Board::set_reset_button(bool pressed)
{
	if (pressed && !reset_button_ && power_) {
		reset_left_ = skip_reset_delay ? 1 : kResetTicks;
		step_ = Step::kNone;
		reset_chips();
		pins_ = z80_reset(&cpu);
		pc_ = 0;
	}
	reset_button_ = pressed;
}

uint64_t Board::run(uint64_t ticks)
{
	uint64_t start = now_;
	uint64_t end = now_ + ticks;

	stop_ = Stop::kNone;
	while (now_ < end && stop_ == Stop::kNone) {
		tick();
	}
	if (stop_ != Stop::kNone) {
		step_ = Step::kNone;
	}

	return now_ - start;
}

void Board::tick()
{
	++now_;

	if (!power_) {
		if (audio_step > 0) {
			sample_audio();
		}
		return;
	}

	if (reset_left_ > 0 || reset_button_) {
		if (reset_left_ > 0) {
			--reset_left_;
		}
	}
	else {
		/* Daisy chain: CTC, SIO, PIO */
		bool irq = ctc.irq() || (!ctc.in_service() && (sio.irq() || (!sio.in_service() && pio.irq())));
		pins_ = irq ? (pins_ | Z80_INT) : (pins_ & ~Z80_INT);

		pins_ = z80_tick(&cpu, pins_);

		if (pins_ & Z80_MREQ) {
			memory_cycle();
		}
		else if (pins_ & Z80_IORQ) {
			if (pins_ & Z80_M1) {
				intack();
			}
			else {
				io_cycle();
			}
		}
		if (pins_ & Z80_RETI) {
			reti();
		}
		if (z80_opdone(&cpu)) {
			instruction_boundary();
		}
	}

	uint8_t zc = ctc.tick();
	for (int ch = 0; ch < 2; ++ch) {
		bool txd = sio.txd(ch);
		bool rxd = !uart[ch].active(txd) || uart[ch].tick(now_, txd, line(ch, true), line(ch, false));
		if (zc & 0x02) {
			sio.clock(ch, rxd && (ch == 0 || !loopback_b || txd));
		}
	}
	if (zc & 0x04) {
		speaker_ = !speaker_;
	}

	++led_ticks_;
	led_heartbeat_ += heartbeat_;
	led_halt_ += (pins_ & Z80_HALT) != 0;

	if (audio_step > 0) {
		sample_audio();
	}
}

void Board::memory_cycle()
{
	uint16_t addr = Z80_GET_ADDR(pins_);

	if (pins_ & Z80_RD) {
		uint8_t val;
		if (addr < 0x8000) {
			bool busy;
			val = rom.read(addr, now_, &busy);
			if (busy && (pins_ & Z80_M1)) {
				log("Code fetch from the ROM during its write cycle");
			}
		}
		else {
			val = ram[addr - 0x8000];
		}
		Z80_SET_DATA(pins_, static_cast<uint64_t>(val));

		if ((flags[addr] & kRead) && !(pins_ & Z80_M1)) {
			halt_at(Stop::kWatchpoint, addr);
		}
	}
	else if (pins_ & Z80_WR) {
		uint8_t val = Z80_GET_DATA(pins_);
		if (addr < 0x8000) {
			if (rom.protect) {
				log("Write to the ROM (software data protection is on)");
			}
			if (!rom.write(addr, val, now_)) {
				log("Write to the ROM lost, the previous write cycle is in progress");
			}
		}
		else {
			ram[addr - 0x8000] = val;
		}
		if (flags[addr] & kWrite) {
			halt_at(Stop::kWatchpoint, addr);
		}
	}
}

void Board::io_cycle()
{
	uint16_t addr = Z80_GET_ADDR(pins_);
	uint8_t port = addr & 0xff;
	int reg = port & 3;
	bool rd = (pins_ & Z80_RD) != 0;
	uint8_t out = Z80_GET_DATA(pins_);
	uint8_t in = 0xff; /* floating bus */

	/* 74HC138: A7..A5 */
	switch (port >> 5) {
	case 0:
		if (rd) {
			in = ctc.read(reg);
		}
		else {
			ctc.write(reg, out);
		}
		break;

	case 1:
	case 2: {
		/* A0 - B/A, A1 - C/D */
		int ch = reg & 1;
		bool control = (reg & 2) != 0;
		if ((port >> 5) == 1) {
			if (rd) {
				in = control ? sio.read_control(ch) : sio.read_data(ch);
			}
			else if (control) {
				sio.write_control(ch, out);
				if (!sio.async(ch) && sio.channel(ch).wr[4]) {
					log("SIO channel %c: synchronous modes are not simulated", 'A' + ch);
				}
			}
			else {
				if (sio.channel(ch).tx_full) {
					log("SIO channel %c: transmit buffer overwritten", 'A' + ch);
				}
				sio.write_data(ch, out);
			}
		}
		else {
			if (rd) {
				in = control ? pio.read_control() : pio.read_data(ch);
			}
			else if (control) {
				pio.write_control(ch, out);
			}
			else {
				pio.write_data(ch, out);
			}
			update_lines();
		}
		break;
	}

	case 3:
		/* Any access clears the speaker flip-flop */
		speaker_ = false;
		break;

	case 4:
		in = keyboard.read(addr, now_);
		if (!rd) {
			log("Write to the keyboard port 0x%02x, data bus contention", port);
		}
		break;

	default:
		if (rd) {
			log("Read from the display port 0x%02x, it is write only", port);
		}
		else {
			/* Digit 3 is the leftmost one */
			display[((port >> 5) - 5) * 4 + (3 - reg)] = out & 0x7f;
		}
		break;
	}

	if (rd) {
		Z80_SET_DATA(pins_, static_cast<uint64_t>(in));
	}
	if (io_flags[port] & (rd ? kRead : kWrite)) {
		halt_at(Stop::kIoBreakpoint, port);
	}
}

void Board::intack()
{
	uint8_t vector = 0xff;

	if (ctc.irq()) {
		vector = ctc.irq_ack();
	}
	else if (!ctc.in_service() && sio.irq()) {
		vector = sio.irq_ack();
	}
	else if (!ctc.in_service() && !sio.in_service() && pio.irq()) {
		vector = pio.irq_ack();
	}
	else {
		log("Interrupt acknowledged, but no device requests it anymore");
	}
	Z80_SET_DATA(pins_, static_cast<uint64_t>(vector));
}

void Board::reti()
{
	if (ctc.in_service()) {
		ctc.irq_reti();
	}
	else if (sio.in_service()) {
		sio.irq_reti();
	}
	else if (pio.in_service()) {
		pio.irq_reti();
	}
}

void Board::update_lines()
{
	uint8_t drv_a = pio.driven(0), out_a = pio.output(0);
	uint8_t drv_b = pio.driven(1), out_b = pio.output(1);
	uint8_t a = 0, b = 0;

	for (int port = 0; port < 2; ++port) {
		uint8_t drv = port ? drv_b : drv_a, out = port ? out_b : out_a;
		uint8_t &lines = port ? b : a;

		for (int i = 0; i < (port ? 2 : 8); ++i) {
			bool level = true; /* floating lines read as high */
			if (drv & (1 << i)) {
				level = (out >> i) & 1;
				if (ext_[port][i] != Ext::kFloating && level != (ext_[port][i] == Ext::kHigh)) {
					log("Short circuit on P%c%d: driven by the PIO and from the outside", 'A' + port, i);
				}
			}
			else if (ext_[port][i] != Ext::kFloating) {
				level = ext_[port][i] == Ext::kHigh;
			}
			lines |= level << i;
		}
	}

	auto low = [&](int bit) { return (drv_b & (1 << bit)) && !(out_b & (1 << bit)); };
	auto high = [&](int bit) { return (drv_b & (1 << bit)) && (out_b & (1 << bit)); };

	/* PB2: heartbeat LED to VCC, PB3: not connected */
	heartbeat_ = low(2);
	b |= low(2) ? 0 : 0x04;
	b |= low(3) ? 0 : 0x08;

	/* PB4 and PB5 pull SDA and SCL low through diodes, PB6 and PB7 are
	 * connected directly. Pull-ups on both lines */
	bool scl = !low(5) && !low(7);
	bool sda = !low(4) && !low(6);
	eeprom.set_lines(scl, sda && eeprom.sda(), now_);
	if ((high(6) && (low(4) || !eeprom.sda())) || (high(7) && low(5))) {
		log("Short circuit on the I2C bus: PB6 or PB7 drives high against a low level");
	}
	sda = sda && eeprom.sda();
	b |= low(4) ? 0 : 0x10;
	b |= low(5) ? 0 : 0x20;
	b |= sda ? 0x40 : 0;
	b |= scl ? 0x80 : 0;

	pio.set_pins(0, a);
	pio.set_pins(1, b);
}

void Board::set_ext(int port, int bit, Ext state)
{
	ext_[port][bit] = state;
	update_lines();
}

void Board::set_strobe(bool level)
{
	pio.set_strobe(0, level);
	update_lines();
}

UartPeer::Line Board::line(int ch, bool to_board) const
{
	Sio::Format f = to_board ? sio.rx_format(ch) : sio.tx_format(ch);
	return { static_cast<double>(ctc.period(1)) * f.clock_div, f.bits, f.parity, f.even, f.stop_halves,
		sio.rx_enabled(ch) && sio.async(ch) };
}

double Board::tone() const
{
	uint32_t period = ctc.period(2);
	return (power_ && period) ? kClock / 2.0 / period : 0;
}

double Board::baud() const
{
	uint32_t period = ctc.period(1);
	return (period && sio.async(0)) ? static_cast<double>(kClock) / period / sio.tx_format(0).clock_div : 0;
}

void Board::sample_audio()
{
	audio_high_ += speaker_;
	++audio_count_;
	audio_pos_ += 1.0;
	if (audio_pos_ < audio_step) {
		return;
	}
	audio_pos_ -= audio_step;

	/* Average over the sample, then block DC as C29 does */
	float x = static_cast<float>(audio_high_) / audio_count_;
	audio_y_ = x - audio_x_ + 0.995f * audio_y_;
	audio_x_ = x;
	audio_high_ = audio_count_ = 0;
	audio.push_back(audio_y_);
}

Board::Leds Board::take_leds()
{
	Leds leds = { 0, 0 };

	if (power_) {
		if (led_ticks_) {
			leds.heartbeat = static_cast<float>(led_heartbeat_) / led_ticks_;
			leds.halt = static_cast<float>(led_halt_) / led_ticks_;
		}
		else {
			leds.heartbeat = heartbeat_;
			leds.halt = (pins_ & Z80_HALT) != 0;
		}
	}
	led_ticks_ = led_heartbeat_ = led_halt_ = 0;

	return leds;
}

void Board::poke(uint16_t addr, uint8_t val)
{
	if (addr < 0x8000) {
		rom.data[addr] = val;
	}
	else {
		ram[addr - 0x8000] = val;
	}
	/* The opcode is already on the bus */
	if (addr == pc_ && z80_opdone(&cpu)) {
		Z80_SET_DATA(pins_, static_cast<uint64_t>(val));
	}
}

std::vector<uint8_t> Board::dump()
{
	std::vector<uint8_t> out(0x10000);
	for (size_t i = 0; i < out.size(); ++i) {
		out[i] = peek(i);
	}
	return out;
}

void Board::set_pc(uint16_t pc)
{
	pins_ = z80_prefetch(&cpu, pc);
	pc_ = pc;
}

void Board::instruction_boundary()
{
	uint16_t prev = pc_;

	pc_ = Z80_GET_ADDR(pins_);
	history[history_pos++] = prev;

	if (flags[pc_] & kExec) {
		halt_at(Stop::kBreakpoint, pc_);
	}

	/* The stack usually starts at 0, so the comparison has to wrap */
	int16_t sp_above = cpu.sp - step_sp_;

	switch (step_) {
	case Step::kNone:
		break;
	case Step::kInto:
		halt_at(Stop::kStep, pc_);
		break;
	case Step::kOver:
		if (pc_ == step_addr_ && sp_above >= 0) {
			halt_at(Stop::kStep, pc_);
		}
		break;
	case Step::kTo:
		if (pc_ == step_addr_) {
			halt_at(Stop::kStep, pc_);
		}
		break;
	case Step::kOut: {
		/* RET, RET cc, RETI, RETN that left the current frame */
		bool ret = opcode_[0] == 0xc9 || (opcode_[0] & 0xc7) == 0xc0 ||
			(opcode_[0] == 0xed && (opcode_[1] & 0xc7) == 0x45);
		if (ret && sp_above > 0) {
			halt_at(Stop::kStep, pc_);
		}
		break;
	}
	}

	if (step_ == Step::kOut) {
		opcode_[0] = peek(pc_);
		opcode_[1] = peek(pc_ + 1);
	}
}

void Board::step_into()
{
	step_ = Step::kInto;
}

void Board::step_over()
{
	uint8_t op = peek(pc_), op2 = peek(pc_ + 1);
	int len = 0;

	if (op == 0xcd || (op & 0xc7) == 0xc4) {
		len = 3; /* CALL */
	}
	else if ((op & 0xc7) == 0xc7 || op == 0x76) {
		len = 1; /* RST, HALT */
	}
	else if (op == 0x10 || (op == 0xed && (op2 & 0xf4) == 0xb0)) {
		len = 2; /* DJNZ, LDIR and friends */
	}

	if (len == 0) {
		step_into();
		return;
	}

	step_ = Step::kOver;
	step_addr_ = pc_ + len;
	step_sp_ = cpu.sp;
}

void Board::step_out()
{
	step_ = Step::kOut;
	step_sp_ = cpu.sp;
	opcode_[0] = peek(pc_);
	opcode_[1] = peek(pc_ + 1);
}

void Board::run_to(uint16_t addr)
{
	step_ = Step::kTo;
	step_addr_ = addr;
}
