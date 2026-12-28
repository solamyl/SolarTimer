/*
 * Relay / contactor stress test - test tool for SolarTimer
 *
 * Switches the relay on/off in short intervals (it drives the contactor coil, like in the switchboard)
 * and meanwhile all the time:
 *   - reads I2C: RTC time (DS3231 0x68), EEPROM (AT24C32 0x57), LCD ping (PCF8574 0x27),
 *     optionally (key w) writes + reads back a test pattern in the RTC alarm 2 registers, writes stats to the LCD,
 *   - reads the GPS (all NMEA sentences, they are turned on at start) and checks every checksum.
 * Every error is counted and also counted as "near switch" if it came within NEAR_MS after a relay edge -
 * that shows whether the errors are caused by the switching.
 *
 * Same wiring as SolarTimer: relay D12 (LOW = ON), GPS TX -> D4, GPS RX <- D3 (9600 Bd),
 * I2C on A4 (SDA) / A5 (SCL). The on-board LED (D13) blinks while loop() runs - if it stops, the program hung.
 *
 * What is checked (nothing here wears out the EEPROM - it is only read):
 *   RTC read      7 time registers: BCD ranges valid, time doesn't jump (only +0 or +1 s between reads)
 *   RTC write     OFF by default (key w): alarm 2 registers 0x0B..0x0D: write a pattern, read it back, compare
 *                 (DS3231 registers have unlimited writes; SolarTimer doesn't use alarm 2; skipped if the
 *                 alarm 2 interrupt A2IE is on). A write corrupted by a glitch can land in the TIME registers
 *                 (seen 2026-12-28 when SDA/SCL was held on GND for 1 s: date became 00.00.00) - then upload
 *                 SolarTimer, it sees the invalid date (year 2000) and sets the clock at the next GPS fix.
 *                 That's why only reads by default - SolarTimer writes the RTC only rarely (GPS resync)
 *   EEPROM        bytes 0..63 (the config is at 0..15) read 16 B at a time, compared with the first read
 *   LCD           address ping (no data -> outputs unchanged) + one stats line written every 250 ms
 *                 (a garbled display = corrupted writes, the program can't detect it itself)
 *   GPS           checksum of every sentence, garbage chars, too long / cut sentences;
 *                 RX buffer overflow = chars dropped: an error too (SolarTimer reads the GPS and writes the LCD
 *                 the same way, so it would lose the sentence), counted separately from bad CRC, because the
 *                 cause is slow polling, not interference; the sentence hit by it is discarded (not counted
 *                 twice). maxGap = longest time between two GPS buffer reads (over ~67 ms the 64 B buffer
 *                 can overflow)
 *                 Sentences: like SolarTimer only RMC + GGA (key g = all sentences, ~4x more data - then the
 *                 SoftwareSerial interrupt takes most of the CPU during the burst and overflows are expected)
 * I2C error kinds: timeout (bus hung, Wire timeout 25 ms, after it SDA is checked and the bus cleared if
 * a slave holds SDA low), NACK (device didn't answer), short read, bad data (ACKed, but wrong value).
 *
 * Keys in the Serial Monitor (send with Enter):
 *   1..6   relay period (on time = off time): 0.1 / 0.2 / 0.5 / 1 / 2 / 5 s   (default 4 = 1 s)
 *   p      pause / resume switching (relay OFF while paused) - compare error counts with and without it
 *   r      reset the counters
 *   t      I2C timeout on/off - OFF = like SolarTimer now: a hung bus freezes the program (LED stops)
 *   v      print every error line on/off (on by default, max 20 lines per 10 s)
 *   g      GPS sentences: RMC + GGA only (default, like SolarTimer) / all
 *   w      RTC write test off (default, RTC only read) / on - LCD shows "W!" while on
 *   l      re-init the LCD (lcd.init) - if a garbled display gets fine again, the LCD controller got out of
 *          step (4-bit mode, half a byte lost/extra) - writes can't be checked, only seen on the display
 *   h      help
 * Every 10 s one stats line: counts for the last 10 s and totals.
 *
 * At start the number of resets since power-on is printed (also "rst" on the LCD) - any reset (watchdog, reset
 * button, upload, supply dip) increments it. The reset cause is not shown: Optiboot 4.4 (nano_new) clears the
 * reset flags (MCUSR) and doesn't pass them to the sketch.
 * Watchdog (2 s): optional, off by default (a freeze stays visible - LED stops); only with the new bootloader:
 * uncomment build_flags = -D USE_WATCHDOG in env nano_new, see platformio.ini.
 *
 * Contactor wear: 1 s period = 1800 switchings per hour. Contactors are made for millions of mechanical
 * operations, but switching a load wears the contacts much faster - test without the lamps connected,
 * or with a short period only for a short time.
 *
 * Serial Monitor: 115200 Bd. Upload it, run the test, then upload SolarTimer again.
 */

