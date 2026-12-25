/* Pocket80 simulator - tests of the board and its peripherals */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include "board.h"
#include "loader.h"
#include "pty.h"

static int failures;

#define CHECK(cond) \
	do { \
		if (!(cond)) { \
			printf("  %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			++failures; \
		} \
	} while (0)

#define CHECK_EQ(a, b) \
	do { \
		long long va = (a), vb = (b); \
		if (va != vb) { \
			printf("  %s:%d: %s = %lld (0x%llx), expected %lld (0x%llx)\n", __FILE__, __LINE__, #a, va, va, vb, vb); \
			++failures; \
		} \
	} while (0)

using Code = std::initializer_list<int>;

static std::unique_ptr<Board> make_board()
{
	auto b = std::make_unique<Board>();
	b->skip_reset_delay = true;
	b->ram_init = Board::RamInit::kZero;
	b->rom.data.fill(0);
	return b;
}

static void put(Board &b, uint16_t addr, Code code)
{
	for (int byte : code) {
		b.poke(addr++, byte);
	}
}

/* ---- CTC ---- */

static uint64_t ticks_to_zero(Ctc &ctc, int ch, uint64_t limit = 1000000)
{
	for (uint64_t i = 1; i <= limit; ++i) {
		if (ctc.tick() & (1 << ch)) {
			return i;
		}
	}
	return 0;
}

static void test_ctc()
{
	Ctc ctc;
	ctc.reset();

	/* Timer, prescaler 16 */
	ctc.write(1, 0x07);
	CHECK_EQ(ctc.period(1), 0);
	ctc.write(1, 10);
	CHECK_EQ(ctc.period(1), 160);
	CHECK_EQ(ticks_to_zero(ctc, 1), 160);
	CHECK_EQ(ticks_to_zero(ctc, 1), 160);

	/* Constant 0 means 256, prescaler 256 */
	ctc.write(0, 0x27);
	ctc.write(0, 0);
	CHECK_EQ(ticks_to_zero(ctc, 0), 65536);

	/* Down counter */
	ctc.write(2, 0x07);
	ctc.write(2, 100);
	CHECK_EQ(ctc.read(2), 100);
	for (int i = 0; i < 16 * 30; ++i) {
		ctc.tick();
	}
	CHECK_EQ(ctc.read(2), 70);

	/* New constant without a reset is used after the current period */
	ctc.write(2, 0x05);
	ctc.write(2, 5);
	CHECK_EQ(ticks_to_zero(ctc, 2), 70 * 16);
	CHECK_EQ(ticks_to_zero(ctc, 2), 5 * 16);

	/* Software reset stops the channel */
	ctc.write(2, 0x03);
	CHECK_EQ(ticks_to_zero(ctc, 2, 5000), 0);

	/* CLK/TRG inputs are grounded: triggered timer and counter do not start... */
	ctc.write(3, 0x0f);
	ctc.write(3, 4);
	CHECK_EQ(ticks_to_zero(ctc, 3, 5000), 0);
	/* ...unless the slope is switched */
	ctc.write(3, 0x19);
	CHECK_EQ(ticks_to_zero(ctc, 3, 5000), 64);
	ctc.write(0, 0x47);
	ctc.write(0, 1);
	CHECK_EQ(ticks_to_zero(ctc, 0, 5000), 0);
}

static void test_ctc_irq()
{
	Ctc ctc;
	ctc.reset();
	ctc.write(0, 0x47); /* a control word, not a vector */
	ctc.write(0, 0xf8); /* constant */
	ctc.write(0, 0x5a); /* vector, only D7..D3 are used */

	for (int ch : { 0, 2, 3 }) {
		ctc.write(ch, 0x87);
		ctc.write(ch, 1);
	}
	CHECK(!ctc.irq());
	for (int i = 0; i < 16; ++i) {
		ctc.tick();
	}
	CHECK(ctc.irq());
	CHECK_EQ(ctc.irq_ack(), 0x58);
	CHECK(!ctc.irq()); /* lower channels wait */
	ctc.write(0, 0x03);
	ctc.irq_reti();
	CHECK(ctc.irq());
	CHECK_EQ(ctc.irq_ack(), 0x5c);
	ctc.write(2, 0x03);
	ctc.write(3, 0x03); /* disabling clears a pending interrupt */
	ctc.irq_reti();
	CHECK(!ctc.irq());
	CHECK(!ctc.in_service());
}

/* ---- SIO ---- */

static void sio_reg(Sio &sio, int ch, int reg, uint8_t val)
{
	sio.write_control(ch, reg);
	sio.write_control(ch, val);
}

static uint8_t sio_get(Sio &sio, int ch, int reg)
{
	sio.write_control(ch, reg);
	return sio.read_control(ch);
}

static void sio_setup(Sio &sio, int ch, uint8_t wr1, uint8_t wr4 = 0x44, uint8_t size = 3)
{
	sio.write_control(ch, 0x18);
	sio_reg(sio, ch, 4, wr4);
	sio_reg(sio, ch, 3, 0x01 | (size << 6));
	sio_reg(sio, ch, 5, 0x08 | (size << 5));
	sio_reg(sio, ch, 1, wr1);
}

/* Receive a frame given as a string of line levels, x16 clock */
static void sio_frame(Sio &sio, int ch, const std::string &levels)
{
	for (char c : levels) {
		for (int i = 0; i < 16; ++i) {
			sio.clock(ch, c == '1');
		}
	}
}

static std::string frame8(uint8_t data)
{
	std::string s = "0";
	for (int i = 0; i < 8; ++i) {
		s += (data >> i) & 1 ? '1' : '0';
	}
	return s + "1";
}

static void test_sio_tx()
{
	Sio sio;
	sio.reset();
	CHECK_EQ(sio_get(sio, 0, 0) & 0x44, 0x44);
	CHECK_EQ(sio_get(sio, 0, 0) & 0x38, 0x28); /* DCD and CTS active, SYNC not */
	sio_setup(sio, 0, 0x02);

	sio.write_data(0, 0x35);
	CHECK_EQ(sio_get(sio, 0, 0) & Sio::kTxEmpty, 0);
	CHECK(!sio.irq());
	sio.clock(0, true);
	CHECK(sio.irq()); /* buffer moved to the shift register */
	CHECK_EQ(sio_get(sio, 0, 1) & 1, 0);
	sio.write_data(0, 0xa7);
	CHECK(!sio.irq());

	std::string line;
	for (int bit = 0; bit < 20; ++bit) {
		for (int i = 0; i < 16; ++i) {
			if (i == 8) {
				line += sio.txd(0) ? '1' : '0';
			}
			sio.clock(0, true);
		}
	}
	CHECK(line == frame8(0x35) + frame8(0xa7));
	CHECK_EQ(sio_get(sio, 0, 1) & 1, 1);

	CHECK(sio.irq());
	sio.write_control(0, 0x28);
	CHECK(!sio.irq());

	/* 7E2 */
	sio_setup(sio, 0, 0, 0x4f, 1);
	sio.write_data(0, 0x13);
	sio.write_data(0, 0x13);
	sio.clock(0, true);
	int clocks = 0;
	while (!(sio_get(sio, 0, 1) & 1)) {
		sio.clock(0, true);
		++clocks;
	}
	CHECK_EQ(clocks, 16 * (1 + 7 + 1 + 2));

	/* Break */
	sio_reg(sio, 0, 5, 0x18);
	CHECK(!sio.txd(0));
}

static void test_sio_rx()
{
	Sio sio;
	sio.reset();
	sio_setup(sio, 1, 0x1c); /* all characters, status affects vector */
	sio_reg(sio, 1, 2, 0xf0);
	sio_setup(sio, 0, 0x18);

	sio_frame(sio, 0, "11" + frame8(0x5a) + "1");
	CHECK_EQ(sio_get(sio, 0, 0) & 1, 1);
	CHECK(sio.irq());
	CHECK_EQ(sio_get(sio, 1, 2), 0xfc);
	CHECK_EQ(sio.irq_ack(), 0xfc);
	CHECK_EQ(sio.read_data(0), 0x5a);
	sio.irq_reti();
	CHECK(!sio.irq());
	CHECK_EQ(sio_get(sio, 1, 2), 0xf6); /* no interrupt pending */

	/* Channel B: receive */
	sio_frame(sio, 1, frame8(0x11));
	CHECK_EQ(sio.irq_ack(), 0xf4);
	CHECK_EQ(sio.read_data(1), 0x11);
	sio.write_control(0, 0x38); /* return from interrupt command */
	CHECK(!sio.in_service());

	/* Overrun: 3 characters fit, the last one is replaced */
	for (int i = 1; i <= 4; ++i) {
		sio_frame(sio, 0, frame8(i));
	}
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kOverrun, 0);
	CHECK_EQ(sio.read_data(0), 1);
	CHECK_EQ(sio.read_data(0), 2);
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kOverrun, Sio::kOverrun);
	CHECK_EQ(sio_get(sio, 1, 2), 0xfe); /* special receive condition */
	CHECK_EQ(sio.read_data(0), 4);
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kOverrun, Sio::kOverrun); /* latched */
	sio.write_control(0, 0x30);
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kOverrun, 0);

	/* Framing error is not latched */
	sio_frame(sio, 0, "0111111110" "11");
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kFramingError, Sio::kFramingError);
	sio.read_data(0);
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kFramingError, 0);

	/* Glitch shorter than half a bit */
	for (int i = 0; i < 4; ++i) {
		sio.clock(0, false);
	}
	sio_frame(sio, 0, "11111111111");
	CHECK_EQ(sio_get(sio, 0, 0) & 1, 0);

	/* 7 data bits, even parity: parity bit is visible as D7 */
	sio_setup(sio, 0, 0x10, 0x47, 1);
	sio_frame(sio, 0, "0" "1100000" "0" "1");
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kParityError, 0);
	CHECK_EQ(sio.read_data(0), 0x03);
	sio_frame(sio, 0, "0" "1000000" "0" "1");
	CHECK_EQ(sio_get(sio, 0, 1) & Sio::kParityError, Sio::kParityError);
}

