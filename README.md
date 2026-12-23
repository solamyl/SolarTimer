# SolarTimer
Timer switch that turns night lights (like street lamps or decorative lighting) on/off
depending on sunset/sunrise at actual geo position. With GPS and RTC.

## Hardware used
* Arduino Nano
* GPS module NEO-6M
* RTC module DS3231 with EEPROM AT24C32
* LCD display 20x4 LCD2004A
* 1-channel 5V relay module
* power supply Mean Well IRM-10-5 (230 V AC → 5 V DC, 2 A)
* 3 pushbuttons, 10k resistor, wires, etc.

## Libraries used
* TinyGPSPlus
* SoftwareSerial
* uRTCLib
* AT24C
* LCDI2C_Multilingual
* Mini_Button

## Wiring diagram
![Wiring diagram](docs/wiring_diagram.svg)

* Relay: D12, active LOW (LOW = lights on)
* Buttons SEL / + / −: D9 / D8 / D7 to GND (internal pull-ups)
* GPS: D4 = RX (from GPS TX), D3 = TX (to GPS RX), SoftwareSerial 9600 Bd, powered from 3V3
* I²C (A4 = SDA, A5 = SCL): LCD at 0x27, RTC at 0x68; 10k pull-up on SDA
* USB-powered variant: without the power supply, modules are fed from the Nano 5V pin

Source: [docs/wiring_diagram.py](docs/wiring_diagram.py) (`py wiring_diagram.py wiring_diagram.svg`),
original hand drawings: [docs/wiring_diagram-hand.jpg](docs/wiring_diagram-hand.jpg),
[docs/wiring_diagram-usb_powered-hand.jpg](docs/wiring_diagram-usb_powered-hand.jpg).

## Front panel label
![Front panel label](docs/front_panel_label.png)

Printable label (in Czech) for the enclosure: 107 × 82 mm, 600 dpi, pure black & white.
Print at 100 % (actual size). The bottom corners are left empty on purpose.

Source: [docs/front_panel_label.py](docs/front_panel_label.py)
(`py front_panel_label.py front_panel_label.png --dpi 600 --bw`, needs Pillow and Windows Arial fonts).

## User's manual
TODO TOO

## Known issues & planned changes

### Freeze after switching the lights off (2026-12)
Installed in the street-lighting switchboard: the relay switches 230 V into the coil of a contactor,
which switches the lamps of the whole street. After a few days the timer froze right after a switch-off:
lamps went off, display stayed at "vypnutí za 1 sec", no button worked, not even the SEL 3 s reset.

Most likely cause: interference spike when the relay breaks the contactor coil current (inductive load,
kV spike + arc on the relay contacts) → I²C bus gets confused (typically a slave holds SDA low) →
AVR `Wire` waits forever, because its timeout is disabled by default
(`twi_timeout_us = 0` in framework-arduino-avr 5.2.0) → `loop()` stops, so buttons and the SEL reset stop too.

**Plan: first test the current code on a test setup, then make the changes below.**

Hardware:
- [ ] RC snubber directly on the contactor coil terminals A1–A2: 100 Ω / 0.5–1 W + 100 nF X2 275 V~
      (220–470 nF for a big contactor), or the contactor manufacturer's RC module; optionally varistor 275 V~.
      See [docs/contactor_rc_snubber.svg](docs/contactor_rc_snubber.svg)
      (source [py](docs/contactor_rc_snubber.py)).
- [ ] I²C pull-ups 4.7k on both SDA and SCL (now only 10k on SDA).
- [ ] 25 cm cables to the front panel: twist SDA with GND and SCL with VCC (or use UTP cable),
      100 nF between VCC and GND at the display, route them away from 230 V wires.
- [ ] Optional: 100 nF from button inputs D7/D8/D9 to GND; ferrite rings on display/GPS cables.
- Metal shielding is not a priority (interference comes mainly over wires, the relay is inside the box).

Software:
- Flash budget: build 2026-12-23 uses 29654 / 30720 B flash (96.5 %), RAM 1649 / 2048 B (80.5 %) —
  only ~1 KB left for the changes below. If needed, free space first (PlatformIO Home → Project Inspect;
  candidates: LCDI2C_Multilingual char tables, debug `Serial.print` strings).
