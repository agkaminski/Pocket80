#!/bin/sh
# Build the demo ROM and check all peripherals through it
# Usage: run.sh WORK_DIR CLI

set -eu

work=$1
cli=$2
src=$(cd "$(dirname "$0")" && pwd)
sdcc=$(command -v sdcc || command -v sdcc-sdcc)
as=$(command -v sdasz80 || command -v sdcc-sdasz80)

rm -rf "$work"
mkdir -p "$work"
cd "$work"
"$as" -l -o -s crt0.rel "$src/crt0.s"
"$sdcc" -mz80 -c -o main.rel "$src/main.c"
"$sdcc" -mz80 --no-std-crt0 --code-loc 0x0200 --data-loc 0x8000 -o demo.ihx crt0.rel main.rel

# Starts are counted in the I2C EEPROM, erased cell is 0xff
"$cli" -t 200 --eeprom eeprom.bin --expect "START 000   " demo.ihx
"$cli" -t 200 --eeprom eeprom.bin --expect "START 001   " demo.ihx

# Every key gives its own character
"$cli" -t 2700 --expect '+-*>01234567' \
	-k INC@100+50 -k DEC@200+50 -k SEL@300+50 -k 'GO!@400+50' -k 0@500+50 -k 1@600+50 -k 2@700+50 -k 3@800+50 \
	-k 4@900+50 -k 5@1000+50 -k 6@1100+50 -k 7@1200+50 demo.ihx
"$cli" -t 1400 --expect '89ABCDEF!"#$' \
	-k 8@100+50 -k 9@200+50 -k A@300+50 -k B@400+50 -k C@500+50 -k D@600+50 -k E@700+50 -k F@800+50 \
	-k F1@900+50 -k F2@1000+50 -k F3@1100+50 -k F4@1200+50 demo.ihx

# UART echo
printf 'Hello, z80!\n' > in.txt
"$cli" -t 300 -i in.txt -I 100 -o out.txt --expect ' HELLO, Z80!' demo.ihx
cmp in.txt out.txt