static void test_sio_break()
{
	Sio sio;
	sio.reset();
	sio_setup(sio, 0, 0x01);
	sio_frame(sio, 0, "1" "000000000000000");
	CHECK(sio.irq());
	CHECK_EQ(sio_get(sio, 0, 0) & Sio::kBreak, Sio::kBreak);
	sio.irq_ack();
	sio.write_control(0, 0x10);
	CHECK_EQ(sio_get(sio, 0, 0) & Sio::kBreak, Sio::kBreak);
	sio.irq_reti();
	CHECK(!sio.irq());
	sio_frame(sio, 0, "11");
	CHECK(sio.irq());
	CHECK_EQ(sio_get(sio, 0, 0) & Sio::kBreak, 0);
	CHECK_EQ(sio.channel(0).count, 1); /* one null character */
}

/* Interrupt only on the first character */
static void test_sio_first()
{
	Sio sio;
	sio.reset();
	sio_setup(sio, 0, 0x08);
	sio_frame(sio, 0, frame8(1));
	CHECK(sio.irq());
	sio.read_data(0);
	sio_frame(sio, 0, frame8(2));
	CHECK(!sio.irq());
	sio.write_control(0, 0x20);
	sio_frame(sio, 0, frame8(3));
	CHECK(sio.irq());
}

