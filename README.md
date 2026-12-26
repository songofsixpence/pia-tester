# PIA Tester

**A bench and overnight soak tester for 6821-family PIAs:** MC6821, MC68A21, MC68B21 and pin-compatible 6520 parts.

Used pulls and "new old stock" PIAs from online sellers are often dead, partly working, or relabeled. A chip can run one pinball or arcade board fine, because that game never uses the pin that's bad, and then fail in another. This tester exercises the whole chip, at the speed grade you choose, and keeps looping so intermittent faults show up overnight.

Designed by [That Old Pinball](https://thatoldpinball.com). Assembled testers are available there, or build your own from this repository.

---

## What it tests

Every pass runs all of these, then repeats forever:

1. **Reset:** all registers read 0 after /RESET.
2. **Registers and data bus:** DDRA, DDRB, CRA and CRB with walking-1, walking-0 and checkerboard patterns.
3. **Ports:** all 16 port lines in both directions. PA0–7 and PB0–7 are looped together on the board through 1k resistors.
4. **Control lines:** CA2 → CB1 and CB2 → CA1 (also through 1k resistors), on rising and falling edges, including the interrupt flags.
5. **Interrupt outputs:** /IRQA and /IRQB go low when enabled and stay high when masked.
6. **Chip selects:** the chip ignores writes when CS0, CS1 or /CS2 is inactive.
7. **Speed grade:** bus timing for a 6821 (1 MHz), 68A21 (1.5 MHz) or 68B21 (2 MHz), set by jumper J3.

Not covered: the CA2/CB2 handshake and pulse output modes, CA2/CB2 as interrupt inputs, and analog characterization (drive current, leakage, exact timing margins). The speed test is a functional check at speed.

---

## Using the tester

1. **Clean the chip's legs.** Pulled chips are usually oxidized. Use a fiberglass pen or brass brush, then isopropyl alcohol. Dirty legs cause false failures (see Troubleshooting).
2. **Power off.** Fit the chip in the ZIF socket with **pin 1 at the lever end** (match the notch), then close the lever.
3. **Set J3 for the speed grade printed on the chip:**

   | J3 | Tests as |
   |---|---|
   | No jumper | 6821 (1.0 MHz) |
   | Pins 1–2 | 68A21 (1.5 MHz) |
   | Pins 2–3 | 68B21 (2.0 MHz) |

4. **Power up from USB-C** (5V).
   - Red and green light together for half a second.
   - Green blinks 1, 2 or 3 times to confirm the J3 setting.
   - Testing starts.

### Reading the LEDs

- **Green toggling steadily, red off:** passing. Each toggle is one complete pass.
- **Red blinking a code (N blinks, pause, repeat):** failed. Testing stops at the first failure.

| Red blinks | Failed test | Usually means |
|---|---|---|
| 1 | Reset state | Dead chip, empty socket, chip in backwards, or a /RESET fault |
| 2 | DDRA write/read-back | Data bus bit or register A fault |
| 3 | DDRB write/read-back | Data bus bit or register B fault |
| 4 | CRA write/read-back | Control register A fault |
| 5 | CRB write/read-back | Control register B fault |
| 6 | Port A out → Port B in | Bad PA output or PB input |
| 7 | Port B out → Port A in | Bad PB output or PA input |
| 8 | CA2 → CB1, flag never set | CA2 output or CB1 input fault |
| 9 | CB2 → CA1, flag never set | CB2 output or CA1 input fault |
| 10 | /IRQ pin went low while masked | IRQ mask logic fault |
| 11 | Responded while deselected | CS0, CS1 or /CS2 fault |
| 12 | CB1 flag set, /IRQB stayed high | /IRQB output fault |
| 13 | CB1 flag stuck or wouldn't clear | CB1 or flag logic fault |
| 14 | CA1 flag set, /IRQA stayed high | /IRQA output fault |
| 15 | CA1 flag stuck or wouldn't clear | CA1 or flag logic fault |

### Testing for counterfeits

A chip that passes as a 6821 but fails as a 68B21 is probably a slower part relabeled as faster. That's one of the most common fakes.

### Overnight soak

Leave a passing chip running at its marked speed grade. If green is still toggling in the morning, it ran thousands of full passes with no failures.

### Pass or fail: what a result means

Not every pinball or arcade board uses every part of the PIA. A chip that fails this tester may still work in one particular socket on one particular machine, because that position never uses the pin or feature that's bad.

This caught the designer out during development. A "known good" PIA that runs fine on a Baby Pac-Man Vidiot board kept failing here. Tracking down exactly which line was failing, and confirming that the Vidiot doesn't use it in that position, took a separate, more detailed diagnostic firmware. That diagnostic firmware isn't in this repository.

Nobody is going to open a chip and repair the silicon, so this tester gives a simple verdict: **the PIA either fully works, or it fails.** A chip that fails may still have a use in a known, limited position, but don't sell it or install it as a good part.

### ZIF contact: clean the pins before declaring a chip dead

The ZIF socket grips each IC leg on its **narrow edge**, so contact can be tenuous at best, especially on pulled chips with oxidized or dirty legs.

If a chip fails, **clean the pins, especially on the inside edge, and retest before declaring it dead.** A fiberglass pen or brass brush followed by isopropyl alcohol works well.

### Troubleshooting

- **A fail only counts if it repeats.** Clean the legs, reseat the chip, and test again. In our testing, chips that failed with codes 7 and 9 passed every test after their legs were cleaned. A fail that repeats the same code on clean legs means the chip is bad.
- **Code 1 on every chip:** check the chip's orientation, check the board has 5V (the blue LED is lit), and check J1.
- A **steady red blink about every 2 seconds** is code 1: one blink, then a pause.

---

## Hardware

- **MCU:** ATmega328P-AU, 20 MHz crystal, no bootloader. It's programmed through the 6-pin ISP header J2.
- **Socket:** 40-pin ZIF.
- **Loopback:** PA[n] ↔ PB[n] through 1k resistor arrays. CA2 → CB1 and CB2 → CA1 through 1k.
- **Pull-ups:** 3.3k on /IRQA and /IRQB.
- **Power:** USB-C, 5V only. The CC pins have 5.1k pulldowns.
- **J3:** a 10k/10k divider on ADC6 gives three jumper states (open, GND or +5V).

### MCU pin map

| ATmega328P | PIA signal | PIA pin |
|---|---|---|
| PD0–PD7 | D0–D7 | 33–26 |
| PB0 | E | 25 |
| PB1 | R/W | 21 |
| PB2 | RS0 | 36 |
| PB3 (MOSI) | RS1 | 35 |
| PB4 (MISO) | /CS2 | 23 |
| PB5 (SCK) | /RESET | 34 |
| PC0 | CS0 | 22 |
| PC1 | CS1 | 24 |
| PC2 | /IRQA | 38 |
| PC3 | /IRQB | 37 |
| PC4 / PC5 | Green / red LED | — |
| ADC6 | J3 speed select | — |

---

## Programming the firmware

> **Remove the PIA before programming.** The ISP lines are shared with RS1, /CS2 and /RESET.

You need a **USBasp** (or another AVR ISP programmer) and **avrdude**, or **AVRDUDESS** if you'd rather use a GUI on Windows. A ready-built hex is in `firmware/`.

**J2 pinout** (standard 6-pin AVR ISP; pin 1 is the square pad):

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | MISO | 2 | +5V |
| 3 | SCK | 4 | MOSI |
| 5 | /RESET | 6 | GND |

If your USBasp has a 10-pin cable, use a 10-to-6 adapter, or wire these 10-pin header pins to J2: 9 → 1, 2 → 2, 7 → 3, 1 → 4, 5 → 5, 4 → 6.

**Step 1: fuses** (20 MHz full-swing crystal, no clock divide, brown-out at 4.3 V). A new chip runs at 1 MHz, so use a slow ISP clock: fit the USBasp's slow-clock jumper, or use `-B 32`.

```
avrdude -c usbasp -p m328p -B 32 -U lfuse:w:0xF7:m -U hfuse:w:0xD9:m -U efuse:w:0xFC:m
```

**Step 2: flash.**

```
avrdude -c usbasp -p m328p -U flash:w:firmware/PIA_Tester_V3_rev_c.hex:i
```

Notes:
- avrdude 8.x requires the `0x` prefix on fuse values.
- `cannot set sck period` on cheap USBasp clones is harmless. It just means the programmer's firmware ignores `-B`, so use the slow-clock jumper instead.
- On Windows, install the USBasp driver with **Zadig**, choosing libusbK or libusb-win32.

**To build from source:**

```
cd firmware
make            # needs avr-gcc and avr-libc
make fuses
make flash
```

---

## Design note: the 6821 needs E running while deselected

The 6821 isn't fully static. Its CA1/CB1 edge detection and interrupt flags only update across **E cycles during which the chip isn't selected**. The datasheet's interrupt timing figure notes that it "assumes part was deselected during any previous E pulse".

On a real 6800- or 6809-family board, E runs continuously at about 1 MHz and the PIA is deselected for almost every cycle, so this never comes up. A microcontroller that only pulses E when it accesses the chip will find the interrupt flags never set, and every chip will appear to fail its control-line tests. Firmware revision c fixes this by sending free-running E pulses with the chip deselected between accesses and after every control-line edge.

If you're bit-banging a 6821 from an Arduino, STM32 or similar and CA1/CB1 "don't work", this is probably why.

---

## Revision history

| Rev | Change |
|---|---|
| a | Initial release |
| b | E kept running during the control-line tests; added failure codes 12–15 |
| c | Idle E pulses sent with the PIA deselected; E free-running between passes. Fixes false code 8/9 failures. |

## License

The firmware is MIT licensed: see `LICENSE`. **No warranty.** Use at your own risk. The authors aren't responsible for damage to chips, boards or equipment.