#include <Arduino.h>
#include <Wire.h>
#include <SoftwareSerial.h>
#include <LCDI2C_Generic.h>
#include <avr/wdt.h>
#include "stress_test.h" // Dev, Err, Stats

// ===== settings
constexpr uint8_t RELAY_PIN = 12;        // LOW = relay ON
constexpr uint8_t LED_PIN = 13;          // heartbeat
constexpr uint8_t RTC_ADDR = 0x68;
constexpr uint8_t EEPROM_ADDR = 0x57;
constexpr uint8_t LCD_ADDR = 0x27;
constexpr uint32_t I2C_TIMEOUT_US = 25000; // SMBus minimum time-out
constexpr uint16_t NEAR_MS = 300;        // error within this time after a relay edge = "near switch"
constexpr uint16_t STATS_MS = 10000;     // stats line period
constexpr uint8_t MAX_ERR_LINES = 20;    // error lines per stats period
constexpr uint8_t EEPROM_SNAP = 64;      // checked EEPROM bytes (from address 0)
const uint16_t periods[] = {100, 200, 500, 1000, 2000, 5000}; // relay on/off time [ms], keys 1..6

SoftwareSerial ss(4/*RXpin*/, 3/*TXpin*/);
LCDI2C lcd(LCD_ADDR, 20, 4);

// ===== watchdog off right after a reset (before the C runtime starts): after a watchdog reset it stays on
// with a 16 ms timeout (Optiboot turns it off too, this is for sure)
void earlyInit() __attribute__((naked, used, section(".init3")));
void earlyInit()
{
    MCUSR = 0; // WDRF must be cleared, otherwise the watchdog can't be turned off
    wdt_disable();
}
// resets since the last power-on (.noinit = survives resets; after a power cut the RAM is random -> the magic
// doesn't match -> counting starts again)
struct Persist { uint16_t magic; uint16_t resets; } persist __attribute__((section(".noinit")));

// ===== counters
const char * const devName[D_COUNT] = {"RTC", "RTCw", "EEP", "LCD"};
const char * const errName[E_COUNT] = {"ok", "too long", "NACK addr", "NACK data", "other", "TIMEOUT", "short read", "BAD DATA"};
Stats total, period;

// ===== state
uint8_t periodIdx = 3;
bool paused = false;
bool relayOn = false;
unsigned long nextEdgeMs = 0;
unsigned long lastEdgeMs = 0;
bool timeoutOn = true;
bool verbose = true;
bool rtcWrite = false; // RTC write test (key w); off = only reads, a corrupted write can't spoil the RTC time
uint8_t errLines = 0;

uint8_t eepSnap[EEPROM_SNAP];
bool eepSnapValid = false;
int32_t lastRtcSecs = -1;   // last RTC time of day [s], -1 = unknown
uint8_t rtcwPattern = 0;


static void addOk(Dev d) { total.ok[d]++; period.ok[d]++; }


// ===== GPS: NMEA parser with checksum check
char gpsBuf[84];      // current sentence (for printing a bad one)
uint8_t gpsLen = 0;
uint8_t gpsState = 0; // 0 = waiting for '$', 1 = body, 2 = checksum hi, 3 = checksum lo
uint8_t gpsCs = 0;
uint8_t gpsCsRead = 0;

static int8_t hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void gpsError(bool crc, const char *why)
{
    bool near = millis() - lastEdgeMs < NEAR_MS && total.switches > 0;
    if (crc) { total.gpsBadCrc++; period.gpsBadCrc++; }
    else { total.gpsBadFormat++; period.gpsBadFormat++; }
    if (near) { total.gpsNear++; period.gpsNear++; }
    if (verbose && errLines < MAX_ERR_LINES) {
        errLines++;
        gpsBuf[gpsLen] = '\0';
        Serial.print(F("! GPS "));
        Serial.print(why);
        Serial.print(near ? F(" NEAR SWITCH: $") : F(": $"));
        Serial.println(gpsBuf);
    }
    gpsState = 0;
}