/* ---- PIO ---- */

static void test_pio()
{
	Pio pio;
	pio.reset();
	CHECK_EQ(pio.driven(0), 0);

	/* Output with a handshake */
	pio.write_control(0, 0x20);
	pio.write_control(0, 0x0f);
	pio.write_control(0, 0x83);
	CHECK_EQ(pio.driven(0), 0xff);
	CHECK(!pio.ready(0));
	pio.write_data(0, 0x5a);
	CHECK(pio.ready(0));
	CHECK_EQ(pio.read_data(0), 0x5a);
	pio.set_strobe(0, false);
	CHECK(!pio.irq());
	pio.set_strobe(0, true);
	CHECK(!pio.ready(0));
	CHECK(pio.irq());
	CHECK_EQ(pio.irq_ack(), 0x20);
	pio.irq_reti();

	/* Input latched by the strobe */
	pio.write_control(0, 0x4f);
	CHECK_EQ(pio.driven(0), 0);
	(void)pio.read_data(0);
	CHECK(pio.ready(0));
	pio.set_pins(0, 0x33);
	pio.set_strobe(0, false);
	pio.set_strobe(0, true);
	pio.set_pins(0, 0x44);
	CHECK(pio.irq());
	CHECK(!pio.ready(0));
	CHECK_EQ(pio.read_data(0), 0x33);
	(void)pio.irq_ack();
	pio.irq_reti();

	/* Bidirectional: drives only during the strobe. Not available on port B */
	pio.write_control(0, 0x8f);
	pio.write_data(0, 0x77);
	CHECK_EQ(pio.driven(0), 0);
	pio.set_strobe(0, false);
	CHECK_EQ(pio.driven(0), 0xff);
	pio.set_strobe(0, true);
	pio.write_control(1, 0x8f);
	CHECK_EQ(pio.port(1).mode, Pio::kInput);
}

static void test_pio_bit_mode()
{
	Pio pio;
	pio.reset();
	pio.write_control(1, 0xcf);
	pio.write_control(1, 0x0f); /* PB0..3 in, PB4..7 out */
	CHECK_EQ(pio.driven(1), 0xf0);
	pio.set_pins(1, 0xff);
	pio.write_data(1, 0xa5);
	CHECK_EQ(pio.read_data(1), 0xaf);

	/* Interrupt when PB0 or PB1 goes low */
	pio.write_control(1, 0x40);
	pio.write_control(1, 0x97);
	pio.write_control(1, 0xfc);
	CHECK(!pio.irq());
	pio.set_pins(1, 0xfe);
	CHECK(pio.irq());
	CHECK_EQ(pio.irq_ack(), 0x40);
	pio.irq_reti();
	pio.set_pins(1, 0xfc); /* the condition was already true */
	CHECK(!pio.irq());
	pio.set_pins(1, 0xff);
	pio.set_pins(1, 0xfd);
	CHECK(pio.irq());

	/* AND, active high, interrupt latched while disabled */
	pio.reset();
	pio.set_pins(1, 0x00);
	pio.write_control(1, 0xcf);
	pio.write_control(1, 0xff);
	pio.write_control(1, 0x77);
	pio.write_control(1, 0xfc);
	pio.set_pins(1, 0x01);
	pio.write_control(1, 0x83);
	CHECK(!pio.irq());
	pio.write_control(1, 0x03);
	pio.set_pins(1, 0x03);
	CHECK(!pio.irq());
	pio.write_control(1, 0x83);
	CHECK(pio.irq());
}

/* ---- Memories ---- */

