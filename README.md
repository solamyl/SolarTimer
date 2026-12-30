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
* 3 pushbuttons, 2× 4k7 resistor (I²C pull-ups), wires, etc.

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
* I²C (A4 = SDA, A5 = SCL): LCD at 0x27, RTC at 0x68 + EEPROM AT24C32 at 0x57 (same module); 4k7 pull-ups on SDA and SCL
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

## Tools
Small test sketches in [tools/](tools/), each a separate PlatformIO project (same board `nano_new`,
same wiring). Upload the tool, use it with the serial monitor at 115200 Bd, then upload SolarTimer again:
`pio run -d tools/<name> -t upload` and `pio device monitor -d tools/<name>`.
* [gps_passthrough](tools/gps_passthrough/) — copies the raw NMEA sentences from the GPS to the serial monitor;
  at start temporarily turns off the sentences SolarTimer doesn't use (key `s` toggles minimal / all), shows the data rate in B/s;
  `c` / `r` = cold / hot start + HW reset of the module (to test the GPS reset and how fast a fix comes back),
  `h` = help.
* [eeprom_config](tools/eeprom_config/) — shows the config and the persistent statistics stored in the EEPROM
  (struct member names with the stored values, converted value in parentheses, CRC) and changes them for testing.
  Config: `r` = read, `x` = invalidate (wrong CRC → SolarTimer resets the config to defaults at the next start),
  `c` = write the correct CRC for the stored values, `d` = write the clean default config,
  `z` = zero all values (CRC 0 → invalid), `p` = fake position 50° N, 15° E with HDOP 99.99 and a correct CRC, the rest
  stays as stored (round numbers = recognizably set by hand; the first real GPS fix replaces it).
  Statistics: `s` = read, `i` = invalidate (wrong CRC → SolarTimer starts counting from zero), `f` = write the correct
  CRC for the stored values, `k` = clear (all counters 0, correct CRC). `h` = list of the keys.
  The first start of SolarTimer after the tool is counted too (usually as a cold start).
* [stress_test](tools/stress_test/) — relay/contactor stress test (2026-12-27): switches the relay (contactor
  coil) every 0.1–5 s (keys `1`–`6`, `p` pause) and meanwhile reads I²C all the time (RTC time + BCD/jump check,
  optional write/read-back of the unused RTC alarm 2 registers — off by default, key `w`, a corrupted write can
  spoil the RTC date — EEPROM bytes 0–63 read-only vs the first read, LCD ping
  + stats on the LCD) and the GPS (RMC + GGA like SolarTimer, key `g` = all sentences; checksum, garbage, cut
  sentences; an RX buffer `OVERFLOW` is an error too — SolarTimer reads the GPS and writes the LCD the same way — but
  counted separately, its cause is slow polling (`maxGap` = longest time between buffer reads), not interference;
  with all sentences on, overflows are expected: the SoftwareSerial interrupt takes most of the CPU during the burst). Counts timeouts /
  NACKs / bad data, errors within 300 ms after a relay edge separately ("near"), clears the bus when SDA is held
  low; key `l` re-inits the LCD (a garbled display that gets fine again = the LCD lost 4-bit sync); key `t` turns the I²C timeout off (= like SolarTimer now, a hung bus freezes it, LED D13 stops blinking).
  Prints the number of resets since power-on (also `rst` on the LCD; the reset cause can't be read, Optiboot 4.4
  clears it). Default env `nano_new`;
  an optional 2 s watchdog (off by default, so a freeze stays visible — LED D13 stops; uncomment `build_flags = -D USE_WATCHDOG`
  in its `platformio.ini`, only for `nano_new`); `-e nano_old` for a board with the old bootloader (never a watchdog: it loops
  after a watchdog reset).