static void gpsChar(char c)
{
    total.gpsChars++; period.gpsChars++;
    if (c == '$') {
        if (gpsState != 0)
            gpsError(false, "cut sentence");
        gpsState = 1; gpsLen = 0; gpsCs = 0;
        return;
    }
    if (gpsState == 0)
        return; // between sentences (CR LF)
    if (gpsState == 1) {
        if (c == '*') { gpsState = 2; return; }
        if (c < 0x20 || c > 0x7E) { gpsError(false, "garbage char"); return; }
        if (gpsLen >= sizeof(gpsBuf) - 1) { gpsError(false, "too long"); return; }
        gpsBuf[gpsLen++] = c;
        gpsCs ^= static_cast<uint8_t>(c);
        return;
    }
    int8_t v = hexVal(c);
    if (v < 0) { gpsError(false, "bad checksum chars"); return; }
    if (gpsState == 2) { gpsCsRead = v << 4; gpsState = 3; return; }
    gpsCsRead |= v;
    if (gpsCsRead == gpsCs) { total.gpsOk++; period.gpsOk++; gpsState = 0; }
    else gpsError(true, "BAD CRC");
}

static void pollGps()
{
    static unsigned long lastPollMs = 0;
    unsigned long now = millis();
    uint16_t gap = now - lastPollMs;
    lastPollMs = now;
    if (gap > period.maxGapMs) period.maxGapMs = gap;
    if (gap > total.maxGapMs) total.maxGapMs = gap;

    // buffer was full -> chars after the buffered ones were dropped; read the buffered ones, then discard
    // the sentence still in progress (its continuation is missing) - not an error of the GPS line
    bool ovf = ss.overflow();
    while (ss.available())
        gpsChar(ss.read());
    if (ovf) {
        bool near = millis() - lastEdgeMs < NEAR_MS && total.switches > 0;
        total.gpsOverflow++; period.gpsOverflow++;
        if (near) { total.gpsNear++; period.gpsNear++; }
        if (verbose && errLines < MAX_ERR_LINES) {
            errLines++;
            Serial.print(F("! GPS OVERFLOW (chars dropped, buffer not read for ")); Serial.print(gap);
            Serial.print(near ? F(" ms) NEAR SWITCH") : F(" ms)"));
            if (gpsState != 0) { gpsBuf[gpsLen] = '\0'; Serial.print(F(": $")); Serial.print(gpsBuf); }
            Serial.println();
        }
        gpsState = 0; // the rest of the sentence is missing -> discarded (counted once, as the overflow)
    }
}

// send "$<body>*<checksum>\r\n" to the GPS
static void sendNmea(const char *body)
{
    uint8_t cs = 0;
    for (const char *p = body; *p; ++p)
        cs ^= static_cast<uint8_t>(*p);
    char tail[6];
    snprintf(tail, sizeof(tail), "*%02X\r\n", cs);
    ss.print('$'); ss.print(body); ss.print(tail);
    delay(50);
}


// RMC + GGA only like SolarTimer (gpsAll = false), or all sentences (u-blox $PUBX,40, rate on UART1)
bool gpsAll = false;
static void gpsSentences()
{
    const char * const msgs[] = {"GSV", "GSA", "VTG", "GLL"};
    char body[28];
    for (const char *m : msgs) {
        snprintf(body, sizeof(body), "PUBX,40,%s,0,%d,0,0,0,0", m, gpsAll ? 1 : 0);
        sendNmea(body);
    }
}


// ===== I2C
static void i2cBegin()
{
    Wire.begin();
    if (timeoutOn) Wire.setWireTimeout(I2C_TIMEOUT_US, true);
    else Wire.setWireTimeout(0, false);
}

// slave holds SDA low (stopped in the middle of a byte) -> up to 9 SCL pulses + STOP, then Wire again
static void busClear()
{
    TWCR = 0; // TWI off, pins back to normal I/O
    pinMode(SDA, INPUT);
    pinMode(SCL, INPUT); // external 4.7k pull-ups
    for (uint8_t i = 0; i < 9 && digitalRead(SDA) == LOW; i++) {
        pinMode(SCL, OUTPUT); // PORT bit is 0 -> drives low
        delayMicroseconds(5);
        pinMode(SCL, INPUT);
        delayMicroseconds(5);
    }
    pinMode(SDA, OUTPUT); // STOP: SDA low -> high while SCL is high
    delayMicroseconds(5);
    pinMode(SDA, INPUT);
    delayMicroseconds(5);
    i2cBegin();
}

