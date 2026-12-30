/*
 * Includes for global variables of solar timer project
 *
 * SolarTimer
 * Timer switch for Arduino (fits Arduino Nano) that turns night lights
 * (like street lamps or decorative lighting) on/off depending on sunset/sunrise
 * at actual geo position. With GPS and RTC.
 *
 * Copyright (C) 2025 by Štěpán Škrob. Licensed under GNU GPL v3.0 license.
 * https://github.com/solamyl/SolarTimer
 */

#pragma once
#ifndef __SOLARTIMER_GLOBALS_H__
#define __SOLARTIMER_GLOBALS_H__


// ======== version ========
// shown on the version screen (display.cpp); a "literal" macro, so it can be printed as F(APP_VERSION) -
// in flash only, no RAM (each F() use is its own copy in flash - it is used once)
#define APP_VERSION "SolarTimer v1.3.0"


// ======== compile-time features ========
// Comment out / uncomment to leave a feature out of the build or put it in.
// Keep them here (one place). Possible but unused: platformio.ini build_flags = ${env.build_flags} -D FEATURE_...

// ----------

// FEATURE_LCD_UTF8 - LCD output through the UTF-8 machinery of the LCDI2C_Multilingual library
//   ON:  lcd is LCDI2C_Generic, lines go through lcd.println() (UTF-8 decoding, word wrap).
//        Needed only for display texts with diacritics (+ a matching language class of the library).
//   OFF: lcd is the plain LCDI2C base class, lines are written as raw ASCII bytes
//        (setCursor + write per char). Saves ~1.5 KB flash, 18 B RAM.
//        All display texts must be plain ASCII (no diacritics), lines are max LCD_COLS chars.
//#define FEATURE_LCD_UTF8

// ----------

// FEATURE_SWITCH_DELAY - switch delay (ZPOZDENI) for staggering several timers in one switchboard
//   ON:  the relay switches config.switchTimeDelay seconds after the computed time (also after power-up),
//        so several timers side by side don't switch at once; screen "zpozdeni" + +/- buttons to set it.
//   OFF: the relay switches right at the computed time, no "zpozdeni" screen. Saves ~500 B flash.
//        config.switchTimeDelay stays in Config_s (EEPROM layout unchanged, config stays valid), unused.
//#define FEATURE_SWITCH_DELAY

// ----------

// FEATURE_LCD_INIT_REIMPLEMENTATION - how lcdReinit() (display.cpp) gets the display back in sync
//   (after an I2C timeout at once + once in ~17 h for sure; a lost half of a byte shifts every next byte -> garbage)
//   ON:  own reimplementation of lcd.init() (the HD44780 init sequence), ~11 ms, no blink
//        (the content stays, it is just redrawn).
//        Written for the current LCDI2C library + PCF8574 I2C backpack wiring: P0=RS, P1=RW, P2=E,
//        P3=backlight, P4-P7=data. Another library/backpack with a different wiring -> turn OFF (or fix lcdNibble()).
//   OFF: lcd.init() from the library - always matches the library, but there is delay(1000) inside (+ 50 ms)
//        and clear(): the program stands ~1.1 s (GPS data lost, buttons dead), the display blinks.
//        Saves ~100 B flash.
#define FEATURE_LCD_INIT_REIMPLEMENTATION

// ----------

// FEATURE_WATCHDOG - hardware watchdog: resets the Arduino when the program hangs (loop() not run for 8 s)
//   ON:  last resort if the program freezes despite the I2C timeout (i2c.cpp). After the reset it starts as after
//        a power-up: the relay is off for a few seconds, then it switches by the normal rules (incl. switch delay).
//        ONLY with the new bootloader (env nano_new, Optiboot): the old Nano bootloader doesn't turn the watchdog
//        off after a watchdog reset -> it resets again and again, the program never starts (until a power cycle).
//        (The RESET procedure (buttons.cpp) restarts through the watchdog too - also with this feature OFF.)
//   OFF: a frozen program stays frozen until a power cycle. Saves ~50 B flash.
#define FEATURE_WATCHDOG

// ----------


#include <TinyGPSPlus.h>
#include <uRTCLib.h>
#include <at24c32.h>
#include <LCDI2C_Generic.h>
#include <Mini_Button.h>
#include <SoftwareSerial.h>

#include "DateTime.h"
//#include "display.h"
//#include "eeprom.h"


// *** main.cpp ***
// The TinyGPSPlus object
extern TinyGPSPlus gps;
// serial port to the GPS module
extern SoftwareSerial gpsSerial;