static void test_rom()
{
	Rom rom;
	bool busy;
	uint64_t t = 1000;
	auto write = [&](std::initializer_list<std::pair<int, int>> list) {
		for (auto &w : list) {
			CHECK(rom.write(w.first, w.second, t));
			t += 50;
		}
	};
	auto finish = [&] { t += rom.load_ticks + rom.cycle_ticks + 1; };

	/* Protected by default */
	write({ { 0x1000, 0x12 } });
	finish();
	CHECK_EQ(rom.read(0x1000, t, &busy), 0xff);
	CHECK(!busy);
	CHECK_EQ(rom.rejected, 1);

	/* A page with the unlock sequence, stays protected */
	write({ { 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0xa0 }, { 0x1000, 0x12 }, { 0x1001, 0x34 } });
	uint8_t a = rom.read(0x1001, t, &busy), b = rom.read(0x1001, t, &busy);
	CHECK(busy);
	CHECK_EQ(a & 0x80, 0x80);       /* inverted D7 */
	CHECK_EQ((a ^ b) & 0x40, 0x40); /* toggle bit */
	t += rom.load_ticks + 10;
	CHECK(!rom.write(0x1002, 0x56, t));
	finish();
	CHECK_EQ(rom.read(0x1000, t, &busy), 0x12);
	CHECK_EQ(rom.read(0x1001, t, &busy), 0x34);
	CHECK_EQ(rom.read(0x1002, t, &busy), 0xff);
	CHECK_EQ(rom.data[0x5555], 0xff);
	CHECK(rom.protect);

	/* Remove the protection */
	write({ { 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0x80 }, { 0x5555, 0xaa }, { 0x2aaa, 0x55 }, { 0x5555, 0x20 } });
	finish();
	CHECK_EQ(rom.read(0, t, &busy), 0xff);
	CHECK(!rom.protect);
	write({ { 0x203f, 0x01 }, { 0x2000, 0x02 } });
	finish();
	(void)rom.read(0, t, &busy);
	CHECK_EQ(rom.data[0x203f], 0x01);
	CHECK_EQ(rom.data[0x2000], 0x02);
}

struct I2cMaster {
	I2cEeprom &dev;
	uint64_t t = 100000;
	bool scl = true, sda = true;

	void set(bool c, bool d)
	{
		scl = c;
		sda = d;
		t += 20;
		dev.set_lines(scl, sda && dev.sda(), t);
		/* the bus settles after the device reacts */
		dev.set_lines(scl, sda && dev.sda(), t);
	}
	void start() { set(scl, true); set(true, true); set(true, false); set(false, false); }
	void stop() { set(false, false); set(true, false); set(true, true); }
	bool bit(bool out)
	{
		set(false, out);
		set(true, out);
		bool in = sda && dev.sda();
		set(false, out);
		return in;
	}
	bool write(uint8_t v)
	{
		for (int i = 7; i >= 0; --i) {
			bit((v >> i) & 1);
		}
		return !bit(true);
	}
	uint8_t read(bool ack)
	{
		uint8_t v = 0;
		for (int i = 0; i < 8; ++i) {
			v = (v << 1) | bit(true);
		}
		bit(!ack);
		return v;
	}
};

static void test_i2c()
{
	auto dev = std::make_unique<I2cEeprom>();
	I2cMaster m { *dev };

	/* Page write wraps inside of 128 bytes */
	m.start();
	CHECK(m.write(0xa0));
	CHECK(m.write(0x12));
	CHECK(m.write(0x7e));
	for (int v : { 0x11, 0x22, 0x33 }) {
		CHECK(m.write(v));
	}
	CHECK_EQ(dev->data[0x127e], 0xff);
	m.stop();
	CHECK_EQ(dev->data[0x127e], 0x11);
	CHECK_EQ(dev->data[0x127f], 0x22);
	CHECK_EQ(dev->data[0x1200], 0x33);

	/* No acknowledge during the write cycle */
	m.start();
	CHECK(!m.write(0xa0));
	m.stop();
	m.t += dev->cycle_ticks;

	/* Random read with a repeated start, then sequential */
	m.start();
	CHECK(m.write(0xa0));
	CHECK(m.write(0x12));
	CHECK(m.write(0x7e));
	m.start();
	CHECK(m.write(0xa1));
	CHECK_EQ(m.read(true), 0x11);
	CHECK_EQ(m.read(true), 0x22);
	CHECK_EQ(m.read(false), 0xff);
	m.stop();

	/* Current address read */
	dev->data[0x1281] = 0x5a;
	m.start();
	CHECK(m.write(0xa1));
	CHECK_EQ(m.read(false), 0x5a);
	m.stop();

	/* Other device address */
	m.start();
	CHECK(!m.write(0xa2));
	m.stop();
}

/* ---- Keyboard ---- */

static void test_keyboard()
{
	Keyboard k;
	CHECK_EQ(k.read(0x80, 0), 0xff);

	k.set(Keyboard::find("F1"), true, 0);
	CHECK_EQ(k.read(0x8e, 0), 0xfe);
	CHECK_EQ(k.read(0x8d, 0), 0xff);
	k.set(Keyboard::find("go!"), true, 0);
	CHECK_EQ(k.read(0x87, 0), 0xdf);
	CHECK_EQ(k.read(0x80, 0), 0xde);
	k.release_all(0);

	/* Three corners of a rectangle produce the fourth one */
	k.set(Keyboard::find("F1"), true, 0);
	k.set(Keyboard::find("F2"), true, 0);
	k.set(Keyboard::find("C"), true, 0);
	CHECK_EQ(k.read(0x8d, 0), 0xfc);
	k.release_all(0);
	CHECK_EQ(Keyboard::find("nope"), -1);

	k.bounce_ticks = 20000;
	k.set(0, true, 1000);
	bool high = false, low = false;
	for (int t = 1000; t < 21000; t += 100) {
		(k.read(0x8e, t) & 1 ? high : low) = true;
	}
	CHECK(high && low);
	CHECK_EQ(k.read(0x8e, 21000), 0xfe);
}