static void i2cError(Dev d, uint8_t e, const char *info)
{
    bool near = millis() - lastEdgeMs < NEAR_MS && total.switches > 0;
    total.err[d]++; period.err[d]++;
    total.errKind[e]++; period.errKind[e]++;
    if (near) { total.i2cNear++; period.i2cNear++; }
    bool sdaLow = !(PINC & _BV(4)); // A4 = SDA (the pin level can be read even with TWI on)
    if (sdaLow) { total.busClears++; period.busClears++; }
    if (verbose && errLines < MAX_ERR_LINES) {
        errLines++;
        Serial.print(F("! I2C ")); Serial.print(devName[d]); Serial.print(' ');
        Serial.print(errName[e]);
        if (info) { Serial.print(' '); Serial.print(info); }
        Serial.print(F(", relay ")); Serial.print(relayOn ? F("ON") : F("OFF"));
        Serial.print(F(", ")); Serial.print(millis() - lastEdgeMs); Serial.print(F(" ms after switch"));
        if (near) Serial.print(F(" NEAR SWITCH"));
        if (sdaLow) Serial.print(F(", SDA held low -> bus clear"));
        Serial.println();
    }
    if (sdaLow)
        busClear();
}

static uint8_t endTx()
{
    uint8_t e = Wire.endTransmission();
    if (Wire.getWireTimeoutFlag()) { Wire.clearWireTimeoutFlag(); return E_TIMEOUT; }
    return e;
}

// write register address (1 or 2 bytes), then read n bytes; returns Err
static uint8_t i2cRead(uint8_t addr, uint16_t reg, bool reg16, uint8_t *buf, uint8_t n)
{
    Wire.beginTransmission(addr);
    if (reg16) Wire.write(static_cast<uint8_t>(reg >> 8));
    Wire.write(static_cast<uint8_t>(reg));
    uint8_t e = endTx();
    if (e) return e;
    uint8_t got = Wire.requestFrom(addr, n);
    if (Wire.getWireTimeoutFlag()) { Wire.clearWireTimeoutFlag(); return E_TIMEOUT; }
    if (got != n) { while (Wire.available()) Wire.read(); return E_SHORT; }
    for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
    return E_OK;
}

static bool bcdOk(uint8_t v, uint8_t max)
{
    return (v & 0x0F) <= 9 && (v >> 4) * 10 + (v & 0x0F) <= max;
}
static uint8_t bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }

static void testRtcRead()
{
    uint8_t r[7];
    uint8_t e = i2cRead(RTC_ADDR, 0, false, r, 7);
    if (e) { i2cError(D_RTC, e, nullptr); lastRtcSecs = -1; return; }
    uint8_t sec = r[0] & 0x7F, min = r[1] & 0x7F, hour = r[2] & 0x3F; // 24h mode (bit 6 = 0)
    if (!bcdOk(sec, 59) || !bcdOk(min, 59) || (r[2] & 0x40) || !bcdOk(hour, 23) || r[3] > 7/*day of week: SolarTimer writes 0..6 (0 = Sunday)*/
            || !bcdOk(r[4], 31) || r[4] == 0 || !bcdOk(r[5] & 0x1F, 12) || (r[5] & 0x1F) == 0 || !bcdOk(r[6], 99)) {
        char info[24];
        snprintf(info, sizeof(info), "%02X %02X %02X %02X %02X %02X %02X", r[0], r[1], r[2], r[3], r[4], r[5], r[6]);
        i2cError(D_RTC, E_BADDATA, info);
        lastRtcSecs = -1;
        return;
    }
    int32_t s = bcd(hour) * 3600l + bcd(min) * 60 + bcd(sec);
    if (lastRtcSecs >= 0 && s != lastRtcSecs && s != lastRtcSecs + 1 && !(s == 0 && lastRtcSecs == 86399l)) {
        char info[32];
        snprintf(info, sizeof(info), "time jump %ld -> %ld s", static_cast<long>(lastRtcSecs), static_cast<long>(s));
        i2cError(D_RTC, E_BADDATA, info);
        lastRtcSecs = -1; // next read starts again
        return;
    }
    lastRtcSecs = s;
    addOk(D_RTC);
}