## Datasheets & references
Local copies in [docs/](docs/), originals on the web:
* [DS3231.pdf](docs/DS3231.pdf) — RTC DS3231, Maxim/Analog Devices 19-5170 Rev 10 (3/2015)
  ([web](https://www.analog.com/media/en/technical-documentation/data-sheets/DS3231.pdf))
* [AT24C32.pdf](docs/AT24C32.pdf) — I²C EEPROM AT24C32 on the RTC module (0x57), Atmel doc0336
  ([web](https://ww1.microchip.com/downloads/en/DeviceDoc/doc0336.pdf))
* [UM10204.pdf](docs/UM10204.pdf) — NXP *I2C-bus specification and user manual*, Rev. 7.0 (10/2021)
  ([web](https://www.nxp.com/docs/en/user-guide/UM10204.pdf)). Chapters relevant to this project:
  * 3.1.4 START and STOP conditions — noise on SDA while SCL is high looks like a false START/STOP
  * 3.1.6 Acknowledge (ACK) — slaves drive SDA too (why SDA is the more sensitive line)
  * 3.1.16 Bus clear — the 9-clock procedure used by the planned `i2cBusClear()`
  * 4.2.2 Time-out feature (SMBus) — plain I²C has no timeout; SMBus adds 25–35 ms
  * 6.1 Electrical specifications — Standard-mode: max. 400 pF bus capacitance, rise time ≤ 1000 ns, 3 mA sink
  * 7.1 Pull-up resistor sizing — min./max. pull-up from supply voltage and bus capacitance
  * 7.2 Operating above the maximum allowable bus capacitance, 7.2.3 Bus buffers — for longer cables
* [NEO-6M.pdf](docs/NEO-6M.pdf) — GPS u-blox NEO-6 series data sheet, GPS.G6-HW-09005 (12/2011)
  ([web](https://content.u-blox.com/sites/default/files/products/documents/NEO-6_DataSheet_%28GPS.G6-HW-09005%29.pdf)).
  Relevant: Configuration → Default settings (9600 Bd, default NMEA output), Electrical specifications.
  NMEA sentences are not in the data sheet, see the protocol specification below.
* [NEO-6M_protocol.pdf](docs/NEO-6M_protocol.pdf) — u-blox 6 *Receiver Description including Protocol Specification*,
  GPS.G6-SW-10018-F, 210 pages
  ([web](https://content.u-blox.com/sites/default/files/products/documents/u-blox6_ReceiverDescrProtSpec_%28GPS.G6-SW-10018%29_Public.pdf)).
  Chapters relevant to this project:
  * 2.3 Navigation Output Filters — when a position is marked valid (PDOP / accuracy masks)
  * 6 NMEA Protocol Configuration — invalid positions are not reported by default
  * 18 Position Fix Flags in NMEA Mode — RMC status A/V vs. GGA quality 0/1/2/6 per receiver state
  * 19 NMEA Messages Overview, 20.3 GGA, 20.10 RMC — sentence fields and formats (`ddmm.mmmm`)
  * 21.11 UBX,40 — `$PUBX,40` set NMEA message output rate (used by `tools/gps_passthrough`)
  * 31.2 CFG-CFG — clear/save/load configuration (permanent save — deliberately not used)
  * A.3 Navigation Settings (UBX-CFG-NAV5) — defaults (PDOP mask, accuracy mask, DR timeout)
  * The NMEA 0183 standard itself is not freely available (sold by NMEA); the u-blox spec is enough.
* SMBus specification: [smbus.org/specs](http://smbus.org/specs/)
* Other docs: [DCF77.pdf](docs/DCF77.pdf), [MAS6181B datasheet.pdf](docs/MAS6181B%20datasheet.pdf),
  [AM receiver DAEV6180B1COB.pdf](docs/AM%20receiver%20DAEV6180B1COB.pdf)

## User's manual

### Buttons and screens
- The backlight goes off 60 s after the last key press and the display returns to the home screen. With the
  backlight off, the first press only lights it up.
- **SEL** = next screen, **+ / −** = change the value on the settings screens (saved to the EEPROM at once).
- **SEL held 3 s** = reset, see the end of the [next section](#how-the-time-and-position-are-updated).
- 5 minutes before a switching, line 1 of every screen shows a countdown `ZAPNUTI ZA  123 sec` /
  `VYPNUTI ZA  123 sec` and the backlight comes on.

Screens in the order of SEL (the code is the internal number in `screenSequence`, `display.cpp`):

| Code | Screen | Lines |
|---|---|---|
| 0x10 | home (default) | date and time · `slunce -2.5 stupne` = sun altitude for switching, **+ / −** by 0.1° · `zapad 16:05-07:58` = official sunset – sunrise · `sviceni 16:20-07:43` = lights ON – OFF |
| 0x11 | home, switch delay (only with `FEATURE_SWITCH_DELAY`) | as 0x10, line 2 `zpozdeni 30 sec`, **+ / −** by 10 s (0–990 s), see [Switch delay](#switch-delay) |
| 0x20 | GPS | `GPS 98%  7 satelitu` = signal quality and satellites · `gps:` current position · `mem:` stored position · `rtc sync pred 5 min` = last clock setting from GPS |
| 0x30 | diagnostics – tests | `GPS pozice/cas` · `RTC hodinky` · `EEPROM config` · `RTC baterie` — each `OK` / `FAIL` |
| 0x31 | diagnostics – since restart | `reset pred` = time since the last start · `I2C timeouty` · `GPS vadna data` · `GPS resety` |
| 0x32 | diagnostics – totals | `beh celkem` = total running time · `studene starty` · `teple starty` · `resety od zap.` |
| 0x40 | info | version, build date, contact |

**Diagnostic tests (0x30):**
- `GPS pozice/cas` — the GPS sends data (fresh GGA, ≥ 100 chars per 10 s, not more failed than passed checksums).
  FAIL also in the first ~10 s after a start.
- `RTC hodinky` — the clock answers over I²C and its date is valid.
- `EEPROM config` — the EEPROM answers and the stored config matches the one in RAM (read only, no wear).
- `RTC baterie` — FAIL when at the last power-up the clock had stopped during the power cut (battery dead or
  missing; the time is then unknown until the first GPS fix), or when the battery mode of the clock is off.
  The result is kept over restarts and evaluated again at the next power-up (e.g. after a battery change).
  A weak battery is not found while the device runs on mains — only after a power cut.

**Counters (0x31, 0x32):**
- `I2C timeouty` — stuck I²C transfers since the start (each one ended after 25 ms, the bus was cleared and the
  display re-initialized); should be 0, more means interference, see [I2C robustness](#3-i2c-robustness).
- `GPS vadna data` — corrupted NMEA sentences since the start: a wrong checksum, or it passed but RMC and GGA of the
  same second don't match (each sentence counted once, never both). A few are normal, a fast growing number =
  a wiring or interference problem.
- `GPS resety` — GPS module resets since the start (done when no valid sentence came for 60 s); should be 0, more
  means a hung module or a broken GPS line (if it keeps growing, check the wiring, then power-cycle the device).
- `beh celkem` — total running time over all starts (saved once an hour, a power cut loses max. the last hour).
- `studene starty` — starts after a power-up (power cut); `teple starty` — starts without a power cut (watchdog,
  reset procedure, reset button, program upload); all starts = the sum of both. `resety od zap.` — warm starts
  since the last power-up (a subset of `teple starty`).
- The totals are in the EEPROM and survive power cuts and the reset procedure; values above 32767 are shown
  as 32767.

### How the time and position are updated
The timer needs two things for the switch times: the **time** (kept by the RTC clock, in UTC) and the
**position** (latitude/longitude, stored in the EEPROM). Both come from the GPS automatically — nothing has
to be set by hand. Everything below is checked once per second.

**GPS signal quality.** The GPS reports HDOP (how good the satellite geometry is; lower = better). The GPS screen
shows it as a percentage (`199/HDOP − 1`, max 100 %) and the number of satellites:
`--%` / `--` = no data from the GPS module (wiring, power), `0%  0 satelitu` = the module works but sees no
satellite (antenna, position, cold start — can take 15–30 min indoors). Without a fresh fix the `gps:` line shows
dashes; `mem:` is the stored position (dashes = none stored yet).

**Time (RTC).** The clock is set from GPS only with a fresh verified fix (RMC and GGA sentences of the same second
agree, received within the last second; the position is stored only from such a fix too):

| GPS signal | GPS screen | the clock is set |
|---|---|---|
| best HDOP ever (better than the one stored with the position) | — | immediately |
| HDOP < 2 | ≥ 98 % | every hour |
| HDOP 2–5 | 38–98 % | after a restart, then every 7 days — only if it differs by ≥ 3 s |
| HDOP 5–80 | 1–38 % | the same as HDOP 2–5 (the time of a verified fix is accurate anyway), and when the clock is not set at all (year 2000) |
| HDOP > 80, no fix | 0 % | never |

The RTC (DS3231) itself drifts at most ~1 min per year, so a resync once in a while is enough; setting it doesn't
wear anything. The GPS screen line `rtc sync pred` shows how long ago the clock was last checked against GPS
(`--` = not since the restart).

**Position.** Stored into the EEPROM together with its HDOP:
- when the signal is better than ever before (lower HDOP than the stored one),
- after a restart with HDOP < 5 (the first good fix),
- when no position is stored yet, already with HDOP < 50.

Otherwise it is not overwritten by worse data (after a restart at most once, and only with a good signal). Each store writes the EEPROM
(16 B config, ~1 million writes) — in practice a few times after installation, then rarely.
After a new time or position the switch times are recalculated right away; otherwise once per hour and at solar noon.

**Without GPS** the timer keeps working from the RTC and the stored position (the RTC has its own battery).
It cannot switch only when the clock was never set (year 2000) or no position is stored — after a reset
it waits for the first GPS fix.

**Reset** (SEL held 3 s): resets the settings (sun altitude, delay), forgets the position and clears the clock,
then restarts — the time is then taken from the first verified GPS fix (HDOP < 80), the position with HDOP < 50.

## Implementation notes
Things already done that are worth knowing when changing the code later.

### Source files (`src/`)
Rule (2026-12-29): the important global objects and app-wide data are defined in `main.cpp`, the modules keep only
their internal state. All declarations are in `globals.h` (one section per file), the EEPROM structs in `eeprom.h`.

| File | Contents |
|---|---|
| `main.cpp` | `setup()`, `loop()`; global objects: `gps`, `gpsSerial`, `rtc`, `eeprom`, `lcd`, buttons, `config`, `stats`, `uptimeSecs` |
| `gps.cpp` | GPS only: `gpsPoll()`, `gpsMinimalSentences()`, `gpsRmcGgaMatch()` (after each sentence: RMC × GGA agree), `gpsUpdate()` (once per second: fresh flags, when to resync the RTC, storing the position), `gpsTest()`, reception statistics |
| `rtc.cpp` | DS3231: `rtcInit()`, `rtcReset()`, `rtcSet()` (write + read-back check), `rtcCurrentTime()`, `rtcTest()`, `rtcBatteryTest()`; UTC → local time (`localDateTime()`, `isDST_EU()`, `TZ_offset`/`DST_offset`) |
| `switch.cpp` | switch times from the sun (`calculateSwitchTimes()`, `sunEvent()`, sunset/sunrise and switch times) + the relay (`checkSwitch()`, switch delay, `timeToSwitch()`) |
| `eeprom.cpp` | EEPROM load/save with CRC, statistics (`statsStart()`, `statsUpdate()`), `.noinit` start counters + `rtcBatteryFailed` |
| `display.cpp`, `buttons.cpp`, `print.cpp`, `i2c.cpp` | screens, buttons, number/date formatting, I²C timeout handling |

Reorganized 2026-12-29 (until then the RTC code was spread over `main.cpp`, `gps.cpp` and `buttons.cpp`, the sun
calculation was in `gps.cpp`); flash +4 B, RAM unchanged.

### Compile-time features
Optional parts of the program are switched by a `#define` in the features section at the top of `src/globals.h`
(comment out = off, uncomment = on); each switch has a comment with its consequences there. Keep them in that one
place — setting them per env in `platformio.ini` (`build_flags = ${env.build_flags} -D FEATURE_…`) would work but
isn't used. Exception: options of the Arduino core (e.g. `SERIAL_TX_BUFFER_SIZE`) must be in `build_flags`,
the core is compiled separately and never sees the project headers.

| Switch | Default | What it does | Saving when off |
|---|---|---|---|
| `FEATURE_LCD_UTF8` | off | UTF-8 LCD output (see [LCD output without UTF-8](#lcd-output-without-utf-8)) | 1538 B flash, 18 B RAM |
| `FEATURE_SWITCH_DELAY` | off | switch delay ZPOŽDĚNÍ (see [Switch delay](#switch-delay)) | 520 B flash, 15 B RAM |
| `FEATURE_LCD_INIT_REIMPLEMENTATION` | on | own fast LCD re-init (~11 ms, no blink) instead of the library `lcd.init()` (`delay(1000)` inside → the program stands ~1.1 s); written for the PCF8574 backpack wiring P0=RS, P1=RW, P2=E, P3=BL, P4–7=data | ~100 B flash |
| `FEATURE_WATCHDOG` | on | hardware watchdog 8 s, **only env `nano_new`** (Optiboot; the old bootloader loops after a watchdog reset) | ~50 B flash |

### Build options
- **`-mcall-prologues`** (2026-12-25: 29502 → 28712 B, **−790 B flash**, RAM unchanged, no code change):
  `build_flags = -mcall-prologues` in `platformio.ini` `[env]` (Arduino IDE would need `platform.local.txt`,
  not set up). Functions that save many registers call the shared `__prologue_saves__` /
  `__epilogue_restores__` (libgcc, already linked by the libraries) instead of inline 18× `push` / 18× `pop`.
  Cost: a few cycles per call — irrelevant here. Also removes most of the cost of an early `return`
  (e.g. the `isnan()` check in `printFloat`: each exit had its own 18× `pop` because `return printString(…)` is a
  tail call = `jmp`, the normal exit is `ret`; not a jump-distance problem — `rjmp` reaches ±4 KB).
  `-fno-optimize-sibling-calls` was worse (+14 B).
- An env with its own `build_flags` must start with `${env.build_flags}`, otherwise it drops `-mcall-prologues`.

### LCD output without UTF-8
Memory saving (2026-12-25): **−1538 B flash, −18 B RAM**. All display lines are ASCII padded to 20 chars, yet the
18× `lcd.println(buf)` in `display.cpp` went through `LCDI2C_UTF8::println` (UTF-8 decoding, word wrap).
- Now `display.cpp` writes the lines through two helpers: `lcdHome()` (row = 0) and `lcdLine(buf)` =
  `lcd.setCursor(0, row++)` + 20× `lcd.write(c)` (pads with spaces after the string end).
  The cursor is set for every row — rows of the 20×4 display are not consecutive in DDRAM;
  `Print::write(buf, len)` is hidden in `LCDI2C` → write per char.
- `lcd` is the plain `LCDI2C` base class (typedef `LcdDisplay` in `globals.h`), not `LCDI2C_Generic`: through the
  vtable `LCDI2C_Generic` links `LCDI2C_UTF8::getCharacter` (522 B), `nextWordLength` (138 B) and
  `GenericROMLetters` (48 B) even if they are never called. `LCDI2C` is the original LiquidCrystal_I2C renamed —
  replacing the library by a plain I²C LCD library would save nothing more.
- Tested on the real display 2026-12-25 (UTF-8 and switch delay off): all screens show correctly.
- Display texts must stay plain ASCII. A special character can be written by its code in the HD44780 character ROM
  (e.g. `°` = `0xDF` in the common A00 ROM — not verified on this display).
- Line building (2026-12-26, −70 B): each line starts with `blankLine(buf)` (`memset` 20 spaces + `'\0'`, was
  `buf[0] = '\0'; fillUpToN(buf, 20);` 18×), then the print functions write at fixed positions (`terminate=false`),
  the gaps stay spaces. The prefill is needed (gaps between fields, `buf` is an uninitialized stack array);
  truncating to 20 before `lcdLine()` is not (6× `fillUpToN(buf, 20); //for sure` removed): `lcdLine()` shows max.
  20 chars, the UTF-8 variant has `lcd.setAutoNewLine(false)` (in its `lcdHome()`) — the library drops chars beyond
  the 20th column instead of continuing on the next row (truncating bytes would be wrong there anyway: a letter
  with diacritics is 2 bytes in UTF-8).
- Display size in constants (2026-12-26, `globals.h` next to `LcdDisplay`): `LCD_COLS` = 20, `LCD_ROWS` = 4,
  `LCD_BUF_SIZE` = 32 (line buffer: a line + `'\0'` + margin for a value longer than its field, `static_assert`).
  Used by `lcd(0x27, LCD_COLS, LCD_ROWS)` in `main.cpp` and the line helpers in `display.cpp` (`blankLine`,
  `lcdLine`, shadow buffer, row wrap `(lcdRow + 1u) % LCD_ROWS` — unsigned, so it compiles to a mask like the
  old `& 3`; a signed `% 4` cost +12 B). The screen layouts (fixed positions) are still made for 20×4.
- Switch `FEATURE_LCD_UTF8` brings the UTF-8 output back (only for texts with diacritics; they would also need a
  matching language class of LCDI2C_Multilingual and custom characters on the HD44780 — more flash).

  | Variant | Flash | RAM |
  |---|---|---|
  | `FEATURE_LCD_UTF8` on (= code before 2026-12-25) | 28666 B | 1645 B |
  | off, `lcd` still `LCDI2C_Generic` | 28168 B (−498 B) | 1646 B |
  | **off, `lcd` = `LCDI2C`** (default) | **27128 B (−1538 B)** | **1627 B (−18 B)** |

### LCD shadow buffer (`display.cpp`)
2026-12-26 (+104 B flash, +81 B RAM): `lcdLine()` keeps a copy of the display content (`lcdShadow[4][20]`) and writes
only the chars that differ; the cursor is set only at the start of each run of changed chars (it moves on by itself
after a write). Why: the LCD library sends every char as 6 separate I²C transfers (`send` → 2× `write4bits`, each
expander write + enable pulse) ≈ 1.6 ms, so a full redraw of 80 chars took ~130 ms (measured; up to ~300–350 ms
when it overlapped the GPS data burst — the SoftwareSerial RX interrupt takes ~1 ms per received char).
A normal second changes only a few digits → `display()` a few ms, ~95 % less I²C traffic (fewer chances for a spike
to hit a transfer), buttons polled almost continuously. A screen change still redraws (almost) everything.
- `'\0'` in the shadow = unknown → always written: zero-initialized at start (`lcd.init()` in `setup()` is before
  the first draw), and every ~60 redraws (~1 min) `lcdHome()` clears it → full redraw repairs a char garbled e.g. by
  a spike on the bus.
- All screen lines are redrawn every second (2026-12-26, −40 B): the screens return after the first line only if
  `lcdFullRedraw()` is false — `true` with the shadow buffer (the checks are optimized away), `refreshScreen` with
  `FEATURE_LCD_UTF8` (no shadow there, every line is sent whole, so lines 2–4 only on a full refresh as before).
  Before, everything after the first line stood still until a key press / config change / re-calc
  (e.g. "doba behu", "serizeni pred", the stored position). The diagnostic screen now runs `rtcTest()` (I²C read)
  and `eepromTest()` (read only, see [EEPROM](#eeprom-config-storage)) every second.
- Tested on the real display 2026-12-26: all screens and switching between them draw correctly, the per-second
  lines run; `display()` 1–4 ms on a normal second (Serial log).
- Only `lcdLine()` may write to the display, otherwise the shadow wouldn't match (backlight on/off is fine — it
  doesn't change the content). Not for `FEATURE_LCD_UTF8` (the library writes whole lines).
- The LCD library itself has no such buffer (`LCDI2C_Multilingual` 2.1.0: `write()` goes straight to I²C; only
  `cgramLetters[8]` caches custom chars in CGRAM; its demo "scrolling" is paging: `print(text, pause)` waits and
  `clear()`s; `scrollDisplayLeft/Right` is the HD44780 hardware shift of its 40-char DDRAM window).

### Number formatting (`print.cpp`)
One formatter for all number output (2026-12-25: **−214 B flash, −12 B RAM**, 26628 → 26414 B):
- `printPadded()` — the common tail (right-align to `reserve`, copy, terminate) of `printFixed`, `printString` and
  `printDelay` (it was repeated 4×).
- `printFixed(buf, long value, decimals, …)` prints `value / 10^decimals` — one digit loop filling the buffer from the
  end (no reversing), inserts the decimal point after `decimals` digits, always at least `0` before it.
  `printInt` is a one-line wrapper; "×10" integers are printed directly without float (sun altitude:
  `printFixed(buf, config.switchSunAltitude_x10, 1, …)`).
- `printFloat` splits off the integer part, scales only the fraction by 10^precision (exact subtraction, the fraction
  < 1 keeps full float precision), rounds half up and calls `printFixed`. Scaling the whole value instead
  (e.g. 96.888046 × 10000 ≈ 968880, float32 step 0.0625 there) put the last digit off by one in ~4 % of lat/lon
  values — don't "simplify" it back. Checked against the old code (float32 emulation): ints (whole int16 range) and
  sun altitude identical; lat/lon now round correctly more often (wrong vs exact decimal rounding: old 529,
  new 12 of 40 000 random values — only near-exact halves, ±1 in the 4th decimal ≈ 11 m); `-0.0000` → `0.0000`.
- `printDelay` — table of units in flash (`86400/3600/60/1` + `"dnihodminsec"`) instead of 4 branches;
  output identical (checked 0–200 000 s).
- `printDate` / `printTime` share `put2()` (2 digits with leading zero).
- Tested on the real display 2026-12-26: all screens correct (lat/lon, sun altitude, "serizeni pred", "doba behu").

### Sun event calculation (`switch.cpp`)
`calculateSwitchTimes()` refactored 2026-12-26: **−1210 B flash**, RAM unchanged, 26414 → 25204 B
(the review estimate was 400–600 B; LTO had inlined the whole function into `main` with 4 call sites of
`calcSunriseSunset` — 9 parameters each, floats passed by copying — 2 mirrored NaN blocks and 6
`hoursToDateTime` calls with year/month/day splitting).
- `sunEvent(day, what, altitude)` — `what` = 0 solar noon (transit), 1 sunrise, 2 sunset, 3 solar midnight
  after the noon (noon + 12 h); one `calcSunriseSunset` call, returns UTC. NaN (the sun doesn't reach the
  altitude, polar areas) → fallback; `altitude > SUNRISESET_STD_ALTITUDE` is the same as the old
  `switchSunAltitude_x10 > 0`:
  - higher altitude → solar noon: ON today's noon, OFF tomorrow's noon = all day ON;
  - lower altitude → ON = the solar midnight after `swOnDay`'s noon, OFF (sunrise) = the solar midnight of the
    previous day, i.e. also of `swOnDay` (recursive `sunEvent(day − 1 day, 3, …)`) → exactly the same second,
    empty interval = all day OFF. Fixed 2026-12-26 (+82 B): before, OFF = noon(`swOffDay`) − 12 h, which differs by
    the daily shift of solar noon; when noon moves later (end of December ~+30 s/day, end of June ~+13 s/day) the
    relay switched on for those seconds at midnight (at 50° N in June with settings below ~−16°).
  The KNOWN BUG comment (wrong for real polar day/night) moved there.
- `calculateSwitchTimes()`: `swOnDay` = today's solar noon (one day back if before noon), `swOffDay` = +1 day;
  4× `sunEvent`: official sunset/sunrise for the display, switch ON/OFF with the set altitude.
  5 calculations instead of 4 — irrelevant, it runs once per hour.
- `hoursToDateTime(h, const DateTime& day)` = midnight of `day` + `TimeSpan(round(h × 3600))`, `h` may be
  < 0 or ≥ 24. Fixes an old bug: a time rounded up to 24:00:00 gave 00:00 of the same day.
  Rounding `+0.5` then truncation toward zero is off by 1 s for negative `h`, which no longer occurs in CZ
  (sunrise/sunset 3–19 h UTC, midnight ≈ 23 h UTC; the all-day-OFF fallback no longer uses noon − 12 h) — only far
  east (sunrise in UTC on the previous day). Exact rounding `(h < 0 ? -0.5 : 0.5)` costs 42 B — not worth it,
  the display shows minutes and the SolarCalculator result itself is accurate to tens of seconds.
- Behaviour change only in the polar case: the displayed official sunset/sunrise shows the fallback
  (≈ midnight) instead of `DateTime()`.
- **Re-calculation exactly at solar noon** (`nextCalcUtc`, +96 B flash, +6 B RAM; besides the hourly re-calc
  kept for GPS/RTC resync). In the morning the display still shows today's switch-OFF time, and the all-day-ON
  fallback (ON = today's noon, OFF = tomorrow's noon — on the display e.g. 12:01:42 / 12:02:12, the 30 s is the
  daily shift of solar noon at the end of December) has no gap: before, the relay went off at noon until the next
  hourly re-calc (0–60 min). Transit doesn't depend on the altitude, so the fallback OFF and the re-calc fall into
  the same second, and `calculateSwitchTimes` runs before `checkSwitch` in `loop()`. Tomorrow's noon is
  approximated as today's + 24 h (moves up to ~30 s/day) → the afternoon calc schedules the re-calc 60 s earlier,
  that one sets the exact noon.
- Removed with it (see git history): commented-out debug prints and the commented-out max sun elevation at
  noon (`calcHorizontalCoordinates`).

### Switch delay
The switch delay ZPOŽDĚNÍ (`config.switchTimeDelay`, seconds) staggers several timers switching different lighting
circuits in one switchboard (e.g. +15 s per timer), so they don't all switch at once and trip the breakers —
both at the switching moment and after a power outage. It is applied after every start too (power-up or
watchdog reset) — do NOT switch on immediately after a start; during a reset the pins float and the active-LOW
relay drops anyway, so an immediate switch-on wouldn't prevent the blink. It is not a light offset
(for that see the separate ON/OFF sun altitude in [Possible features](#6-possible-features)).
- Not used in current installations (always one timer per switchboard) → `FEATURE_SWITCH_DELAY` is off by default
  (2026-12-25: on 27148 B / 1627 B, off 26628 B / 1612 B → **−520 B flash, −15 B RAM**).
  Off = the relay switches right at the computed time (same as on with delay 0 s), no "zpozdeni" screen.
- Wrapped in `#ifdef FEATURE_SWITCH_DELAY`: `switch.cpp` (countdown in `checkSwitch()` — `newSwitchState`,
  `switchDelayStartTS`, `millis()`; delay term in `timeToSwitch()`; both branches end in `setSwitch()`),
  `switch.cpp` `calculateSwitchTimes()` (`+ TimeSpan(config.switchTimeDelay)` for the displayed local times, 2×),
  `buttons.cpp` (+/− on screen 0x11), `display.cpp` ("zpozdeni" sub-screen + `0x11` in `screenSequence`).
- `config.switchTimeDelay` stays in `Config_s` → EEPROM layout unchanged, the config stays valid when switching the
  feature (with the feature off the stored value is kept but ignored).

### EEPROM (config storage)
AT24C32 on the DS3231 module: 4 KB, 32 B pages, ~1 million write cycles (Atmel/Microchip; cheap clones may be
lower; on these chips the endurance typically counts per page — writing one byte rewrites its whole page),
write cycle up to 10 ms. `Config_s` = 16 B at address 0 (`EEPROM_CONFIG_ADDR`, page 0, page 1 left free for
growth; 18 B before the [integer HDOP](#integer-hdop)), written whole by `saveData()`. `Stats_s` = 10 B at
address 64 (`EEPROM_STATS_ADDR`, page 2), see [Persistent statistics](#persistent-statistics--diagnostics).
- Both derive from the template `EepromData<T, ADDR>` (`eeprom.h`): `crc16` in the first 2 bytes (CRC16-CCITT over
  the rest), `loadData()` / `saveData()` (updates the CRC) / `isCrcValid()` / `updateCrc()`. The address is a
  template parameter, not a member (members would be stored in the EEPROM; no virtual functions for the same
  reason); the methods are one-line wrappers around shared non-template functions `eepromData*()` → the code is
  in flash once.
- The stored layout is guarded by `static_assert(sizeof(...))`. The structs are `__attribute__((packed))` with
  `int16_t` instead of `int`: on AVR nothing changes (no padding there), but the VS Code IntelliSense computes
  the layout like on x64 (int 4 B, padding) and its static_assert would fail. A layout change = the stored data
  reset once (invalid CRC); update `tools/eeprom_config` (it includes `eeprom.h`, so it follows automatically).
- Writes: +/− on the settings screens (each press), GPS position (new best HDOP, and the first good fix after each
  restart), RESET button. A few per day at most → no wear concern (10/day ≈ 270 years).
- The diagnostic test `eepromTest()` is **read only** since 2026-12-26 (+2 B): it reads the stored config and
  compares it with the RAM copy → "EEPROM config OK" = the chip answers and the stored config matches.
  A change not saved yet (RAM CRC invalid, e.g. `gpsUpdate()` stored a position in this `loop()` pass, saved at the
  start of the next one) is checked for readability only. The old test wrote a byte at address 18 — the same page as
  the config — on every redraw of the diagnostic screen; with a per-second redraw that would wear out the page in
  ~12 days.

### Integer HDOP
2026-12-26: **−262 B flash, −2 B RAM** (estimate was −224 B). HDOP is handled as an integer in hundredths
(`gps.hdop.value()`, 375 = 3.75) instead of the float `gps.hdop.hdop()`:
- `config.hdop_x100` (`int16_t`, −1 = no position; was `float hdop`) → `Config_s` 18 → 16 B, the EEPROM layout
  changed → the config reset once to the defaults with the new firmware (accepted; the position comes back from
  GPS, the sun altitude has to be set again). `tools/eeprom_config` shows `hdop_x100`.
- `gpsUpdate()`: thresholds 8000 / 10 / 500 / 200 / 5000 (= 80 / 0.1 / 5 / 2 / 50), the Serial log prints hundredths
  ("resync: GPS hdop 379=>375" — before it printed truncated tenths, so a real improvement 3.79 → 3.75 looked
  like "37=>37"). Behaviour unchanged.
- GPS screen signal quality `19900 / hdop_x100 − 1` % (= the old `199 / hdop − 1`, max 100).
- The float library stays (sun calculation, lat/lon, `printFloat`) — the saving is the call sites: each float
  compare loads two 4-byte operands and calls a library routine, an int compare is a few instructions.

### GPS data freshness
2026-12-26 (+324 B flash, +2 B RAM). TinyGPS++ 1.0.3: `isValid()` never clears (once valid, valid forever), so
stale values from a dead / disconnected GPS looked current. `location` is committed only from sentences with a fix
(RMC status `A`, GGA quality > 0), `hdop`, `satellites`, `date`, `time` from every sentence (without a fix u-blox
sends HDOP 99.99, time from its own clock). `age()` of a never valid value is `ULONG_MAX`.
- `gpsUpdate()` computes two flags once per second (`globals.h`, threshold `GPS_FRESH_MS` = 2000 ms, NMEA every 1 s):
  `gpsHdopFresh` = `gps.hdop.age() < GPS_FRESH_MS` (hdop + satellites, committed together from GGA) and
  `gpsFixFresh` = `gps.location.age() < GPS_FRESH_MS` (= a fix now). Display and `gpsTest()` run after it in the same
  pass and only read the flags — each TinyGPS++ `age()` is inlined (`millis()` + 32-bit compare, ~35 B per use).
- `gpsUpdate()`: HDOP / satellites only when fresh; the RTC is set only with a fresh fix (date/time come from every
  RMC, even without a fix). Since 2026-12-30 only with a verified fix, see the RMC × GGA match below.
- `gpsTest()` (diagnostic screen): FAIL when no fresh GGA.
- GPS screen: `GPS --% -- satelitu` without fresh GGA; `gps:      --,     --` without a fresh fix;
  `mem:` dashes when no position is stored yet (`hdop_x100` = −1). Lat/lon through `printLatLon(buf, valid, lat, lon)`
  (shared by both lines, dashes written straight into the prefilled line — cheaper than `printString`).

### I2C timeout, LCD re-init, watchdog
2026-12-28 (fix of the [freeze after switching the lights off](#freeze-after-switching-the-lights-off-2026-12)):
- `src/i2c.cpp`: `i2cInit()` = `Wire.setWireTimeout(I2C_TIMEOUT_US = 25000, true)` before `lcd.init()` (the LCD
  library calls `Wire.begin()`, which keeps the setting). `i2cCheck()` (called in `pollInputs()` and after every
  LCD char): on a timeout counts it (`i2cNumTimeouts`, diagnostic screen), clears the bus (`busClear()`: up to 9
  SCL pulses until the slave releases SDA, then STOP, `Wire.begin()`) and re-inits the LCD.
- `lcdReinit()` (`display.cpp`): after an I²C timeout and once per 1000 full redraws (~17 h) as a safety net
  against a garbled display (the HD44780 loses 4-bit sync without any I²C error, see the stress test).
  `FEATURE_LCD_INIT_REIMPLEMENTATION`: own HD44780 init over the PCF8574 (3× 0x3 + 0x2 nibbles, ~11 ms) instead
  of the library `lcd.init()` with its unexplained `delay(1000)`.
- `FEATURE_WATCHDOG` (`main.cpp`): `wdt_enable(WDTO_8S)` at the end of `setup()`, `wdt_reset()` at the start of
  `loop()`. `earlyInit()` in `.init3` clears MCUSR and disables the WDT (Optiboot does the same; a safety net for a
  board without a bootloader; doesn't help the old bootloader, which loops at 16 ms before the sketch starts).
  Tested 2026-12-28. The RESET procedure (SEL 3 s) restarts through the watchdog (15 ms) too.

### Persistent statistics & diagnostics
2026-12-28/29:
- `Stats_s` in the EEPROM (`eeprom.h/.cpp`, address 64): `uptimeSecs` (total running time, saved once an hour by
  `statsUpdate()`), `numPowerOns` (cold starts), `numWarmResets` (warm starts = without a power cut). Not cleared
  by the RESET procedure. `statsStart()` in `setup()`: 3 read tries; read error → counts in RAM only, never saves
  (doesn't overwrite the stored ones); invalid CRC → starts from zero.
- Cold × warm start: `.noinit` RAM (not cleared by the C runtime) with a magic number `RAM_MAGIC` — survives a
  reset, random after a power cut (a false match 1 : 65536). Also in `.noinit`: `numWarmResetsSincePowerOn` and
  `rtcBatteryFailed` (cleared at a cold start).
- `rtcBatteryTest()` (`rtc.cpp`): `rtcBatteryFailed` (set in `setup()` when the RTC had lost power — OSF flag — or
  `enableBattery()` failed; `statsStart()` runs before that check) or the EOSC bit (battery mode off) read by the
  last `rtc.refresh()`. +98 B flash. A weak battery can't be found while on mains, see
  [Possible features](#6-possible-features).
- Diagnostics split into 3 screens (0x30 tests, 0x31 since restart, 0x32 totals), see the
  [User's manual](#buttons-and-screens). Tests are named `<module>Test()`: `gpsTest()`, `rtcTest()`,
  `eepromTest()`, `rtcBatteryTest()`.
- `labelValueLine(F(label), value, kind)` (`display.cpp`): one "label … value" line, the value right-aligned
  in the field right after the label (2026-12-29, was 1 char after it): a too long value first fills the gap
  ("beh celkem100.00 let"), only then it's cut (a label of max. 14 chars keeps a gap for a 5-digit number). `kind` = `Number`
  (max. shown 32767), `Delay` (`printDelay`), `Dashes`, `OkFail`, `None` (label only). Used by the diagnostic, GPS
  ("rtc sync pred") and info screens. `unsigned long value` on purpose: an `int` version + a separate delay
  function measured +80 B (only ~11 calls, the shared code got duplicated).
- All display texts in `display.cpp` are `F("…")` (flash only; a plain literal costs flash + RAM): new
  `printString(buf, const __FlashStringHelper *, …)` overload (copies into a temp buffer and calls `printPadded()`,
  62 B). The version string is the macro `APP_VERSION` at the top of `globals.h` (printed as `F(APP_VERSION)`).
- `Config_s()` / `Stats_s()` constructors are `__attribute__((noinline))` (2026-12-29, −170 B flash): each
  `config = Config_s();` was inlined as 16 single-byte stores (~70 B), used 3× (global object, `configLoad()`,
  RESET); now one function and calls. The same for the default `DateTime()` (−48 B); measured and not worth it:
  the `DateTime(year, …)` constructor (+76 B), `TimeSpan` (+8..32 B), implicit copy of `DateTime` instead of the
  user-defined copy constructor + `operator=` (+422 B — the explicit `operator=` stays a shared function). A read error in `configLoad()` doesn't overwrite the stored config
  (defaults only in RAM with a valid CRC), only invalid content (bad CRC) saves the defaults.

### Hardware (done)
- RC snubber directly on the contactor coil terminals A1–A2: ready-made RC absorber module
  (RC + varistor, AC/DC 5–400 V, GME) on A1–A2, wires 10–15 cm (terminals on opposite sides).
  Values if built discretely: 100 Ω / 0.5–1 W + 100–150 nF X2 275 V~ (220–470 nF for a big contactor).
  NOT across the relay contacts (~7 mA leakage → contactor may hum / not release).
  See [docs/contactor_rc_snubber.svg](docs/contactor_rc_snubber.svg) (source [py](docs/contactor_rc_snubber.py)).
- I²C pull-ups 4.7k on both SDA and SCL (2026-12-25, was 10k on SDA only; I²C at 5 V / ~100 pF allows ~1.5–12 kΩ —
  [UM10204](docs/UM10204.pdf) §7.1 Pull-up resistor sizing, limits in §6.1). Wiring diagram Rev. 3.

## Known issues & planned changes

### Freeze after switching the lights off (2026-12)
Installed in the street-lighting switchboard: the relay switches 230 V into the coil of a contactor,
which switches the lamps of the whole street. The timer froze right at the **second switch-off** after installation (so roughly every 2nd switch-off, not a rare event):
lamps went off, display stayed at "vypnutí za 1 sec", no button worked, not even the SEL 3 s reset.

Most likely cause: interference spike when the relay breaks the contactor coil current (inductive load,
kV spike + arc on the relay contacts) → I²C bus gets confused (typically a slave holds SDA low) →
AVR `Wire` waits forever (plain I²C has no timeout by design, see [UM10204](docs/UM10204.pdf) §4.2.2), because its timeout is disabled by default
(`twi_timeout_us = 0` in framework-arduino-avr 5.2.0) → `loop()` stops, so buttons and the SEL reset stop too.

### Stress test results
With [tools/stress_test](tools/stress_test/):

| date | I²C pull-ups | load | period | result |
|---|---|---|---|---|
| 2026-12-27 | 2× 4.7k | relay only | 1–2 s, 5 min | 0 I²C errors, 0 bad NMEA |
| 2026-12-27 | 2× 4.7k | contactor, no RC snubber, 2 m cable | 1 s, 4 min (30 s without I²C timeout) | 0 errors, no freeze |
| 2026-12-27 | 10k on SDA only (original) | relay only | 1 s … 0.1 s | 0 I²C errors (RTC, RTC write, EEPROM verified), but at **0.1 s the LCD gets garbled**; LCD re-init (key `l`) fixes it |
| 2026-12-27 | 10k on SDA only | contactor without RC snubber right next to the relay / Arduino, USB power | — | 0 I²C errors, LCD garbled again, key `l` fixes it |
| 2026-12-28 | 2× 4.7k | contactor without RC snubber right next to the relay / Arduino, USB power | 0.1 s, 1017 switchings | 0 errors, **LCD not garbled** (with 10k it got garbled within ~100–200 switchings) |
| 2026-12-28 | 2× 4.7k | SCL/SDA shorted to GND by hand | taps / held 1 s | taps: short I²C errors, recovers; held 1 s: a corrupted write zeroed the RTC **date** (time kept running, battery keeps it over a power cycle) |
| 2026-12-28 | 2× 4.7k | SCL/SDA shorted to GND by hand, RTC read only, **I²C timeout ON** | 2 taps + 1 s hold on each | timeouts / short reads / bus clears, **always recovers, no freeze**, RTC intact; GPS overflow + 1 bad CRC while SCL held (each LCD char = ~6 transfers × 25 ms timeout → ~150 ms without reading the GPS) |
| 2026-12-28 | 2× 4.7k | SCL/SDA shorted to GND by hand, **I²C timeout OFF** | taps | SCL tap: nothing (no error, keeps running); **SDA tap: FREEZE** (relay stops, LED stops) = the switchboard freeze reproduced |
| 2026-12-28 | 2× 4.7k | same, I²C timeout OFF, **watchdog 2 s on** | taps | this time the other way round: SDA taps → short read + bus clear (the tool's own recovery), keeps running; SCL taps → long waits (maxGap 57 → 203 ms), then **FREEZE → watchdog reset within ~2 s** (resets 4 → 5), the tool runs again |

Conclusion so far: the switching doesn't corrupt the verified I²C transfers, but the LCD controller (HD44780 in 4-bit
mode behind the PCF8574) loses nibble sync — one glitch on its E line or one flipped bit is enough, the PCF8574
still ACKs, so nothing can detect it in software; every following character is garbage until `lcd.init()`.
SolarTimer never re-inits the LCD, and its shadow buffer writes only changed chars → a garbled display would stay
garbled until a restart. Only at 0.1 s so far (10× more edges per minute than at 1 s → likely just more chances). With the 2× 4.7k pull-ups
no garbling in 1017 switchings vs ~100–200 with the original 10k on SDA only → the stronger pull-ups help a lot
(sharper edges, a "stiffer" bus — a spike pulls it less); the periodic LCD re-init stays as a cheap safety net.
In the switchboard the freeze came at the 2nd switch-off, in the test 0 errors in ~110 contactor switch-offs (with 2× 4.7k)
→ either the 4.7k pull-ups already help, or the test differs: USB power from the PC (GND tied to the PC / protective earth,
in the switchboard the IRM-10-5 output floats), no load on the contactor contacts (arc of the lamp current), cabling.
Next: original state — 10k on SDA only, contactor without the RC snubber close to the relay, I²C timeout off (key `t`),
power from the IRM-10-5 (laptop on battery or no PC), ideally a load on the contactor; then add the fixes one by one.
A freeze may also be the CPU itself hit by the spike (not only a hung I²C bus) → only the watchdog covers that.

Without the timeout a glitch on **either** line can freeze it — it depends on the moment it hits the transfer
(first run: SDA froze, SCL didn't; second run the other way round). The bus is busy almost all the time (~460 RTC
reads/s) and the Wire library without a timeout has several endless waits (transfer done, STOP sent, bus free);
a hand tap bounces = dozens of pulses, so it can create a false START/STOP or a lost/extra clock that leaves the TWI
in a state it never leaves. A short SCL low alone only stretches the clock (the master waits — longer `maxGap`),
an SDA glitch while SCL is high = a START by "another master" (the TWI waits for its STOP).
With the timeout on, all taps and 1 s holds recovered → **the I²C timeout + bus clear fixes this freeze**;
the watchdog (2 s) is the last resort and worked. Note: even with `t` off the tool does a bus clear after errors it
detects (short read, NACK) — SolarTimer does nothing, so it's more fragile than the tool in that mode.

### Plan (order of work)
1. Test the current code on a test setup first ([tools/stress_test](tools/stress_test/) with the same contactor as in the switchboard).
2. [Hardware](#1-hardware) — removes the cause (the RC snubber module is already installed).
3. [Memory savings](#2-memory-savings) — flash was 96.5 % full, 83.6 % on 2026-12-26, now 89.7 % (2026-12-29, after the
   I²C / watchdog / statistics fixes; RAM 53.9 % after moving strings to `F()`).
4. [I2C robustness](#3-i2c-robustness) — a confused bus must never block the program.
5. [GPS robustness](#4-gps-robustness) — a corrupted NMEA sentence must never end up as the stored position;
   clock resync also with poorer reception; reset the GPS module when no valid sentences arrive.
6. [Watchdog & diagnostics](#5-watchdog--diagnostics) — last resort + find out *where* it hung.
7. [Possible features](#6-possible-features) — separate ON/OFF sun altitude, front panel label fixes, `printFloat` NaN/Inf.

---

### 1. Hardware
Done: RC snubber on the contactor coil, I²C pull-ups 2× 4.7k — see [Hardware (done)](#hardware-done).
- [ ] 25 cm cables to the front panel (~25 pF, far below the 400 pF limit, [UM10204](docs/UM10204.pdf) §6.1; for much longer cables
      see §7.2 / §7.2.3 bus buffers): twist SDA with GND and SCL with VCC (or use UTP cable),
      100 nF between VCC and GND at the display, route them away from 230 V wires.
- [ ] Optional: 100 nF from button inputs D7/D8/D9 to GND; ferrite rings on display/GPS cables.
- [ ] Optional, interference over the power supply: at a switch-off the relay breaks the contactor coil AND the
      contactor (40 A) breaks the lamp current on the same 230 V line that feeds the IRM-10-5. The lamps are LED with
      switch-mode drivers: at switch-ON a big inrush (all input capacitors charging at once — short, but hundreds of A
      in total → voltage dip / interference; check the contactor rating for LED loads, AC-5b or max. number of drivers,
      inrush can weld the contacts); at switch-OFF the drivers are a capacitive/rectifier load, no big inductive spike
      (only the long street cable) → at a switch-off (when it froze) the main suspect stays the contactor coil broken
      by the relay contact (kV spike right next to the Arduino, now damped by the RC snubber). Fast spikes pass through the supply's transformer capacitance as common-mode
      noise (the whole Arduino GND jumps) and go out over the front panel cables. → varistor 275 V AC + EMI filter
      at the IRM-10-5 input, ferrite + 100 µF / 100 nF on the 5 V output at the Arduino.
      Test it: Arduino powered from the IRM-10-5 from the same socket as the contactor (not from USB — the PC ground
      hides this path), optionally a load with a motor (vacuum cleaner, drill) on the contactor contacts — the real lamp current can't be simulated.
- Metal shielding is not a priority (interference comes mainly over wires, the relay is inside the box).

### 2. Memory savings
Analysis of `firmware.elf` 2026-12-23/24 (avr-size / avr-nm): flash 29654 / 30720 B (96.5 %),
RAM 1649 / 2048 B (80.5 %; `.data` 770 B, `.bss` 879 B). Savings are estimates — LTO can shift them ±30 %,
rebuild after each step. Float math for the sun position (SolarCalculator) is needed, little to save there.
Now (2026-12-26): flash 25690 B (83.6 %), RAM 1687 B (82.4 %; +80 B LCD shadow buffer) — done steps (`-mcall-prologues`, LCD without UTF-8,
switch delay off, one number formatter, sun event calculation) are in [Implementation notes](#implementation-notes).
- [x] Relay switching without the delay — confirm at a real switch-on/off (screens already tested 2026-12-25).
- [x] After flashing the [integer HDOP](#integer-hdop) build: the config resets once (Serial: invalid CRC → defaults)
      → set the sun altitude again; the position is stored again from GPS ("resync: GPS hdop -1=>…" in hundredths);
      GPS screen quality % as before; without GPS (TX wire off) dashes on the GPS screen within ~2 s, GPS FAIL.
- [x] Check the switch times after the [sun event refactor](#sun-event-calculation-switchcpp): ON/OFF and
      sunset/sunrise on the display vs the previous version; around midnight, noon and the DST change;
      re-calc at solar noon ("calc: switch times" on Serial at noon, the relay stays on with e.g. +20° in winter); all-day OFF (in June below ~−16°, in December below ~−63° — the lowest sun at 50° N; ON = OFF time on the display, relay stays off at midnight).
      All three verified on the board (2026-12-29).

#### 2a. Build configuration & strings (low effort)
- [ ] **Switchable debug output** — measured, not needed now: the remaining 134 `Serial.print*` calls are
      wanted output; disabling all Serial output would save 2514 B flash + 177 B RAM (2026-12-29). Keep as a reserve.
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
      Switch `DEBUG_SERIAL` in the features section of `globals.h` ([compile-time features](#compile-time-features)): on for the test setup,
      off for the real device (USB upload still works — that's the bootloader).
      Optionally per-module switches (`DEBUG_GPS`, `DEBUG_SWITCH`, `DEBUG_RTC`, …) to turn off
      debug output of parts that are already debugged.
- [x] **Serial strings out of RAM** (est. ~550 B RAM): string literals are copied to RAM on AVR; none of the
      116 literal `Serial.print("...")` uses `F()` → use `Serial.print(F("..."))`.
      Done 2026-12-29: all 106 `Serial.print*` texts in `src/` as `F("…")` (incl. 2 ternaries `cond ? F("OK") : F("FAIL")`
      and the commented-out debug prints) → RAM 1495 → 1103 B (−392 B), flash +12 B. `.data` is now 128 B; the only
      strings left there are TinyGPS++ internals (`GPRMC`, `GPGGA`, …).
- [x] **Display strings out of RAM** (done 2026-12-28 for `display.cpp`, RAM 1736 → 1572 B incl. the new
      diagnostic labels): all display texts as `F("…")` + a `printString` overload for flash strings, the version
      as the macro `APP_VERSION` (see [Persistent statistics & diagnostics](#persistent-statistics--diagnostics)).
      The other files (Serial texts) — the item above (done 2026-12-29).
- [ ] **Smaller Serial buffers** — measured, not needed now: TX 32 / RX 16 saves 80 B RAM, 8 B flash (2026-12-29;
      RAM is 54 %, a 16 B RX buffer could drop incoming chars). `Serial` object = 157 B incl. 2 × 64 B buffers →
      `build_flags = ${env.build_flags} -D SERIAL_TX_BUFFER_SIZE=32 -D SERIAL_RX_BUFFER_SIZE=16`
      (must be in `platformio.ini`, the core doesn't see `globals.h`).
      Keep SoftwareSerial 64 B RX buffer (GPS NMEA at 9600 Bd) and the I²C 32 B buffers (AT24C32 writes).

#### 2b. Code de-duplication (code review 2026-12-24; remaining items est. 0.5–0.8 KB flash in total)
- [ ] **Display line building** (est. 250–400 B): 18× `blankLine` → `printString(label)` → `lcdLine` pattern
      → `lineStart(buf, label_P)` (blank line + label, labels from flash, see 2a); diagnostic screen rows as a table `{label, test function}` + loop;
      partly done 2026-12-28: `labelValueLine()` for the diagnostic, GPS "rtc sync pred" and info lines (−214 B);
      shared `printLatLon()` / `printRange()`; `switchExpectedSoon` calls `timeToSwitch*` twice → loop.
- [x] **Buttons +/−**: mirrored blocks in `buttons.cpp` `handleButtons()` → read SEL/+/− once, shared
      backlight/refresh, `clampAdd(v, plus - minus, lo, hi)`. Done 2026-12-29 as a cleanup: only −12 B flash
      (est. 150–250 B not confirmed — LTO had already merged most of the duplication).
- [x] GPS reception stats (`gpsUpdate()`): each TinyGPS++ counter read once — store the new period's start offset
      first, compute the finished period from it. −98 B flash (2026-12-30): the compiler re-read `gps.*` after each
      store to the `unsigned long` stats arrays (same type → they might alias).
- [x] Small helpers (est. 80–150 B), done 2026-12-30: `rtcDateValid()` (static in `rtc.cpp`, the same day/month check
      in `rtcCurrentTime()` and `rtcTest()`) −22 B flash. `factoryReset()` and `commitConfig()` (`updateCrc(); saveData();`)
      no longer needed: the full reset sequence is only in `buttons.cpp` now (`rtcReset()` shared since 2026-12-29),
      the `updateCrc(); saveData();` pair doesn't occur any more.
- [x] `TZ_offset`/`DST_offset` as `constexpr` (+ `constexpr` `TimeSpan` constructors): −72 B flash (no runtime init code), −8 B RAM (2026-12-29).
      Not worth it: `DateTime::daysInMonth` + `screenSequence` to PROGMEM (18 B RAM, needs `pgm_read_byte()`).
- Not worth it: sharing Serial string fragments (after `F()` each extra call costs as much as it saves);
  `debugPrint(str[])` is never called (LTO drops it) → delete rather than extend.

### 3. I2C robustness
Done (2026-12-26): the RTC is read once per second, not on every `loop()` pass — `rtc.refresh()` moved from the top
of `loop()` into the once-per-second block right before `rtcCurrentTime()` (it ran unconditionally → continuous I²C
traffic, so a spike almost always hit a transfer; now ~1000× less RTC traffic, flash unchanged).
Done (2026-12-28, commit `be56f21`): I²C timeout, bus clear and LCD re-init — see
[I2C timeout, LCD re-init, watchdog](#i2c-timeout-lcd-re-init-watchdog). The original notes below are kept for
reference; the line numbers are from 2026-12-24.
- [x] `Wire.setWireTimeout(25000, true)` after I²C init, so a confused bus can't block forever
      (25 ms = the SMBus minimum time-out, [UM10204](docs/UM10204.pdf) §4.2.2).
      Done as `i2cInit()` before `lcd.init()`. The `rtc.refresh()` results don't need checking (see the last item).
      Where (checked 2026-12-24, libraries need no change — the timeout lives in `Wire`, and the only library
      loops (AT24C read/write) break on bus errors):
      - `main.cpp` `setup()`: right after `lcd.init()` (the LCD lib is the only `Wire.begin()` caller;
        `Wire.begin()` doesn't reset the timeout); `i2cBusClear()` before `lcd.init()`.
      - `rtc.refresh()` returns false on timeout — checked in `gps.cpp:490` (`testRtc()`), NOT checked in
        `main.cpp:86` (`setup()`), `main.cpp:157` (`loop()`), `gps.cpp:365` (`gpsUpdate()` after `rtc.set`) → add checks.
      - AT24C reports errors via `getLastError()` (timeout = 5), already checked in `eeprom.cpp`.
      - LCD lib drops `endTransmission()` results → detect only via `Wire.getWireTimeoutFlag()` in `loop()`.
      - New `src/i2c.cpp` (+ declaration in `globals.h`) for `i2cBusClear()`. Est. 150–250 B flash.
- [x] Own function `i2cBusClear()` (not part of AVR Wire; procedure per [UM10204](docs/UM10204.pdf) §3.1.16 Bus clear):
      Done as `busClear()` in `i2c.cpp`, called after a timeout (not at startup).
      `Wire.end()`, then up to 9 clocks on SCL (A5)
      until the slave releases SDA (A4), then STOP, then `Wire.begin()` + timeout again.
      Lines are only pulled LOW or released (INPUT_PULLUP), never driven HIGH.
      Call it at startup (DS3231 is battery-backed and may keep holding SDA through an Arduino reset)
      and after a timeout.
- [x] **Periodic LCD re-init** (done: after an I²C timeout + once per ~17 h, not per screen change;
      confirmed by the [stress test](#stress-test-results) 2026-12-27: the display
      gets garbled without any I²C error, `lcd.init()` fixes it): `lcd.init()` + `lcd.backlight()` state + shadow
      buffer cleared (full redraw) e.g. once per minute and on every screen change (button press). `lcd.init()` takes
      ~50–100 ms (HD44780 init delays) → poll the GPS around it. Est. 20–40 B flash.
- [x] **Verify RTC writes:** after `rtc.set()` in `gpsUpdate()` read the RTC back and compare with the GPS time
      (± 1 s), repeat the write if it differs. Seen in the stress test 2026-12-28 (line held on GND for 1 s): a
      corrupted write landed in the time registers and zeroed the date. An invalid date SolarTimer detects
      (`rtcCurrentTime()` → year 2000 → resync at the next fix), but a valid-looking wrong time would be used for
      switching until the next resync (1 h – 7 days).
      Done 2026-12-29 (+56 B): after `rtc.set()` + `rtc.refresh()` the flag "RTC set" (`datetimeSetTS`) is set only
      if `rtcCurrentTime() == gpsNow` — otherwise the next second writes again (as long as the resync rules still
      apply). Exact match on purpose: writing the seconds restarts the DS3231's 1 s countdown. Measured variants:
      `DateTime` difference + `abs()` + Serial message +258 B, all fields compared one by one +66–102 B,
      day + hour + minute only +30 B; `operator==` (`unixtime()` of both) is cheaper than comparing the fields.
- [x] After a timeout (`Wire.getWireTimeoutFlag()`): bus clear, re-init LCD (4-bit nibble sync may be lost),
      `Wire.clearWireTimeoutFlag()`, ignore the RTC values of that cycle — don't call `checkSwitch()`
      with time from a failed RTC read.
      Done: bus clear, LCD re-init, clearing the flag (`i2cCheck()`). The RTC values of a failed read are not used
      by the library itself: `rtc.refresh()` (uRTCLib) returns `false` on a short read (< 19 bytes, also after a
      timeout) before it overwrites the stored values → `rtcCurrentTime()` gives the time of the last good read
      (1 s old, the switching at most 1 s later); an invalid date → year 2000 → no switching. Not detectable by any
      check: all 19 bytes received but with flipped bits (no I²C error).

### 4. GPS robustness
Observed 2026-12-25 in operation: the GPS screen showed `akt: 0.1922, -38.266` (the line is labelled `gps:` since 2026-12-26) instead of ~50.00, 14.58.
TinyGPS++ 1.0.3 does check the NMEA checksum correctly, but it is only an 8-bit XOR: a random corrupted
sentence passes with ~1/256 probability, and some errors (e.g. two identical characters lost) are not detected
at all. Sentences get corrupted by SoftwareSerial RX overflow: GPS at 9600 Bd ≈ 1 char/ms, the 64 B buffer is full
after ~65 ms, but `ss` (now `gpsSerial`) was read only at the end of `loop()` after `display()` (20×4 LCD over I²C: measured up to ~300 ms),
`gpsUpdate()`, `calculateSwitchTimes()` and Serial debug output → chars are dropped, the head of one sentence
joins the tail of another, fields shift. The observed values fit that: lat `11.532` (0° 11.532′) = 0.1922,
lon `3815.96`,W = −38.266 — numbers from other fields that slid into the lat/lon positions.
Risk: `gpsUpdate()` copies `gps.location` into `config` when HDOP is the best ever (or on the first good fix after
restart) and the CRC check in `loop()` then saves it to EEPROM → a bogus position could survive restarts and stay
until an even better HDOP arrives (possibly forever) → switch times computed for another place on Earth.
- [ ] **Plausibility check before storing the position** — not planned (2026-12-30): the RMC × GGA match below
      is robust enough. Original idea (`gps.cpp` `gpsUpdate()`, `setPosition`):
      store only if the new position is close to the stored one (e.g. within 0.5°), or — when it differs or no
      position is stored yet — only after it has been confirmed by several consecutive consistent readings
      (e.g. within ~0.001° over 10–30 s). Also reject values outside ±90° / ±180°.
- [x] **RMC × GGA match** (uses the redundancy: both sentences carry the position of the same epoch).
      Done 2026-12-30: +412 B flash, +45 B RAM (27 458 → 27 870 B, 1 095 → 1 140 B). Not tested on the board yet.
      - `gpsRmcGgaMatch()` (`gps.cpp`) after each complete sentence (`gps.encode()` returns true in `gpsPoll()`):
        RMC recognized by `date.isUpdated()`, GGA by `hdop.isUpdated()` (date only in RMC, HDOP only in GGA); the
        updated flags are cleared right away so they don't leak into the next sentence. Each sentence with a fix
        fills its own slot (time hhmmss.ss + lat/lon), one without a fix empties it.
      - Slots with the **same UTC time of fix** are compared, **in any order** (the order of sentences is not in the
        NMEA standard): lat and lon must agree within **0.001°** (~111 m N–S, ~72 m E–W at 50° N). A tolerance, not
        an exact match: identical positions in both sentences are not guaranteed either (another module may compute
        them differently); a spliced sentence that passed the checksum is off by degrees, and a single wrong char
        never passes the XOR checksum. Mismatch → `GPS: RMC/GGA mismatch` on Serial, the pair is dropped,
        counted in `gpsNumMismatches` (added to `GPS vadna data` on screen 0x31; 2026-12-30, +42 B flash, +2 B RAM).
      - A match stores the verified time (date from the RMC of the pair), position, HDOP and satellites (from the GGA of
        the pair — it decides about storing and is stored with the position, an unverified low HDOP would block all
        later updates); `gpsUpdate()` uses only these
        (not `gps.*`, a newer unverified sentence may have come since) — time not older than 1 s, position
        `GPS_FRESH_MS`. Dead reckoning (RMC `V`, GGA `6`) has no RMC position → never verified, intended.
      - Float compare (`gps.location.lat()`, float precision ~4e-6° is enough): the float code is already in.
        Integer variants measured more (before storing the verified values: 1e-6° units +678 B, `RawDegrees`
        compare without division +728 B, float +394 B).
- [x] **Fewer dropped characters:** done — `GPS vadna data` on the diagnostic screen stays at almost 0 (2026-12-29).
      - Done (2026-12-26, +26 B flash): `gpsPoll()` (`gps.cpp`, was `pollGps()` in `main.cpp`) drains `gpsSerial` also inside long operations —
        after every LCD char in `lcdLine()` (`display()` takes up to ~300 ms: each char = 6 separate I²C
        transfers in the LCD library, ~3.5 ms; one row ~75 ms is already more than the 64 B buffer lasts, so
        per row would not be enough; with `FEATURE_LCD_UTF8` only per row; with the [shadow buffer](#lcd-shadow-buffer-displaycpp)
        only the changed chars are written), at the start of `sunEvent()` (5 float
        calculations in a row) and via `pollInputs()` (GPS + buttons) between the steps of the once-per-second block;
      - Done (2026-12-26, +232 B flash, RAM unchanged): `gpsMinimalSentences()` at the end of `setup()` turns off
        the NMEA sentences TinyGPS++ doesn't use (GSV, GSA, VTG, GLL — only RMC and GGA remain) → ~70 % less data
        on the line (~500–600 → ~150 B/s). u-blox `$PUBX,40,<msg>,0,0,0,0,0,0` — the same commands as
        `tools/gps_passthrough/` (keys `m` / `d`, data rate in B/s), as complete strings with precomputed checksums
        in PROGMEM (no `snprintf`, ~1.5 KB), 50 ms gaps, sent no earlier than 1 s after power-up (module boot).
        Temporary setting in the module's RAM, deliberately not saved permanently (no UBX-CFG-CFG), so a power cycle
        or a new module just returns to the defaults (and `setup()` runs again at the same power-up); another
        module type (MediaTek would need `$PMTK314`) ignores it and just sends more data.
        After a reset of the GPS module alone, send it again — part of the [GPS watchdog](#4b-gps-module-reset-when-no-valid-sentences-arrive) item.
        Check on the device: `GPS: RMC+GGA only` on Serial at start; the data rate drops ~4× (`charsProcessed` per
        10 s, counted in `gps.cpp`) — and `display()` should no longer stretch to ~300 ms (less SoftwareSerial interrupt time);
      - a bigger SoftwareSerial buffer (`-D _SS_MAX_RX_BUFF=128`) would help too, but costs 64 B RAM (RAM is tight) —
        not needed, see `GPS vadna data` above.
- Done (2026-12-26): [fresh GPS data only](#gps-data-freshness) — dashes on the GPS screen without a fresh fix.
- [x] Optional diagnostics: show `failedChecksum` / `passedChecksum` per 10 s (already counted in `gps.cpp`)
      on the diagnostic screen — shows how often sentences get corrupted and whether the fixes help.
      Done 2026-12-28 as `GPS chyby` (renamed to `GPS vadna data` 2026-12-30, screen 0x31) = `gps.failedChecksum()` since the start (total, not per 10 s).

#### 4a. Clock resync from GPS
Observed in the past: the display showed "serizeni pred 40 dni" (last RTC resync 40 days ago), although the RTC
should be set from GPS regularly; after a reset the GPS and the clock synced immediately.
The rules in `gps.cpp` `gpsUpdate()` (HDOP from GGA; GPS screen shows `199/hdop − 1` %):

| HDOP | GPS screen | RTC is set |
|---|---|---|
| better than the best stored ever | — | immediately (forced) |
| < 2 | ≥ 98 % | every hour |
| 2–5 | 38–98 % | only after a restart or ≥ 7 days (168 h) after the last resync |
| 5–50 | 3–38 % | **never** — except when the RTC year is 2000 (after a config/RTC reset) |
| > 80 or no fix | — | never |

In addition GPS time and date must be fresh (age < 1 s) with a fresh fix, otherwise "GPS: no reliable time yet"
and nothing is set. The "sufficient" limit was HDOP 4 until 2026-12-29, raised to 5 (indoors a 4-satellite fix
had HDOP ~4.4 with ~80 m error; 1 km of position error moves the sun times by ~3 s, the time doesn't depend on HDOP).
Two possible causes:
- **A) Permanently poorer reception, HDOP ≥ 5** (was 4; likely in a metal switchboard): there is no fallback for
  HDOP 5–50, the "after 7 days" rule applies only to HDOP < 5 → the RTC is never set. A long SEL press
  (config + RTC reset → RTC year 2000, position unknown) accepts HDOP < 50 → everything synced at once.
  A plain reset / power cycle would not help here (after a restart HDOP < 5 is required too).
  Fixed 2026-12-30: HDOP 5–80 now sets the time too (after a restart, then every 7 days), see below.
- **B) The GPS stopped delivering fresh data** (module hung, lost fix and can't get it back, stopped sending):
  TinyGPS++ keeps the last HDOP valid forever (`isValid()` never clears), but time/date get old → every second
  ends with "GPS: no reliable time yet". Only a power cycle helps (it resets the GPS module too) — the reset button
  and SEL reset don't, the GPS stays powered.
- Next time before resetting: GPS screen < 38 % → A; 0 satellites / frozen values or diagnostic screen GPS FAIL
  (< 100 chars per 10 s or more failed than passed checksums) → B. And note which reset helped
  (SEL long press / reset button / power cycle).
- Impact is small: DS3231 drifts ±2 ppm ≈ max. 7 s in 40 days, switching kept working, just unverified.
- [x] **Fallback for poorer reception:** done 2026-12-30: HDOP 5–80 (before: 50–80 unused) sets the time like HDOP 2–5
      (after a restart, then every 7 days, only if it differs by ≥ 3 s; `setTime = 1`). The time from any verified fix
      is accurate far below 1 s, HDOP matters only for the position — the strict limits for the position stay.
- Done (2026-12-26): [freshness check for HDOP](#gps-data-freshness), and the RTC is set only with a fresh fix.
- [ ] Show a warning on the display when the last resync is older than e.g. 8 days (instead of only the number).
      Not planned (2026-12-30): nobody watches the display in the switchboard, it is checked only when something
      seems wrong — then `rtc sync pred` on the GPS screen and the diagnostic screens show it. A warning would cost code.

#### 4b. GPS module reset when no valid sentences arrive
The NEO-6M can be reset by the binary command **UBX-CFG-RST** ([NEO-6M_protocol.pdf](docs/NEO-6M_protocol.pdf)
ch. 7 Forcing a Receiver Reset, ch. 31.19 CFG-RST): `resetMode` 0x00 = hardware reset by the module's watchdog
("equivalent to pulling the Reset signal"), 0x01 = controlled software reset; `navBbrMask` 0x0000 = hot start
(keeps ephemeris, fastest fix), 0x0001 = warm start, 0xFFFF = cold start (clears everything, fix ≥ 30 s).
Bytes incl. checksum (send with `gpsSerial.write(buf, 12)`):
```
hot start  + HW reset:  B5 62 06 04 04 00 00 00 00 00 0E 64
hot start  + SW reset:  B5 62 06 04 04 00 00 00 01 00 0F 66
cold start + HW reset:  B5 62 06 04 04 00 FF FF 00 00 0C 5D
```
After any reset the module returns to its default config (all NMEA sentences) → send the `$PUBX,40` config again.
Limit: works only while the module still processes commands on its UART — a completely frozen module needs a power
cycle (RESET_N pin is not available on the usual GY-NEO6MV2 boards; possible HW option: switch the GPS supply from
an Arduino pin with a P-MOSFET).
- [x] **GPS watchdog:** done 2026-12-30 (+170 B flash, +1 B RAM; not tested on the board yet): `gpsReset()`
      (`gps.cpp`) when **no sentence passed the checksum for 60 s** — `passedChecksum` is already sampled per 10 s
      in `gpsUpdate()` → 6 periods in a row with no increase. Normally ≥ 2 valid sentences per second arrive even
      without a fix (sentences with empty fields), so it fires only for a hung / disconnected module.
      Sends **"cold start + HW reset"** (the hardest one — only one kind, kept small; clears the module's stored
      data, so the first fix takes ≥ 30 s, the RTC keeps the time meanwhile), `delay(1000)`, then
      `gpsMinimalSentences()` again (blocks ~1.2 s in total, watchdog 8 s). Serial: `GPS: module reset`.
      Repeats every ~60 s while nothing valid arrives — harmless; a frozen module or a wiring problem shows GPS FAIL,
      only a power cycle helps. Not done (code size for a rarely used feature): back-off, hot → cold escalation.
- [x] Valid sentences arrive but **no verified fix for a long time** → the same `gpsReset()` (cold + HW).
      Done 2026-12-30: 20000 stats periods (~2.3 days, `noFixPeriods`), zeroed in the stats block when
      `nowTS - verifiedTS < 10000` (a verified fix in the last period, same style as `silentPeriods`);
      repeats every ~2.3 days while there is no fix; +100 B flash, +2 B RAM. A long limit on purpose: no fix
      is usually bad reception (a reset doesn't help), the RTC keeps the time for months, and a cold reset
      only discards ephemerides that are stale after days anyway.
      Possible −44 B: zero it in `gpsRmcGgaMatch()` instead (the 32-bit subtract + compare is ~52 B on AVR,
      two `sts` are 8 B); kept the more readable variant for now.
- [ ] Possible saving (est. 60–90 B, not measured): `gpsHdopFresh` / `gpsFixFresh` use `gps.*.age()` — each
      calls `millis()` and does a 32-bit subtract + compare. Derive both from `verifiedAge` (already computed
      in `gpsUpdate()`); the meaning changes from "any sentence" to "verified RMC × GGA fix".
- [x] Count GPS resets: `gpsNumResets` (RAM, since the start), `GPS resety` on screen 0x31 (the free 4th line).
      Done 2026-12-30: +74 B flash, +2 B RAM.
- [x] Add reset keys to `tools/gps_passthrough` (hot / cold start) to see how fast the module gets a fix again.
      Done 2026-12-30: `c` = cold (the same command as SolarTimer), `r` = hot.

### 5. Watchdog & diagnostics
- [x] Watchdog during run: `wdt_enable(WDTO_8S)` in `setup()`, `wdt_reset()` in `loop()`
      (nano_new = Optiboot handles WDT reset fine). Done 2026-12-28 as `FEATURE_WATCHDOG`, tested.
- [x] Persistent statistics + diagnostic screens (2026-12-28/29): total uptime, cold / warm starts,
      I²C timeouts, GPS checksum errors, RTC battery test — see
      [Persistent statistics & diagnostics](#persistent-statistics--diagnostics).
- [x] **Fix the cut-off of big numbers on `restart pred`** (diagnostic screen "since restart"): the 12-char label
      + space leave 7 chars for the value, "1000 dni" (from ~2.7 years without a restart) didn't fit.
      Done 2026-12-29 (+54 B): `printDelay()` shows from 1000 days years with 2 decimals, "2.73 let" (integer math:
      value / hundredths of a year, `printFixed()` with 2 decimals, truncated; year = 365.25 days: 1/100 = 315576 s, an exact integer). Label shortened to
      `reset pred` (10 chars + space -> 9 chars for the value): fits up to "99.99 let" (100 years). "2r 270d" (years + days) measured +140..178 B.
- [ ] Record the reset cause — not planned (2026-12-30): costs code and adds nothing in operation, where only
      two causes happen: a power cut (= `studene starty`) or the watchdog (= `teple starty`). Original note: (partly: warm starts are counted, but not why — watchdog / button / upload): Optiboot 4.4 (nano_new) reads and clears MCUSR and doesn't pass it to the sketch,
      so the sketch can't see WDRF. Use WDT "interrupt + reset" mode: in the WDT ISR write to internal EEPROM
      (the ATmega328P's own 1 KB EEPROM via `<avr/eeprom.h>` — independent of I²C; currently unused,
      config lives in the external AT24C32 at 0x57; use `eeprom_update_*`, only on reset, never in `loop()`)
      "watchdog", a counter and the current program phase (variable updated in `loop()`: RTC read, LCD write, GPS…),
      so it shows *where* it hung. Show it on the display / serial after restart.
      (Simpler alternative: `.noinit` RAM marker — survives WDT/soft reset, not power loss.)
- After a watchdog reset keep the normal start (with `FEATURE_SWITCH_DELAY` incl. the delay) — do NOT switch on
  immediately, see [Switch delay](#switch-delay).

### 6. Possible features
- [ ] **Separate sun altitude for switch-ON and switch-OFF** (SLUNCE ZAP / SLUNCE VYP).
      Not planned (2026-12-30): light measurements found one sun altitude setting that works subjectively right
      for both switch-ON and switch-OFF.
      Observation: with −2.5° the evening switch-on feels right, but the morning switch-off feels late.
      The code is symmetric (`switch.cpp` `calculateSwitchTimes` passes the same `SUNRISESET_STD_ALTITUDE + switchSunAltitude_x10/10`
      to `sunEvent()` for sunset and sunrise), so it's perception (eyes dark-adapted in the morning,
      different sky/horizon in the east) — twilight switches often have two thresholds for this reason.
      - Prefer an altitude over a time offset: a fixed number of minutes means a different light level
        across the year (at 50° N the sun near the horizon moves 1° in ≈ 6.2 min at the equinoxes,
        ≈ 7.9 min at the solstices).
      - Keep ZPOŽDĚNÍ (`switchTimeDelay`) unchanged — it staggers several timers, it's not a light offset
        (see [Switch delay](#switch-delay)).
      - Changes: new `config.switchOffSunAltitude_x10` (EEPROM layout changes → config resets once,
        or migrate: copy the current value to both); pass it to the switch-off call `sunEvent(swOffDay, 1, …)`
        in `switch.cpp` (the NaN fallback follows the passed altitude); one more setting in `buttons.cpp` + `display.cpp`;
        front panel label: two lines instead of "SLUNCE = …". A few tens of bytes of flash.
        Could be a compile-time feature (`FEATURE_SEPARATE_OFF_ALTITUDE`, see [compile-time features](#compile-time-features)).
      - To switch off earlier in the morning, set a LOWER OFF altitude (e.g. −3.5°); 1° ≈ 6–8 min.
- [ ] **Version for a 16×2 display** (cheaper/smaller). The size is already in `LCD_COLS` / `LCD_ROWS`
      (`globals.h`), the line helpers follow it. Still needed: own screen layouts in `display.cpp` — today
      4 lines per screen at fixed positions for 20 chars (e.g. date + time, "slunce -2.5 stupne",
      "zapad 16:05-07:58", lat/lon "gps: 50.0000,14.5800" = 20 chars) → e.g. 2 lines per sub-screen, shorter
      labels, positions as constants or `#if LCD_COLS == 16` branches; the "ZAPNUTI ZA" line; a compile-time
      switch (e.g. `FEATURE_LCD_16X2`) setting the constants and the layouts. RAM: the shadow buffer shrinks to 32 B.
      Row addresses are handled by the LCD library (`setCursor`).
- [ ] **RTC battery voltage measurement** (find a weak battery during normal operation). The device runs on mains
      practically all the time, and while VCC is on, the DS3231 runs from VCC and knows nothing about the battery
      (no voltage register; OSF is set only when the clock really stops). The current diagnostic test
      "RTC baterie" (`rtcBatteryTest()`, 2026-12-28) therefore finds a dead battery only after a power cut
      (OSF at the next power-up; the result survives restarts in `.noinit` RAM), plus the battery mode switched
      off (EOSC bit) at any time.
      - HW: battery + (on the RTC module) → 1 MΩ → a free analog pin (A0–A3), 100 nF from the pin to GND.
        The resistor is needed: without it the battery would feed the unpowered Arduino through the pin's
        protection diodes and drain quickly; with 1 MΩ the leak is ~3 µA (about the DS3231's own battery current).
        The capacitor gives the ADC a low-impedance source despite the 1 MΩ.
      - **Drawback: the RTC module sits in a connector** and the battery is not on its header (ZS-042: 32K, SQW,
        SCL, SDA, VCC, GND) → a wire from the battery holder straight to the Arduino, and the module can no longer
        be simply pulled out and swapped. Routing it through the unused 32K/SQW header pin would need cutting
        that pin's trace to the DS3231 and removing its pull-up on the module (and the same on any spare module)
        → probably not worth it: a DS3231 battery lasts years and a dead one shows after the first power cut
        (test above; without the display: no time after power-up until the GPS gets a fix).
      - Check the module first: the common ZS-042 "charges" the battery from VCC (resistor + diode) — harmful for
        a CR2032, and the pin would measure the charger instead of the battery → cut that path (remove the diode
        or the resistor next to the battery holder).
      - SW: `analogRead()` against the 5 V reference (or the internal 1.1 V with a divider), show e.g.
        "RTC baterie 2.95V" on the diagnostic screen, FAIL below ~2.5 V (a new CR2032 has ~3.0–3.2 V).
        Also update the wiring diagram (SVG).
      - Alternative (not recommended): power the DS3231 from a GPIO and cut VCC for a few seconds now and then
        = a real test of running on the battery; but the module's LED and pull-ups load the pin, and a nearly
        dead battery still lasts a few seconds.
- [ ] Front panel label: remove the ZPOŽDĚNÍ line — the switch delay is off by default since 2026-12-25
      (keep a variant with it for builds with `FEATURE_SWITCH_DELAY`).
- [ ] Front panel label: the drawing measures the angle to the sun's centre, but the setting is relative
      to the official sunset/sunrise (upper limb on the horizon incl. refraction = centre at −0.833°;
      −2.5° setting = centre at −3.33°). Fix the drawing (line to the upper limb, or text
      "0° = západ/východ slunce" instead of "horizont 0°"); keep the calculation as is.
      Interpreting the value as the centre altitude would switch ON 5–6.5 min earlier and OFF 5–6.5 min later.
- [x] **`printFloat`: print NaN / ±Inf** (debug safety net). **Done 2026-12-30**: the combined `isfinite`
      test with `F()` strings, +82 B flash (28064 → 28146 B), RAM unchanged (1145 B). Original notes: Both checks are commented out in `print.cpp`
      (decided 2026-12-25). Today's callers — lat/lon, sun altitude — are always finite, so nothing is lost
      in normal operation. The NaN check was originally added (commit `05a26c5`) for the debug prints of
      `sunset`/`sunrise` in `gps.cpp` (removed 2026-12-26 with the sun event refactor, see git history): SolarCalculator returns NaN when the sun doesn't
      reach the set altitude that day (polar night/day; at 50° N below ~−16.5° in June, above ~+16.5° in
      December). Without the check a NaN/Inf prints garbage digits → **re-enable it together with those
      debug prints.** (The NaN handling in `sunEvent()` / `hoursToDateTime()` is separate and stays.)
      **Measured 2026-12-25** (with `-mcall-prologues`, against the build without any check, 28678 B / 1645 B):
      | variant | flash | RAM |
      |---|---|---|
      | NaN only (the commented-out `isnan` block) | +34 B | +4 B |
      | NaN + ±Inf, two separate blocks (as commented out) | +130 B | +14 B |
      | **NaN + ±Inf, one combined test** (below) | **+82 B** | +14 B |
      ```cpp
      if (!isfinite(value))
          return printString(buf, isnan(value) ? "NaN" : value < 0 ? "-Inf" : "+Inf", reserve, terminate);
      ```
      A finite value passes a single test, and there is one early exit instead of two. The RAM is the string
      literals (`"NaN"`, `"-Inf"`, `"+Inf"`) — gone once `printString` reads from flash (section 2a, display
      strings out of RAM). Could also be wrapped in `#ifdef DEBUG_SERIAL` (section 2a).
      Today's callers can't get NaN (lat/lon from GPS or CRC-checked config, sun altitude is an int); the setting
      allows ±90°, so a NaN from SolarCalculator is possible only in the (handled) sun event calculation.