/* ---- Whole board ---- */

static void test_display()
{
	auto b = make_board();
	/* LD A,'A'; OUT (A3),A; LD A,'B'; OUT (C0),A; LD A,'C'; OUT (E1),A; HALT */
	put(*b, 0, { 0x3e, 'A', 0xd3, 0xa3, 0x3e, 'B', 0xd3, 0xc0, 0x3e, 'C', 0xd3, 0xe1, 0x76 });
	b->set_power(true);
	b->run(200);
	CHECK(std::string(b->display.begin(), b->display.end()) == "A      B  C ");
	(void)b->take_leds();
	b->run(100);
	CHECK(b->take_leds().halt == 1.0f);
}

static void test_reset()
{
	auto b = make_board();
	put(*b, 0, { 0x3e, 0x55, 0x32, 0x00, 0x90, 0x76 }); /* LD A,55; LD (9000),A; HALT */
	b->skip_reset_delay = false;
	b->set_power(true);
	b->run(Board::kResetTicks - 100);
	CHECK(b->in_reset());
	CHECK_EQ(b->peek(0x9000), 0);
	b->run(300);
	CHECK(!b->in_reset());
	CHECK_EQ(b->peek(0x9000), 0x55);

	/* RESET keeps the RAM, the power switch does not */
	b->poke(0x9001, 0x77);
	b->set_reset_button(true);
	b->run(Board::kResetTicks * 2);
	CHECK(b->in_reset());
	b->set_reset_button(false);
	CHECK(!b->in_reset());
	CHECK_EQ(b->peek(0x9001), 0x77);
	b->set_power(false);
	b->set_power(true);
	CHECK_EQ(b->peek(0x9001), 0);
}

static void test_speaker()
{
	auto b = make_board();
	/* CTC channel 2: /16, 72 -> 3200 Hz, halved by the flip-flop */
	put(*b, 0, { 0x3e, 0x07, 0xd3, 0x02, 0x3e, 72, 0xd3, 0x02, 0x18, 0xfe });
	b->audio_step = Board::kClock / 48000.0;
	b->set_power(true);
	b->run(Board::kClock);
	CHECK(std::fabs(b->tone() - 1600) < 0.01);
	CHECK(std::abs(static_cast<int>(b->audio.size()) - 48000) <= 1);
	int crossings = 0;
	for (size_t i = 1; i < b->audio.size(); ++i) {
		crossings += (b->audio[i - 1] < 0) != (b->audio[i] < 0);
	}
	CHECK(std::abs(crossings - 3200) <= 8);

	/* Continuous writes to the 0x60 port keep the speaker silent */
	put(*b, 8, { 0xd3, 0x60, 0x18, 0xfc });
	b->set_pc(8);
	b->run(1000);
	b->audio.clear();
	b->run(Board::kClock / 10);
	CHECK(b->rom.data[8] == 0xd3);
	float peak = 0;
	for (float s : b->audio) {
		peak = std::max(peak, std::fabs(s));
	}
	CHECK(peak < 0.9f);
}

