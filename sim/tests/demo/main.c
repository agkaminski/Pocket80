/* Pocket80 simulator - demo ROM
 *
 * Uses every peripheral of the board without the firmware drivers:
 * - counts starts in the I2C EEPROM and shows the number,
 * - pressed keys scroll through the display and beep,
 * - characters from the USB UART are sent back and shown on the display,
 * - the heartbeat LED blinks from a CTC interrupt.
 */

#include <stdint.h>

__sfr __at 0x00 CTC0;
__sfr __at 0x01 CTC1;
__sfr __at 0x02 CTC2;
__sfr __at 0x03 CTC3;
__sfr __at 0x20 SIO_DATA;
__sfr __at 0x22 SIO_CTRL;
__sfr __at 0x23 SIOB_CTRL;
__sfr __at 0x41 PIOB_DATA;
__sfr __at 0x43 PIOB_CTRL;
__sfr __at 0x60 SPEAKER_RESET;

#define LED 0x04
#define SDA 0x10
#define SCL 0x20
#define SDA_IN 0x40

static uint8_t port;
static volatile uint8_t ticks;
static char text[12];

void on_timer(void)
{
	/* 56.25 Hz */
	++ticks;
	port = (ticks & 0x20) ? port | LED : port & ~LED;
	PIOB_DATA = port;
}

static volatile char queue[64];
static volatile uint8_t head;
static uint8_t tail;

void on_serial(void)
{
	queue[head & 63] = SIO_DATA;
	++head;
}

static void out(uint8_t reg, char c) __naked
{
	(void)reg; (void)c;
	__asm
		ld c, a
		out (c), l
		ret
	__endasm;
}

static uint8_t in(uint8_t reg) __naked
{
	(void)reg;
	__asm
		ld c, a
		in a, (c)
		ret
	__endasm;
}

static void show(void)
{
	for (uint8_t i = 0; i < 12; ++i) {
		out(0xa0 + ((i >> 2) << 5) + (3 - (i & 3)), text[i]);
	}
}

static void scroll(char c)
{
	for (uint8_t i = 0; i < 11; ++i) {
		text[i] = text[i + 1];
	}
	text[11] = c;
	show();
}

/* I2C, interrupts are off */
static void lines(uint8_t val)
{
	port = (port & ~(SDA | SCL)) | val;
	PIOB_DATA = port;
}

static void i2c_start(void)
{
	lines(SDA);
	lines(SDA | SCL);
	lines(SCL);
	lines(0);
}

static void i2c_stop(void)
{
	lines(0);
	lines(SCL);
	lines(SDA | SCL);
}

static uint8_t i2c_bit(uint8_t val)
{
	uint8_t ret;

	val = val ? SDA : 0;
	lines(val);
	lines(val | SCL);
	ret = PIOB_DATA & SDA_IN;
	lines(val);
	return ret;
}

/* Returns 0 if acknowledged */
static uint8_t i2c_write(uint8_t val)
{
	for (uint8_t i = 0; i < 8; ++i) {
		(void)i2c_bit(val & 0x80);
		val <<= 1;
	}
	return i2c_bit(1);
}

static uint8_t i2c_read(void)
{
	uint8_t val = 0;

	for (uint8_t i = 0; i < 8; ++i) {
		val = (val << 1) | (i2c_bit(1) ? 1 : 0);
	}
	(void)i2c_bit(1);
	return val;
}

static uint8_t count_starts(void)
{
	uint8_t count;

	i2c_start();
	if (i2c_write(0xa0)) {
		return 0;
	}
	(void)i2c_write(0);
	(void)i2c_write(0);
	i2c_start();
	(void)i2c_write(0xa1);
	count = i2c_read() + 1;
	i2c_stop();

	i2c_start();
	(void)i2c_write(0xa0);
	(void)i2c_write(0);
	(void)i2c_write(0);
	(void)i2c_write(count);
	i2c_stop();
	return count;
}

static void sio(uint8_t reg, uint8_t val)
{
	SIO_CTRL = reg;
	SIO_CTRL = val;
}

static char scan(void)
{
	static const char map[6][4] = {
		/* F1..F4 */
		{ '!', '"', '#', '$' }, { 'C', 'D', 'E', 'F' }, { '8', '9', 'A', 'B' },
		{ '4', '5', '6', '7' }, { '0', '1', '2', '3' }, { '+', '-', '*', '>' },
	};

	for (uint8_t col = 0; col < 4; ++col) {
		uint8_t rows = in(0x80 | (0x0f & ~(1 << col)));
		for (uint8_t row = 0; row < 6; ++row) {
			if (!(rows & (1 << row))) {
				return map[row][col];
			}
		}
	}
	return 0;
}

void main(void)
{
	static const char hello[] = "START       ";
	char last = 0;
	uint8_t count;

	PIOB_CTRL = 0xcf; /* bit control, PB2, PB4, PB5 are outputs */
	PIOB_CTRL = 0xcb;
	port = SDA | SCL | LED;
	PIOB_DATA = port;

	count = count_starts();
	for (uint8_t i = 0; i < 12; ++i) {
		text[i] = hello[i];
	}
	text[6] = '0' + count / 100;
	text[7] = '0' + count / 10 % 10;
	text[8] = '0' + count % 10;
	show();

	CTC1 = 0x07;
	CTC1 = 1;
	SIO_CTRL = 0x18;
	sio(4, 0x44);
	sio(3, 0xc1);
	sio(5, 0x68);
	sio(1, 0x18); /* interrupt on every received character */
	SIOB_CTRL = 2;
	SIOB_CTRL = 0x08; /* vector */

	CTC0 = 0x00; /* interrupt vector */
	CTC3 = 0xa7;
	CTC3 = 0; /* 3686400 / 256 / 256 */
	__asm__("ei");

	for (;;) {
		char key = scan();
		if (key != last) {
			last = key;
			if (key) {
				scroll(key);
				CTC2 = 0x07;
				CTC2 = 72;
			}
			else {
				CTC2 = 0x03;
				SPEAKER_RESET = 0;
			}
		}

		if (head != tail) {
			char c = queue[tail++ & 63];
			while (!(SIO_CTRL & 0x04)) { /* wait for the transmitter */
			}
			SIO_DATA = c;
			if (c >= 'a' && c <= 'z') {
				c -= 0x20;
			}
			if (c >= 0x20) {
				scroll(c);
			}
		}
	}
}