static void testRtcWrite()
{
    uint8_t ctrl;
    uint8_t e = i2cRead(RTC_ADDR, 0x0E, false, &ctrl, 1);
    if (e) { i2cError(D_RTCW, e, "(control reg)"); return; }
    if (ctrl & 0x02) return; // alarm 2 interrupt on - don't touch the alarm (not the case in SolarTimer)

    rtcwPattern++;
    uint8_t w[3] = {rtcwPattern, static_cast<uint8_t>(rtcwPattern ^ 0x55), static_cast<uint8_t>(~rtcwPattern)};
    Wire.beginTransmission(RTC_ADDR);
    Wire.write(0x0B);
    Wire.write(w, 3);
    e = endTx();
    if (e) { i2cError(D_RTCW, e, "(write)"); return; }
    uint8_t r[3];
    e = i2cRead(RTC_ADDR, 0x0B, false, r, 3);
    if (e) { i2cError(D_RTCW, e, "(read back)"); return; }
    if (memcmp(w, r, 3) != 0) {
        char info[40];
        snprintf(info, sizeof(info), "wrote %02X %02X %02X read %02X %02X %02X", w[0], w[1], w[2], r[0], r[1], r[2]);
        i2cError(D_RTCW, E_BADDATA, info);
        return;
    }
    addOk(D_RTCW);
}

static void testEeprom()
{
    static uint8_t block = 0;
    uint8_t r[16];
    uint16_t a = block * 16;
    uint8_t e = i2cRead(EEPROM_ADDR, a, true, r, 16);
    if (e) { i2cError(D_EEP, e, nullptr); return; }
    if (!eepSnapValid) { // first read of each block = reference (taken at start, before the relay switches)
        memcpy(eepSnap + a, r, 16);
        if (++block >= EEPROM_SNAP / 16) { block = 0; eepSnapValid = true; }
        addOk(D_EEP);
        return;
    }
    if (memcmp(eepSnap + a, r, 16) != 0) {
        char info[24];
        uint8_t i = 0;
        while (eepSnap[a + i] == r[i]) i++;
        snprintf(info, sizeof(info), "addr %u: %02X != %02X", a + i, r[i], eepSnap[a + i]);
        i2cError(D_EEP, E_BADDATA, info);
    }
    else
        addOk(D_EEP);
    block = (block + 1) % (EEPROM_SNAP / 16);
}

static void testLcdPing()
{
    Wire.beginTransmission(LCD_ADDR);
    uint8_t e = endTx();
    if (e) i2cError(D_LCD, e, nullptr);
    else addOk(D_LCD);
}


// ===== output
static uint32_t sumErr(const Stats &s)
{
    uint32_t n = 0;
    for (uint8_t d = 0; d < D_COUNT; d++) n += s.err[d];
    return n;
}