/* All three chips interrupt in IM2 at the same time */
static void test_daisy_chain()
{
	auto b = make_board();
	put(*b, 0, {
		0x31, 0x00, 0x00,       /* LD SP,0 */
		0xed, 0x5e,             /* IM 2 */
		0x3e, 0x01, 0xed, 0x47, /* LD I,1 */
		0x21, 0x00, 0x90,       /* LD HL,9000 */
		0xfb,                   /* EI */
		0x18, 0xfe,             /* JR $ */
	});
	/* Handlers store their number, then enable nested interrupts */
	for (int i = 0; i < 3; ++i) {
		int handler = 0x200 + i * 0x10;
		put(*b, 0x100 + i * 0x20, { handler & 0xff, handler >> 8 });
		put(*b, handler, { 0x36, i + 1, 0x23, 0xfb, 0x00, 0x00, 0x36, 0x11 * (i + 1), 0x23, 0xed, 0x4d });
	}
	/* SIO needs a Reset Tx Interrupt Pending command */
	put(*b, 0x210, { 0x36, 2, 0x23, 0x3e, 0x28, 0xd3, 0x22, 0xfb, 0x00, 0x00, 0x36, 0x22, 0x23, 0xed, 0x4d });
	b->set_power(true);
	b->run(20);

	b->pio.write_control(0, 0x40);
	b->pio.write_control(0, 0x0f);
	b->pio.write_control(0, 0x83);
	b->pio.write_data(0, 0);
	b->set_strobe(false);
	b->set_strobe(true);
	sio_reg(b->sio, 1, 2, 0x20);
	sio_setup(b->sio, 0, 0x02);
	b->sio.write_data(0, 'x');
	b->sio.clock(0, true);
	b->ctc.write(0, 0x00);
	b->ctc.write(0, 0x87);
	b->ctc.write(0, 1);
	for (int i = 0; i < 16; ++i) {
		b->ctc.tick();
	}
	b->ctc.write(0, 0x81 | 0x40); /* counter: no more ticks, still pending */
	CHECK(b->ctc.irq() && b->sio.irq() && b->pio.irq());

	b->run(1000);
	std::vector<int> got(b->ram.begin() + 0x1000, b->ram.begin() + 0x1007);
	CHECK((got == std::vector<int> { 1, 0x11, 2, 0x22, 3, 0x33, 0 }));
	CHECK(!b->ctc.in_service() && !b->sio.in_service() && !b->pio.in_service());

	/* Higher priority interrupt nests in a lower one */
	b->ram.fill(0);
	b->set_strobe(false);
	b->set_strobe(true);
	b->cpu.hl = 0x9000;
	b->pio.write_data(0, 0);
	b->run_to(0x222);
	b->run(1000);
	CHECK_EQ(b->pc(), 0x222);
	b->ctc.write(0, 0x87);
	b->ctc.write(0, 1);
	for (int i = 0; i < 16; ++i) {
		b->ctc.tick();
	}
	b->ctc.write(0, 0xc1);
	b->run(1000);
	got.assign(b->ram.begin() + 0x1000, b->ram.begin() + 0x1005);
	CHECK((got == std::vector<int> { 3, 1, 0x11, 0x33, 0 }));
}

/* Echo over the USB UART: the whole path with the CTC as a clock */
static void test_uart(double fixed_baud, bool expect_ok)
{
	auto b = make_board();
	put(*b, 0, {
		0x3e, 0x07, 0xd3, 0x01, 0x3e, 0x01, 0xd3, 0x01, /* 14400 baud */
		0x3e, 0x18, 0xd3, 0x22,
		0x3e, 0x04, 0xd3, 0x22, 0x3e, 0x44, 0xd3, 0x22,
		0x3e, 0x03, 0xd3, 0x22, 0x3e, 0xc1, 0xd3, 0x22,
		0x3e, 0x05, 0xd3, 0x22, 0x3e, 0x68, 0xd3, 0x22,
		0xdb, 0x22, 0xe6, 0x01, 0x28, 0xfa,             /* wait for a character */
		0xdb, 0x20, 0xd3, 0x20, 0x18, 0xf4,
	});
	if (fixed_baud > 0) {
		b->uart[0].automatic = false;
		b->uart[0].baud = fixed_baud;
	}
	b->set_power(true);
	b->run(10000);
	CHECK(std::fabs(b->baud() - 14400) < 0.01);

	std::string text = "Hello, Pocket80! 0123456789 \x01\x80\xff";
	b->uart[0].tx.assign(text.begin(), text.end());
	uint64_t start = b->now();
	while (b->uart[0].rx.size() < text.size() && b->now() - start < Board::kClock) {
		b->run(100);
	}
	std::string got(b->uart[0].rx.begin(), b->uart[0].rx.end());
	CHECK_EQ(got == text, expect_ok);
	if (expect_ok) {
		double bits = (b->now() - start) / 256.0;
		CHECK(bits > text.size() * 10 && bits < text.size() * 10 + 20);
	}
}

static void test_uart_loopback()
{
	auto b = make_board();
	put(*b, 0, { 0x18, 0xfe });
	b->loopback_b = true;
	b->set_power(true);
	b->run(10);
	b->ctc.write(1, 0x07);
	b->ctc.write(1, 1);
	sio_setup(b->sio, 1, 0);
	b->sio.write_data(1, 0xc3);
	b->run(256 * 12);
	CHECK_EQ(b->sio.read_data(1), 0xc3);
}

static void test_gpio_and_heartbeat()
{
	auto b = make_board();
	put(*b, 0, { 0x18, 0xfe });
	b->set_power(true);
	b->pio.write_control(0, 0xcf);
	b->pio.write_control(0, 0xff);
	b->set_ext(0, 3, Board::Ext::kLow);
	CHECK_EQ(b->pio.read_data(0), 0xf7);
	b->set_ext(0, 3, Board::Ext::kFloating);
	CHECK_EQ(b->pio.read_data(0), 0xff);

	/* PB2 low lights the LED. Program: control 0xcf, 0xfb, data 0x00 */
	put(*b, 0x10, { 0x3e, 0xcf, 0xd3, 0x43, 0x3e, 0xfb, 0xd3, 0x43, 0xaf, 0xd3, 0x41, 0x18, 0xfe });
	b->set_pc(0x10);
	b->run(200);
	(void)b->take_leds();
	b->run(100);
	CHECK(b->take_leds().heartbeat == 1.0f);
}

