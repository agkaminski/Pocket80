# Pocket80

Personal computer with monitor software that fits into a pocket. Successor to the
[Pocket265](https://github.com/agkaminski/Pocket265) with more features and a more
powerful Z80 CPU onboard.

The current hardware revision is C.

## Key features

- Z80 CPU @3.6864 MHz,
- 32 KB of SRAM,
- 32 KB of EEPROM,
- 12-character alphanumeric LED display (3x DL1414),
- 24-key keyboard,
- Z80 CTC:
    - interval system timer,
    - baud rate generator,
    - sound (via onboard piezo driver).
- Z80 SIO:
    - USB UART port,
    - expansion connector UART port,
    - baud rate of up to 14400 baud.
- Z80 PIO:
    - onboard 64 KB of I2C EEPROM memory,
    - heartbeat LED,
    - expansion connector GPIOs.
- Built-in LiPo battery:
    - USB-C battery charging circuitry,
    - battery level indicator.
- CPU bus debug connector (40-pin FFC).

## Memory map

| Start  | End    | Description |
|--------|--------|-------------|
| 0x0000 | 0x7FFF | ROM         |
| 0x8000 | 0xFFFF | RAM         |

## I/O map

| Start | End  | Description          |
|-------|------|----------------------|
| 0x00  | 0x1F | Z80 CTC              |
| 0x20  | 0x3F | Z80 SIO              |
| 0x40  | 0x5F | Z80 PIO              |
| 0x60  | 0x7F | Sound reset          |
| 0x80  | 0x9F | Keyboard             |
| 0xA0  | 0xBF | Display 1 (leftmost) |
| 0xC0  | 0xDF | Display 2            |
| 0xE0  | 0xFF | Display 3            |

Only the address lines A5-A7 select the device, so its registers repeat across the
whole range.

## Firmware

Sources are in the `fw` directory. Building requires [SDCC](https://sdcc.sourceforge.net),
GNU make and binutils:

```
cd fw/monitor
make
```

This creates the ROM image `monitor.bin`. `make install` programs it to the
AT28C256 EEPROM with [minipro](https://gitlab.com/DavidGriffith/minipro).

## Simulator

ROM images can be run on a Linux PC, without programming the real device. The
simulator covers the whole computer with its peripherals and has a built-in
debugger. See the [simulator README](sim/README.md) for details.

<a href="sim/README.md"><img src="sim/img/screenshot.png" width="90%" alt="Pocket80 simulator"></a>

## Hardware

- [schematic](schematic.pdf),
- [KiCad project](kicad),
- [production files](kicad/production) (gerbers, BOM, component positions),
- [enclosure and assembly tools](3d) (FreeCAD, 3MF).

### PCB visualisation

Revision C, rendered from the production gerbers.

<img src="img/pcb/top.png" width="45%" alt="PCB top side"> <img src="img/pcb/bottom.png" width="45%" alt="PCB bottom side">

## License

[CC BY-NC 4.0](LICENSE). Third-party code used by the simulator has its own licenses,
see the [simulator README](sim/README.md#source-code).