static void printUptime(unsigned long ms)
{
    unsigned long s = ms / 1000;
    char t[12];
    snprintf(t, sizeof(t), "%02lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60);
    Serial.print(t);
}

static void printStats(const Stats &s, const __FlashStringHelper *label)
{
    Serial.print(label);
    Serial.print(F(" sw=")); Serial.print(s.switches);
    Serial.print(F(" | I2C"));
    for (uint8_t d = 0; d < D_COUNT; d++) {
        Serial.print(' '); Serial.print(devName[d]); Serial.print('=');
        Serial.print(s.ok[d]); Serial.print('/'); Serial.print(s.err[d]);
    }
    pollGps();
    for (uint8_t e = E_DATALONG; e < E_COUNT; e++)
        if (s.errKind[e]) { Serial.print(' '); Serial.print(errName[e]); Serial.print('='); Serial.print(s.errKind[e]); }
    Serial.print(F(" near=")); Serial.print(s.i2cNear);
    if (s.busClears) { Serial.print(F(" busClear=")); Serial.print(s.busClears); }
    pollGps();
    Serial.print(F(" | GPS chars=")); Serial.print(s.gpsChars);
    Serial.print(F(" ok=")); Serial.print(s.gpsOk);
    Serial.print(F(" badCRC=")); Serial.print(s.gpsBadCrc);
    Serial.print(F(" badFmt=")); Serial.print(s.gpsBadFormat);
    Serial.print(F(" near=")); Serial.print(s.gpsNear);
    if (s.gpsOverflow) {
        Serial.print(F(" OVERFLOW=")); Serial.print(s.gpsOverflow);
    }
    Serial.print(F(" maxGap=")); Serial.print(s.maxGapMs); Serial.print(F("ms"));
    Serial.println();
    pollGps();
}

static void printHelp()
{
    Serial.println(F("#"));
    Serial.println(F("# keys:"));
    Serial.println(F("# '1'..'6' = period 0.1/0.2/0.5/1/2/5 sec"));
    Serial.println(F("# 'p' = pause"));
    Serial.println(F("# 'r' = reset"));
    Serial.println(F("# 't' = I2C timeout on/off"));
    Serial.println(F("# 'v' = error lines on/off"));
    Serial.println(F("# 'g' = GPS sentences all/RMC+GGA"));
    Serial.println(F("# 'w' = RTC write test on/off"));
    Serial.println(F("# 'l' = LCD re-init"));
    Serial.println(F("# 'h' = help"));
    Serial.println(F("#"));
    Serial.println(F("# stats: I2C dev=ok/errors, near = errors within 300 ms after a relay edge"));
    Serial.println(F("#"));
}

static void printSettings()
{
    Serial.println(F("# CONFIG:"));
    Serial.print(F("# relay: ")); Serial.print(paused ? F("PAUSED (OFF)") : F("switching"));
    Serial.print(F(", period ")); Serial.print(periods[periodIdx]); Serial.println(F(" ms on/off"));
    Serial.print(F("# I2C timeout: ")); Serial.println(timeoutOn ? F("ON (25 ms)") : F("OFF - a hung bus freezes the program!"));
    Serial.print(F("# error lines: ")); Serial.println(verbose ? F("ON") : F("OFF"));
    Serial.print(F("# GPS: ")); Serial.println(gpsAll ? F("all sentences") : F("RMC+GGA only"));
    Serial.print(F("# RTC: ")); Serial.println(rtcWrite ? F("read + WRITE test") : F("read only"));
    Serial.println(F("#"));
}

// one LCD line per call (20 chars ~ 30 ms of I2C -> the GPS buffer doesn't overflow)
static void lcdLine(uint8_t row)
{
    char b[21];
    switch (row) {
        case 0:
            snprintf(b, sizeof(b), "%-4s %4ums sw%lu", paused ? "PAUS" : (relayOn ? "ON" : "OFF"),
                     periods[periodIdx], total.switches);
            break;
        case 1:
            snprintf(b, sizeof(b), "I2C err%lu near%lu", sumErr(total), total.i2cNear);
            break;
        case 2:
            snprintf(b, sizeof(b), "GPS bad%lu near%lu", total.gpsBadCrc + total.gpsBadFormat + total.gpsOverflow, total.gpsNear);
            break;
        default: {
            unsigned long s = millis() / 1000;
            snprintf(b, sizeof(b), "%02lu:%02lu:%02lu rst%u%s%s", s / 3600, s / 60 % 60, s % 60, persist.resets,
                     timeoutOn ? "" : " T!", rtcWrite ? " W!" : "");
        }
    }
    uint8_t n = strlen(b);
    while (n < 20) b[n++] = ' ';
    b[20] = '\0';
    lcd.setCursor(0, row);
    for (uint8_t i = 0; i < 20; i++) { // GPS read after each char (~1.6 ms), like SolarTimer's lcdLine()
        lcd.write(b[i]);
        pollGps();
    }
    if (Wire.getWireTimeoutFlag()) { // the LCD library doesn't report errors - at least the timeout
        Wire.clearWireTimeoutFlag();
        i2cError(D_LCD, E_TIMEOUT, "(lcd write)");
    }
}


// ===== relay
static void setRelay(bool on)
{
    digitalWrite(RELAY_PIN, on ? LOW : HIGH);
    relayOn = on;
}

static void handleRelay(unsigned long now)
{
    if (paused) return;
    if (static_cast<long>(now - nextEdgeMs) < 0) return;
    setRelay(!relayOn);
    lastEdgeMs = now;
    total.switches++; period.switches++;
    uint16_t p = periods[periodIdx];
    nextEdgeMs = now + p - p / 10 + random(p / 5 + 1); // +-10 % jitter - edges hit all phases of the I2C/GPS traffic
}

static void handleKeys()
{
    while (Serial.available()) {
        char c = Serial.read();
        if (c >= '1' && c <= '6') { periodIdx = c - '1'; nextEdgeMs = millis(); printSettings(); }
        else if (c == 'p') {
            paused = !paused;
            if (paused) setRelay(false);
            nextEdgeMs = millis();
            printSettings();
        }
        else if (c == 'r') {
            memset(&total, 0, sizeof(total)); memset(&period, 0, sizeof(period));
            Serial.println(F("# counters reset"));
        }
        else if (c == 't') { timeoutOn = !timeoutOn; i2cBegin(); printSettings(); }
        else if (c == 'v') { verbose = !verbose; printSettings(); }
        else if (c == 'l') {
            lcd.init(); // calls Wire.begin() -> timeout setting again
            lcd.backlight();
            lcd.clear();
            i2cBegin();
            Serial.println(F("# LCD re-init"));
        }
        else if (c == 'g') { gpsAll = !gpsAll; gpsSentences(); printSettings(); }
        else if (c == 'w') { rtcWrite = !rtcWrite; printSettings(); }
        else if (c == 'h') { printHelp(); printSettings(); }
    }
}


// ===== main
static void countResets()
{
    if (persist.magic != 0x5A17) { persist.magic = 0x5A17; persist.resets = 0; }
    else persist.resets++;
    Serial.print(F("# resets since power-on: ")); Serial.println(persist.resets);
}

void setup()
{
    digitalWrite(RELAY_PIN, HIGH); // relay off before the pin becomes an output (pull-up -> high)
    pinMode(RELAY_PIN, OUTPUT);
    pinMode(LED_PIN, OUTPUT);

    Serial.begin(115200);
    Serial.println();
    Serial.println(F("# SolarTimer relay/contactor stress test"));
    countResets();

    ss.begin(9600);
    // all NMEA sentences on (SolarTimer turns GSV, GSA, VTG, GLL off) - more data = more chances to see errors
    gpsSentences();

    lcd.init(); // calls Wire.begin()
    lcd.backlight();
    lcd.clear();
    i2cBegin();
    randomSeed(analogRead(A0) ^ micros());

#ifdef USE_WATCHDOG
    wdt_enable(WDTO_2S);
    Serial.println(F("# watchdog 2 s on"));
#endif
    printHelp();
    printSettings();
    nextEdgeMs = millis() + 1000;

    // start counting from here: setup (GPS commands, LCD init) takes ~1.5 s without reading the GPS,
    // the buffer overflow / long gap from that time is not a test result
    errLines = MAX_ERR_LINES; // no error line for it either
    pollGps();
    errLines = 0;
    memset(&total, 0, sizeof(total));
    memset(&period, 0, sizeof(period));
}

void loop()
{
#ifdef USE_WATCHDOG
    wdt_reset();
#endif
    static uint8_t step = 0;
    static unsigned long statsTS = 0, lcdTS = 0, ledTS = 0;
    static uint8_t lcdRow = 0;
    unsigned long now = millis();

    handleRelay(now);
    pollGps();

    // one I2C test per pass, round robin
    switch (step) {
        case 0: testRtcRead(); break;
        case 1: testEeprom(); break;
        case 2: testRtcRead(); break;
        case 3: testLcdPing(); break;
        case 4: testRtcRead(); break;
        default: if (rtcWrite) testRtcWrite(); else testRtcRead(); break;
    }
    step = (step + 1) % 6;
    pollGps();

    if (now - lcdTS >= 250) {
        lcdTS = now;
        lcdLine(lcdRow);
        lcdRow = (lcdRow + 1) % 4;
        pollGps();
    }

    if (now - ledTS >= 250) {
        ledTS = now;
        digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    }

    if (now - statsTS >= STATS_MS) {
        statsTS = now;
        errLines = MAX_ERR_LINES; // no error lines in the middle of the stats lines (pollGps() runs inside)
        Serial.print('['); printUptime(now); Serial.print(F("] "));
        printStats(period, F("10s:"));
        Serial.print(F("           "));
        printStats(total, F("all:"));
        if (period.gpsChars < 100)
            Serial.println(F("# GPS: no data (not connected?)"));
        memset(&period, 0, sizeof(period));
        errLines = 0;
    }

    handleKeys();
}