/* 24C512 through the PIO: SDA - PB4 out, PB6 in; SCL - PB5 out, PB7 in */
static void test_i2c_on_board()
{
	auto b = make_board();
	b->set_power(true);

	uint8_t port = 0x30;
	auto out = [&](uint8_t val) {
		put(*b, 0x10, { 0x3e, val, 0xd3, 0x41, 0x18, 0xfe });
		b->set_pc(0x10);
		b->run(40);
	};
	put(*b, 0, { 0x3e, 0xcf, 0xd3, 0x43, 0x3e, 0xcf, 0xd3, 0x43, 0x18, 0xfe });
	b->run(100);
	auto sda = [&](bool v) { port = (port & ~0x10) | (v ? 0x10 : 0); out(port); };
	auto scl = [&](bool v) { port = (port & ~0x20) | (v ? 0x20 : 0); out(port); };
	auto bit = [&](bool v) {
		sda(v);
		scl(true);
		bool in = b->pio.read_data(1) & 0x40;
		scl(false);
		return in;
	};
	auto write = [&](uint8_t v) {
		for (int i = 7; i >= 0; --i) {
			bit((v >> i) & 1);
		}
		return !bit(true);
	};
	auto start = [&] { sda(true); scl(true); sda(false); scl(false); };
	auto stop = [&] { sda(false); scl(true); sda(true); };

	out(0x30);
	CHECK_EQ(b->pio.read_data(1) & 0xc0, 0xc0);
	start();
	CHECK(write(0xa0));
	CHECK(write(0x00));
	CHECK(write(0x10));
	CHECK(write(0x9a));
	stop();
	CHECK_EQ(b->eeprom.data[0x10], 0x9a);
	CHECK(b->events.empty());
}

static void test_debugger()
{
	auto b = make_board();
	put(*b, 0, {
		0x31, 0x00, 0x00,       /* 0: LD SP,0 */
		0xcd, 0x20, 0x00,       /* 3: CALL 20 */
		0x06, 0x05,             /* 6: LD B,5 */
		0x10, 0xfe,             /* 8: DJNZ $ */
		0x32, 0x34, 0x92,       /* a: LD (9234),A */
		0xd3, 0xa0,             /* d: OUT (A0),A */
		0x18, 0xfe,             /* f: JR $ */
	});
	put(*b, 0x20, { 0x3e, 0x42, 0xcd, 0x30, 0x00, 0xc9 });
	put(*b, 0x30, { 0x3c, 0xc9 });
	b->set_power(true);

	auto step = [&](void (Board::*fn)()) {
		((*b).*fn)();
		b->run(100000);
		CHECK(b->stop_reason() == Board::Stop::kStep);
		return b->pc();
	};
	CHECK_EQ(step(&Board::step_into), 0x00);
	CHECK_EQ(step(&Board::step_into), 0x03);
	CHECK_EQ(b->cpu.sp, 0);
	CHECK_EQ(step(&Board::step_into), 0x20);
	CHECK_EQ(step(&Board::step_into), 0x22);
	CHECK_EQ(b->cpu.a, 0x42);
	CHECK_EQ(step(&Board::step_into), 0x30);
	CHECK_EQ(step(&Board::step_out), 0x25);
	CHECK_EQ(b->cpu.a, 0x43);
	CHECK_EQ(step(&Board::step_out), 0x06);
	CHECK_EQ(step(&Board::step_over), 0x08);
	CHECK_EQ(step(&Board::step_over), 0x0a);
	CHECK_EQ(b->cpu.b, 0);

	b->set_pc(0x03);
	CHECK_EQ(step(&Board::step_into), 0x03);
	CHECK_EQ(step(&Board::step_over), 0x06);

	b->flags[0x0a] = Board::kExec;
	b->run(1000);
	CHECK(b->stop_reason() == Board::Stop::kBreakpoint);
	CHECK_EQ(b->pc(), 0x0a);
	b->flags[0x9234] = Board::kWrite;
	b->run(1000);
	CHECK(b->stop_reason() == Board::Stop::kWatchpoint);
	CHECK_EQ(b->stop_address(), 0x9234);
	CHECK_EQ(b->peek(0x9234), 0x43);
	b->io_flags[0xa0] = Board::kWrite;
	b->run(1000);
	CHECK(b->stop_reason() == Board::Stop::kIoBreakpoint);

	std::vector<uint8_t> dump = b->dump();
	CHECK_EQ(dump.size(), 0x10000);
	CHECK_EQ(dump[0x20], 0x3e);
	CHECK_EQ(dump[0x9234], 0x43);
}

/* ---- Files ---- */

static std::string temp_dir()
{
	static std::string dir;
	if (dir.empty()) {
		char name[] = "/tmp/pocket80-test-XXXXXX";
		dir = mkdtemp(name);
	}
	return dir;
}

static std::string temp_file(const std::string &name, const std::string &text)
{
	std::string path = temp_dir() + "/" + name;
	CHECK(write_file(path, reinterpret_cast<const uint8_t *>(text.data()), text.size()));
	return path;
}

