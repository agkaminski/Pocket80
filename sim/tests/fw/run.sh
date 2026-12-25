#!/bin/sh
# Build the firmware from a copy of the sources and run it in the simulator
# Usage: run.sh FW_DIR WORK_DIR CLI

set -eu

fw=$1
work=$2
cli=$3

rm -rf "$work"
mkdir -p "$work"
cp -r "$fw/." "$work"

make -C "$work/bootloader" clean all > "$work/build.log" 2>&1 || { cat "$work/build.log"; exit 1; }
make -C "$work/monitor" clean all >> "$work/build.log" 2>&1 || { cat "$work/build.log"; exit 1; }

# DL1414 has no lower case letters, they are blank
"$cli" -t 500 --expect " B          " "$work/bootloader/bootloader.bin"

"$cli" -t 1000 --expect "[ POCKET80 ]" --uart-out "$work/uart.txt" "$work/monitor/monitor.bin"
grep -q '^\[ POCKET80 \]' "$work/uart.txt"
"$cli" -t 1000 --break sio_init "$work/monitor/monitor.bin" | grep 'breakpoint at .* _sio_init'
