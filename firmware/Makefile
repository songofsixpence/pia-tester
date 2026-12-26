# PIA Tester V3 firmware (ATmega328P @ 20 MHz)
# make            build pia_tester.hex
# make fuses      set fuses (USBasp; fit the programmer's slow-clock jumper on a new chip)
# make flash      program the hex
MCU     = atmega328p
PROG    = usbasp
CFLAGS  = -mmcu=$(MCU) -Os -Wall -Wextra

all: pia_tester.hex

pia_tester.elf: pia_tester.c
	avr-gcc $(CFLAGS) -o $@ $<
	avr-size $@

pia_tester.hex: pia_tester.elf
	avr-objcopy -O ihex -R .eeprom $< $@

fuses:
	avrdude -c $(PROG) -p m328p -B 32 -U lfuse:w:0xF7:m -U hfuse:w:0xD9:m -U efuse:w:0xFC:m

flash: pia_tester.hex
	avrdude -c $(PROG) -p m328p -U flash:w:pia_tester.hex:i

clean:
	rm -f pia_tester.elf pia_tester.hex