static void test_loader()
{
	std::vector<uint8_t> image;
	std::string error;

	CHECK(load_rom(temp_file("a.bin", "abc"), image, error));
	CHECK_EQ(image.size(), 0x8000);
	CHECK_EQ(image[2], 'c');
	CHECK_EQ(image[3], 0xff);

	CHECK(load_rom(temp_file("a.ihx", ":03001000010203E7\r\n:00000001FF\r\n"), image, error));
	CHECK_EQ(image[0x12], 3);
	CHECK(!load_rom(temp_file("b.ihx", ":03001000010203E8\n:00000001FF\n"), image, error));
	CHECK(!load_rom(temp_file("c.ihx", ":0190000001 6E\n"), image, error));
	CHECK(!load_rom(temp_file("d.ihx", ":01900000016E\n:00000001FF\n"), image, error)); /* RAM */
	CHECK(!load_rom(temp_file("e.bin", std::string(0x8001, 'x')), image, error));
	CHECK(!load_rom(temp_file("f.bin", ""), image, error));
	CHECK(!load_rom(temp_dir() + "/none.bin", image, error));
	CHECK_EQ(image[0x12], 3); /* untouched by failures */
}

static void test_symbols()
{
	Symbols s;
	uint16_t addr = 0;

	std::string rom = temp_file("m.bin", "x");
	temp_file("m.map", "     00000200  _main                              main\n     0000012A  l__CODE\n     00008000  _buff\n");
	CHECK(s.load_for_rom(rom) == temp_dir() + "/m.map");
	CHECK(s.resolve("main", addr) && addr == 0x200);
	CHECK(s.resolve("_buff", addr) && addr == 0x8000);
	CHECK(s.resolve("1f0", addr) && addr == 0x1f0);
	CHECK(!s.resolve("nothing", addr));
	CHECK(!s.resolve("l__CODE", addr));
	CHECK(s.nearest(0x212) == "_main+0x12");
	CHECK(s.nearest(0x100) == "");

	temp_file("m.noi", "DEF _start 0x10\nDEF s__CODE 0x200\nLOAD m.ihx\n");
	CHECK(s.load_for_rom(rom) == temp_dir() + "/m.noi");
	CHECK(s.at(0x10) && *s.at(0x10) == "_start");
	CHECK(!s.at(0x200));

	std::string text;
	uint8_t code[] = { 0xcd, 0x34, 0x12 };
	CHECK_EQ(disassemble(0, [&](uint16_t a) { return code[a % 3]; }, text), 3);
	CHECK(text == "CALL 1234h");
}

static void test_pty()
{
	Pty pty;
	std::string error, link = temp_dir() + "/uart";

	CHECK(pty.open(link, error));
	CHECK(pty.path() == link);
	int fd = open(link.c_str(), O_RDWR | O_NOCTTY);
	CHECK(fd >= 0);

	const uint8_t out[] = { 0x00, 0x0a, 0x0d, 0x03, 0xff };
	pty.write(out, sizeof(out));
	uint8_t in[16];
	CHECK_EQ(read(fd, in, sizeof(in)), sizeof(out));
	CHECK(std::equal(out, out + sizeof(out), in));

	CHECK_EQ(write(fd, "\r\x04", 2), 2);
	std::deque<uint8_t> got;
	for (int i = 0; i < 100 && got.size() < 2; ++i) {
		pty.read(got);
		usleep(1000);
	}
	CHECK(got.size() == 2 && got[0] == '\r' && got[1] == 4);
	close(fd);
	pty.close();
	CHECK(access(link.c_str(), F_OK) != 0);
}

int main()
{
	const std::pair<const char *, std::function<void()>> tests[] = {
		{ "ctc", test_ctc },
		{ "ctc interrupts", test_ctc_irq },
		{ "sio transmitter", test_sio_tx },
		{ "sio receiver", test_sio_rx },
		{ "sio break", test_sio_break },
		{ "sio first character", test_sio_first },
		{ "pio handshake modes", test_pio },
		{ "pio bit mode", test_pio_bit_mode },
		{ "rom programming", test_rom },
		{ "i2c eeprom", test_i2c },
		{ "keyboard", test_keyboard },
		{ "display", test_display },
		{ "reset and power", test_reset },
		{ "speaker", test_speaker },
		{ "interrupt daisy chain", test_daisy_chain },
		{ "uart, automatic settings", [] { test_uart(0, true); } },
		{ "uart, 14400 baud", [] { test_uart(14400, true); } },
		{ "uart, 2% off", [] { test_uart(14688, true); } },
		{ "uart, wrong baud rate", [] { test_uart(9600, false); } },
		{ "uart loopback", test_uart_loopback },
		{ "gpio and heartbeat", test_gpio_and_heartbeat },
		{ "i2c eeprom on the board", test_i2c_on_board },
		{ "debugger", test_debugger },
		{ "rom loader", test_loader },
		{ "symbols", test_symbols },
		{ "pseudo terminal", test_pty },
	};

	int failed = 0;
	for (auto &t : tests) {
		int before = failures;
		t.second();
		bool ok = failures == before;
		failed += !ok;
		printf("%s %s\n", ok ? "ok  " : "FAIL", t.first);
	}
	printf("%d of %zu failed\n", failed, std::size(tests));
	if (std::system(("rm -rf '" + temp_dir() + "'").c_str()) != 0) {
		return 1;
	}
	return failed ? 1 : 0;
}