// uRTCLib rtc;
extern uRTCLib rtc;

// eeprom memory 4096 bytes
extern AT24C32 eeprom;

// lcd display (class depends on FEATURE_LCD_UTF8)
// display size - used by lcd (main.cpp) and the line helpers in display.cpp (blankLine, lcdLine, shadow buffer)
// NOTE: the screen layouts in display.cpp (fixed positions like buf + 12, 4 lines per screen) are made for 20x4,
// another size (e.g. 16x2) needs its own layouts - changing these constants alone is not enough
constexpr uint8_t LCD_COLS = 20; // chars per line
constexpr uint8_t LCD_ROWS = 4;  // lines
constexpr uint8_t LCD_I2C_ADDR = 0x27; // I2C address of the display's PCF8574 expander

// size of a line buffer char buf[] in display.cpp: LCD_COLS + '\0' + margin for a value longer than its field
constexpr uint8_t LCD_BUF_SIZE = 32;
static_assert(LCD_BUF_SIZE > LCD_COLS, "LCD_BUF_SIZE must hold a whole line + '\\0'");

#ifdef FEATURE_LCD_UTF8
typedef LCDI2C_Generic LcdDisplay;
#else
typedef LCDI2C LcdDisplay;
#endif
extern LcdDisplay lcd;

// buttons
extern Button buttonSelect;
extern AutoRepeatButton buttonPlus;
extern AutoRepeatButton buttonMinus;
extern LongPressDetector detectReset;

// uptime counter (secs)
extern unsigned long uptimeSecs;


// *** buttons.cpp ***
// method for handling buttons to be called often for being responsive
void handleButtons();


// *** gps.cpp ***
// GPS data are "fresh" if received within this time [ms] (NMEA sentences every 1 s, one lost one is tolerated).
// TinyGPS++ isValid() never clears (once valid, valid forever) -> check age(); age() of a never valid value is
// ULONG_MAX, so "age() < GPS_FRESH_MS" alone covers isValid() too.
// gps.location is committed only from sentences with a fix (RMC 'A' / GGA quality > 0) -> fresh location = fix now;
// hdop, satellites, date, time are committed from every sentence, with or without a fix.
constexpr uint16_t GPS_FRESH_MS = 2000;

extern unsigned long datetimeSetTS; // last time of setting clocks
extern bool gpsHdopFresh; // fresh GGA data (hdop + satellites) - updated by gpsUpdate() every second (GPS_FRESH_MS)
extern bool gpsFixFresh;  // fresh location = GPS has a fix now - updated by gpsUpdate() every second

// number of GPS module resets since last restart (diagnostic screen)
extern uint16_t gpsNumResets;
// number of RMC/GGA mismatches since last restart (diagnostic screen)
extern uint16_t gpsNumMismatches;

// read all characters waiting in the GPS serial buffer and feed them to the NMEA parser
// call it during long operations too (LCD redraw ~300 ms, sun calculation): the SoftwareSerial RX buffer
// (64 B) is full in ~67 ms at 9600 Bd, the rest of the NMEA data would be lost (checksum errors)
void gpsPoll();

// GPS: turn off the NMEA sentences not used (only RMC + GGA) - in setup(), waits until 1 s after power-up
void gpsMinimalSentences();
// once per second: reception stats, fresh flags, resync of the RTC time and the stored position
// returns: 0=OK, -1=err no gps signal, +1=sync not necessary, +2=not good conditions for resync
int gpsUpdate(const DateTime& nowUtc);
// test if GPS is responding
// return: 0=OK, -1=error
int gpsTest();


// *** i2c.cpp ***
// I2C timeout [us]: a transfer stuck e.g. by a spike from the contactor ends after this time instead of hanging
// forever (SMBus minimum time-out, the same as tools/stress_test); see i2cCheck()
constexpr uint32_t I2C_TIMEOUT_US = 25000;
// number of I2C timeouts since restart (stops at 65535)
extern uint16_t i2cNumTimeouts;

// set the I2C timeout - call in setup() before the first I2C transfer
void i2cInit();
// check the I2C timeout flag, after a timeout: count it, release the bus (bus clear) and resync the display
// call after I2C operations (pollInputs() in loop(), lcdLine() after every char)
// return: true = there was a timeout (the operations since the last check may have failed)
bool i2cCheck();


// *** print.cpp ***
// common parameters of the print functions:
// reserve   - how many places to reserve for right-aligning the output (pad with spaces)
// terminate - true = write '\0' after the output (complete string),
//             false = no '\0', e.g. to write into the middle of a line prefilled by blankLine()