- [ ] `Wire.setWireTimeout(25000, true)` after I²C init, so a confused bus can't block forever.
- [ ] Own function `i2cBusClear()` (not part of AVR Wire): `Wire.end()`, then up to 9 clocks on SCL (A5)
      until the slave releases SDA (A4), then STOP, then `Wire.begin()` + timeout again.
      Lines are only pulled LOW or released (INPUT_PULLUP), never driven HIGH.
      Call it at startup (DS3231 is battery-backed and may keep holding SDA through an Arduino reset)
      and after a timeout.
- [ ] After a timeout (`Wire.getWireTimeoutFlag()`): bus clear, re-init LCD (4-bit nibble sync may be lost),
      `Wire.clearWireTimeoutFlag()`, ignore the RTC values of that cycle (don't decide about the relay on bad data).
- [ ] Watchdog during run: `wdt_enable(WDTO_8S)` in `setup()`, `wdt_reset()` in `loop()`
      (nano_new = Optiboot handles WDT reset fine).
- [ ] Record the reset cause: Optiboot 4.4 (nano_new) reads and clears MCUSR and doesn't pass it to the sketch,
      so the sketch can't see WDRF. Use WDT "interrupt + reset" mode: in the WDT ISR write to internal EEPROM
      (the ATmega328P's own 1 KB EEPROM via `<avr/eeprom.h>` — independent of I²C; currently unused,
      config lives in the external AT24C32 at 0x57; use `eeprom_update_*`, only on reset, never in `loop()`)
      "watchdog", a counter and the current program phase (variable updated in `loop()`: RTC read, LCD write, GPS…),
      so it shows *where* it hung. Show it on the display / serial after restart.
      (Simpler alternative: `.noinit` RAM marker — survives WDT/soft reset, not power loss.)
- [ ] After a (watchdog) restart at night, switch the lights on immediately instead of waiting
      for the switch delay (`initSwitch()` sets the relay OFF and the delay countdown starts).

### Memory savings (needed before the fixes above)
Analysis of `firmware.elf` 2026-12-23 (avr-size / avr-nm): flash 29654 / 30720 B, RAM 1649 / 2048 B
(`.data` 770 B, `.bss` 879 B).

- [ ] **Switchable debug output** (biggest flash saving, est. 2–3 KB): 217 `Serial.print*` calls.
      Wrap them in macros that compile to nothing without `DEBUG_SERIAL`:
      ```cpp
      #ifdef DEBUG_SERIAL
        #define DBG(x)   Serial.print(x)
        #define DBGLN(x) Serial.println(x)
      #else
        #define DBG(x)
        #define DBGLN(x)
      #endif
      ```
      Two envs in `platformio.ini`: `nano_debug` (`build_flags = -D DEBUG_SERIAL`) for the test setup,
      `nano_new` without debug output for the real device (USB upload still works — that's the bootloader).
      Optionally per-module switches (`DEBUG_GPS`, `DEBUG_SWITCH`, `DEBUG_RTC`, …) to turn off
      debug output of parts that are already debugged.
- [ ] **Strings out of RAM** (est. ~550 B RAM): string literals are copied to RAM on AVR; none of the
      116 literal `Serial.print("...")` uses `F()` → use `Serial.print(F("..."))`.
      Display texts (`"ZAPNUTI ZA"`, `"[RESET]"`, menu texts…) → `PROGMEM` + a `_P` variant of `printString`.
- [ ] **Smaller Serial buffers** (~100 B RAM): `Serial` object = 157 B incl. 2 × 64 B buffers →
      `build_flags = -D SERIAL_TX_BUFFER_SIZE=32 -D SERIAL_RX_BUFFER_SIZE=16`.
      Keep SoftwareSerial 64 B RX buffer (GPS NMEA at 9600 Bd) and the I²C 32 B buffers (AT24C32 writes).
- [ ] Only if still short: replace LCDI2C_Multilingual (UTF-8 support: `getCharacter` 600 B, `println` 534 B…,
      est. ~1 KB flash) by a plain I²C LCD library — display texts are ASCII only and the code uses just
      `init`, `backlight/noBacklight`, `home`, `setCursor`, `println`.
- Float math (`calcSunriseSunset`, SolarCalculator, `printFloat`, `fmod`) is needed, little to save there.