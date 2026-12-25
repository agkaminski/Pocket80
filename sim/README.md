# Pocket80 simulator

Runs Pocket80 ROM images on a Linux PC, without programming the real device.
Simulates the hardware revision C, down to single clock cycles and serial line
bits. Knows nothing about the software, so any ROM can be used.

![screenshot](img/screenshot.png)

## Building

Requires CMake 3.20+ and a C++17 compiler. SDL3 is taken from the system or, if
missing, built from sources (downloaded, together with Dear ImGui). On Ubuntu:

```
sudo apt install build-essential cmake ninja-build xorg-dev libwayland-dev \
	wayland-protocols libxkbcommon-dev libegl1-mesa-dev libdbus-1-dev \
	libasound2-dev libpulse-dev
cd sim
cmake -S . -B build -G Ninja
cmake --build build
```

Add `-DSIM_APP=OFF` to build only the command line runner, it has no
dependencies.

## Usage

```
build/app/pocket80-sim ../fw/monitor/monitor.bin
```

`.bin`, `.hex` and `.ihx` images are accepted, also by drag and drop. Symbols are
read from the SDCC `.noi` or `.map` file next to the image. The image is
reloaded and the board is power cycled each time the file changes, so it is
enough to run `make`.

| Key           | Function              | Key   | Function    |
|---------------|-----------------------|-------|-------------|
| 0-9 A-F F1-F4 | same keys             | F5    | run / pause |
| Up, Down      | INC, DEC              | F7    | power cycle |
| Tab           | SEL                   | F8    | reset       |
| Enter         | GO!                   | F9    | reload ROM  |
| M             | mute                  | F10   | step over   |
| Ctrl+O        | open ROM              | F11   | step into   |
| Ctrl+S        | save 64 KB dump       | F12   | step out    |

Keys can be changed in Settings. Right click holds a button, so several can be
pressed at once.

Serial ports are available in the built-in terminals and as pseudo terminals
`/tmp/pocket80-usb` and `/tmp/pocket80-exp`:

```
picocom /tmp/pocket80-usb
```

The baud rate set in the terminal emulator does not matter. By default the other
side of the line follows the settings of the SIO. To catch wrong settings switch
it to a fixed baud rate in the terminal options.

Settings, the window layout and the I2C EEPROM contents are kept in
`~/.local/share/pocket80-sim`.

### Command line

`build/pocket80-cli` runs a ROM without a window, faster than the real time. It is
meant for scripts:

```
pocket80-cli -t 500 --expect "[ POCKET80 ]" --uart-out uart.txt monitor.bin
pocket80-cli -t 1000 -k F1@200 -k GO!@400+50 --dump memory.bin monitor.bin
```

See `pocket80-cli --help`.

## What is simulated

| Part | Notes |
|------|-------|
| Z80 | cycle-stepped, undocumented instructions and flags, IM 0/1/2 |
| ROM 28C256 | write cycles, page mode, DATA polling, toggle bit, software data protection |
| RAM | random, zeroed or filled at power up |
| CTC | all channels, interrupts. CLK/TRG inputs are grounded, as on the board |
| SIO | asynchronous modes bit by bit, errors, breaks, all interrupt sources |
| PIO | all modes, handshake, interrupts, forcing levels on the expansion connector |
| Interrupts | daisy chain CTC, SIO, PIO, with nesting and RETI |
| 24C512 | I2C protocol on PB4-PB7, page writes, write cycle time |
| Keyboard | matrix with ghosting, optional contact bounce |
| DL1414 | 64 character set, other codes (e.g. lower case) are blank |
| Speaker | flip-flop driven by the CTC, cleared by the port 0x60 |
| LEDs | heartbeat, HALT, charging, power and battery level |
| Reset | 242 ms pulse of the NE555 |

Not simulated: synchronous modes of the SIO (a warning is logged), BUSRQ, WAIT
and NMI (not used on the board), analog effects.

Known simplifications: floating lines and the data bus read as ones, shapes of
the DL1414 characters are approximate.

The Log window (`-v` in the command line) lists operations that are probably
bugs: writes to the protected ROM, reads from write-only ports, overwritten
transmit buffer or short circuits on the PIO lines.

## Tests

```
cd build
ctest --output-on-failure
```

With SDCC installed, the firmware from `fw` is built and run too. The sources are
copied first, so `fw` itself is not modified.
`tests/demo` is a small ROM that uses all peripherals.

ZEXDOC and ZEXALL take several minutes and are disabled by default:

```
cmake -DSIM_ZEX=ON .
cmake --build .
ctest -L slow -j2
```

## Source code

- `core` - the computer, no dependencies, deterministic,
- `host` - pseudo terminals,
- `cli` - command line runner,
- `app` - graphical application. `pcb_data.h` is generated from the KiCad project
  by `tools/pcb2header.py`,
- `third_party` - `z80.h` and `z80dasm.h` from
  [floooh/chips](https://github.com/floooh/chips) (zlib license), memory editor
  from [imgui_club](https://github.com/ocornut/imgui_club) (MIT license).

[SDL3](https://libsdl.org) (zlib license) and
[Dear ImGui](https://github.com/ocornut/imgui) (MIT license) are downloaded
during the build.