// print fixed-point number (value / 10^decimals) into char buf[], e.g. (-25, 1) -> "-2.5"
// common formatter behind printInt() and printFloat(); use directly for "x10" style integers
// returns: length of the output string stored in buf
int printFixed(char * buf, long value, int8_t decimals=0, bool forceSign=false, int8_t reserve=0, bool terminate=true);

// print integer number into char buf[]
// buf - must be long enough to store the number
// value - a number to print
// reserve - how many places to reserve for right-aligning the number
// returns: length of the output string stored in buf
int printInt(char * buf, int value, bool forceSign=false, int8_t reserve=0, bool terminate=true);

// print float number into char buf[] (scaled + rounded, then printFixed)
// buf - must be long enough to store the number
// value - a number to print
// precision - how many decimal places
// reserve - how many places to reserve for right-aligning the number
// returns: length of the output string stored in buf
int printFloat(char * buf, float value, int8_t precision=1, bool forceSign=false, int8_t reserve=0, bool terminate=true);

// copy string into char buf
// returns: length of the output string stored in buf
int printString(char * buf, const char * value, int8_t reserve=0, bool terminate=true);
// the same for a string in flash: printString(buf, F("text"), ...) - saves RAM (a plain "text" is copied to RAM)
int printString(char * buf, const __FlashStringHelper * value, int8_t reserve=0, bool terminate=true);

// print delay (secs) in form from secs to days, from 1000 days years with 2 decimals ("2.73 let")
// returns: length of the output string stored in buf
int printDelay(char * buf, unsigned long value, int8_t reserve=0, bool terminate=true);

// print date in the form dd.mm.yyyy
// precision - 1=dd., 2=dd.mm., 3=dd.mm.yyyy
// returns: number of bytes produced (always 10)
int printDate(char * buf, const DateTime& date, int8_t precision=3, bool terminate=true);

// print time in the form of hh:mm:ss
// precision - 1=hh, 2=hh:mm, 3=hh:mm:ss
// returns: length of the output string stored in buf
int printTime(char * buf, const DateTime& time, int8_t precision=3, bool terminate=true);

// print date and time in form of dd.mm.yyyy hh:mm:ss
int printDateTime(char * buf, const DateTime& datetime, int8_t precision=3, bool terminate=true);


// *** rtc.cpp ***
// init the RTC in setup(): DS3231 model, battery mode on, after a stopped clock (power cut with a dead battery)
// reset the time; sets rtcBatteryFailed (eeprom.h) - call after statsStart(), which clears it at a power-up
void rtcInit();
// reset the RTC time to 01.01.2000 00:00:00 = "not set" (no switching until the next GPS resync)
void rtcReset();
// set the RTC to the given time (UTC), read it back and compare
// return: true = written and verified, false = the read-back time differs (corrupted write)
bool rtcSet(const DateTime& t);
// return RTC current time (UTC) using DateTime object (from the last rtc.refresh(); invalid date -> 01.01.2000)
DateTime rtcCurrentTime();
// conversion to localtime
// input: utc
// output: time adjusted to TZ and DST
DateTime localDateTime(const DateTime& dt);
// test if realtime clock is responding
// return: 0=OK, -1=error
int rtcTest();
// test of the RTC battery backup: rtcBatteryFailed (from the last power-up) or the battery mode switched off (EOSC bit,
// read by the last rtc.refresh() - call after rtcTest()); a weak battery is found only after a power cut + restart
// return: 0=OK, -1=error
int rtcBatteryTest();


// *** switch.cpp ***
extern DateTime sunsetTimeLocal; // sunset today localtime
extern DateTime sunriseTimeLocal; // sunrise next day localtime
extern DateTime switchOnTimeUtc; // this day evening utc
extern DateTime switchOnTimeLocal; // this day evening localtime
extern DateTime switchOffTimeUtc; // next day morning utc
extern DateTime switchOffTimeLocal; // next day morning localtime

// initialize switch pin for output
void initSwitch();
// calc all the dates
// inputs: force - recalc even if it was recalculated shortly
// returns: 0=OK, -1=err/problem, +1=not necessary
int calculateSwitchTimes(const DateTime& nowUtc, bool force=false);
// check switch status
// returns: the real inspected state of the switch (true=ON, false=OFF)
bool checkSwitch(const DateTime& nowUtc);

// return number of seconds to the nearest switch to the given state
// state = true for switch-ON, false for switch-OFF
// a negative value on return = already was switched
long timeToSwitch(const DateTime& nowUtc, bool state);


#endif // __SOLARTIMER_GLOBALS_H__
