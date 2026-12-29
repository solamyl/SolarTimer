/*
 * EEPROM config - test tool for SolarTimer
 *
 * Shows the configuration and the persistent statistics stored in the external
 * EEPROM (AT24C32 at 0x57 on the RTC module) and can change them for testing how
 * SolarTimer handles valid, invalid, default or zeroed data.
 *
 * Layouts = struct Config_s and Stats_s from src/eeprom.h (included directly, so
 * they stay in sync), addresses EEPROM_CONFIG_ADDR (0) and EEPROM_STATS_ADDR (64).
 * The first 2 bytes of each are crc16 (CRC16-CCITT, init 0xFFFF, over the rest of
 * the struct).
 * - Config with a wrong CRC: SolarTimer reports "EEPROM: invalid content" at start
 *   and resets the config to defaults (position unknown -> waits for a GPS fix,
 *   sun altitude -2.5 deg, delay 0 s).
 * - Stats with a wrong CRC: SolarTimer reports "stats: invalid content - resetting!"
 *   at start and starts counting from zero (this start counted already).
 *
 * Keys in the Serial Monitor (send with Enter):
 * config:
 *   r = read and show the stored config again
 *   x = invalidate: write a wrong CRC ("correct CRC XOR 0xFFFF" - always
 *       different; a fixed 0 could match by chance, 1 : 65536). Only the
 *       2 CRC bytes are written, the values stay readable.
 *   c = write the correct CRC for the stored values (makes them valid again)
 *   d = write the clean default config (Config_s() defaults) with a correct CRC
 *   z = zero the whole config (all values 0, CRC 0 -> invalid, the correct CRC
 *       of all zeros is 0x6A0A)
 *   p = write a fake position 50.000000 N, 15.000000 E with HDOP 99.99, correct CRC
 *       (round numbers = recognizable as set by hand; central Bohemia, close enough
 *       for roughly right switch times). Only position, HDOP and CRC are written,
 *       everything else stays as stored (even if the stored CRC was invalid).
 *       SolarTimer replaces the position at the first GPS fix (any real HDOP is
 *       better than 99.99).
 * statistics:
 *   s = read and show the stored statistics (total uptime, power-ups, restarts;
 *       "restarts since power-up" is in SolarTimer's RAM only, not in EEPROM)
 *   i = invalidate the statistics: wrong CRC (as 'x'), only the 2 CRC bytes written
 *   f = write the correct CRC for the stored statistics (as 'c' - makes them valid again)
 *   k = clear the statistics: all counters 0 with a correct CRC
 *   Note: the first start of SolarTimer after this tool is counted too - usually as
 *   a power-up (this tool overwrites the RAM marker that tells a restart).
 * h = help: list of the keys again (also shown at start)
 * Nothing is written without a key - a reset/upload alone doesn't change anything.
 *
 * Serial Monitor: 115200 Bd. Upload it, do the change, then upload SolarTimer again.
 */

#include <Arduino.h>
#include <Wire.h>
#include <at24c32.h>

// relative path: a plain "eeprom.h" would find the Arduino EEPROM library's EEPROM.h on Windows (case-insensitive)
#include "../../src/eeprom.h"

AT24C32 eeprom(0x57); //i2c addr, same as SolarTimer


// CRC16-CCITT (init 0xFFFF) over the struct without the crc16 field (the first 2 bytes)
// must stay the same as crc16Ccitt() / eepromDataCrc() in src/eeprom.cpp
// (not called from there: eeprom.cpp needs the whole SolarTimer)
// pointer + size, no template: the .ino prototype generator can't handle templates
uint16_t calcCrc16(const void *data, size_t size)
{
    const uint8_t *data_p = static_cast<const uint8_t *>(data) + sizeof(uint16_t);
    unsigned int length = size - sizeof(uint16_t);

    uint16_t crc = 0xffff;
    uint8_t x;

    while (length--) {
        x = (crc >> 8) ^ *(data_p++);
        x ^= x >> 4;
        crc = (crc << 8) ^ (static_cast<uint16_t>(x) << 12) ^ (static_cast<uint16_t>(x) << 5) ^ (static_cast<uint16_t>(x));
    }
    return crc;
}


void printError(const __FlashStringHelper *what)
{
    Serial.print(F("EEPROM "));
    Serial.print(what);
    Serial.print(F(" error "));
    Serial.println(eeprom.getLastError());
}


// read a struct from EEPROM, return false on an I2C error
bool readData(uint16_t addr, void *data, size_t size)
{
    int n = eeprom.readBuffer(addr, static_cast<uint8_t *>(data), size);
    if (n != static_cast<int>(size) || eeprom.getLastError() != 0) {
        printError(F("read"));
        return false;
    }
    return true;
}


// write len bytes of a struct from its start, return false on an I2C error
bool writeData(uint16_t addr, const void *data, size_t len)
{
    int n = eeprom.writeBuffer(addr, static_cast<const uint8_t *>(data), len);
    if (n != static_cast<int>(len) || eeprom.getLastError() != 0) {
        printError(F("write"));
        return false;
    }
    return true;
}

uint16_t calcCrc16(const Config_s &c) { return calcCrc16(&c, sizeof(c)); }
uint16_t calcCrc16(const Stats_s &s) { return calcCrc16(&s, sizeof(s)); }
bool readConfig(Config_s &c) { return readData(EEPROM_CONFIG_ADDR, &c, sizeof(c)); }
bool writeConfig(const Config_s &c, size_t len = sizeof(Config_s)) { return writeData(EEPROM_CONFIG_ADDR, &c, len); }
bool readStats(Stats_s &s) { return readData(EEPROM_STATS_ADDR, &s, sizeof(s)); }
bool writeStats(const Stats_s &s, size_t len = sizeof(Stats_s)) { return writeData(EEPROM_STATS_ADDR, &s, len); }


void printHex16(uint16_t v)
{
    Serial.print(F("0x"));
    if (v < 0x1000) Serial.print('0');
    if (v < 0x100) Serial.print('0');
    if (v < 0x10) Serial.print('0');
    Serial.print(v, HEX);
}


// print the stored and the computed CRC and whether it is valid; ifInvalid = what SolarTimer does then
void printCrc(uint16_t stored, uint16_t computed, const __FlashStringHelper *ifInvalid)
{
    Serial.print(F("  crc16                 ")); printHex16(stored);
    Serial.print(F(" (computed ")); printHex16(computed);
    if (stored == computed)
        Serial.println(F(") -> VALID"));
    else {
        Serial.print(F(") -> INVALID - "));
        Serial.println(ifInvalid);
    }
}


// read and print the stored config
void showConfig()
{
    Config_s c;
    if (!readConfig(c))
        return;

    uint16_t crc = calcCrc16(c);
    Serial.println();
    Serial.print(F("EEPROM config ("));
    Serial.print(static_cast<unsigned int>(sizeof(Config_s))); // cast: IntelliSense sees size_t as 64-bit
    Serial.print(F(" B at address "));
    Serial.print(EEPROM_CONFIG_ADDR);
    Serial.println(F("):"));
    // names = Config_s members, stored (raw) values; converted value in parentheses
    Serial.print(F("  latitude              ")); Serial.println(c.latitude, 6);
    Serial.print(F("  longitude             ")); Serial.println(c.longitude, 6);
    Serial.print(F("  hdop_x100             ")); Serial.print(c.hdop_x100);
    if (c.hdop_x100 < 0)
        Serial.println(F(" (no position)"));
    else {
        Serial.print(F(" (")); Serial.print(c.hdop_x100 / 100.0, 2); Serial.println(')');
    }
    Serial.print(F("  switchSunAltitude_x10 ")); Serial.print(c.switchSunAltitude_x10);
    Serial.print(F(" (")); Serial.print(c.switchSunAltitude_x10 / 10.0, 1); Serial.println(F(" deg)"));
    Serial.print(F("  switchTimeDelay       ")); Serial.println(c.switchTimeDelay);
    printCrc(c.crc16, crc, F("SolarTimer resets it to defaults"));
}


// x: write a wrong CRC, so SolarTimer rejects the config
void invalidateConfig()
{
    Config_s c;
    if (!readConfig(c))
        return;
    c.crc16 = calcCrc16(c) ^ 0xffff; // never equal to the correct CRC
    if (!writeConfig(c, sizeof(c.crc16))) // only the CRC bytes
        return;
    Serial.println(F("Config invalidated - wrong CRC written."));
    showConfig(); // read back to verify
}


// c: write the correct CRC for the stored values
void fixConfigCrc()
{
    Config_s c;
    if (!readConfig(c))
        return;
    c.crc16 = calcCrc16(c);
    if (!writeConfig(c, sizeof(c.crc16))) // only the CRC bytes
        return;
    Serial.println(F("Correct CRC written - stored values are valid now."));
    showConfig();
}


// d: write the clean default config with a correct CRC
void writeConfigDefaults()
{
    Config_s c; // default constructor = SolarTimer defaults
    c.crc16 = calcCrc16(c);
    if (!writeConfig(c))
        return;
    Serial.println(F("Default config written."));
    showConfig();
}


// p: write a fake position 50 N, 15 E (HDOP 99.99 - the first real GPS fix replaces it)
void writeFakePosition()
{
    Config_s c;
    if (!readConfig(c)) // everything else stays as stored
        return;
    c.latitude = 50.0;
    c.longitude = 15.0;
    c.hdop_x100 = 9999;
    c.crc16 = calcCrc16(c);
    if (!writeConfig(c))
        return;
    Serial.println(F("Fake position 50 N, 15 E written."));
    showConfig();
}


// z: zero the whole config (CRC 0 doesn't match -> invalid)
void zeroConfig()
{
    Config_s c;
    memset(&c, 0, sizeof(c));
    if (!writeConfig(c))
        return;
    Serial.println(F("Config zeroed."));
    showConfig();
}


// s: read and print the stored statistics
void showStats()
{
    Stats_s s;
    if (!readStats(s))
        return;

    uint16_t crc = calcCrc16(s);
    Serial.println();
    Serial.print(F("EEPROM statistics ("));
    Serial.print(static_cast<unsigned int>(sizeof(Stats_s)));
    Serial.print(F(" B at address "));
    Serial.print(EEPROM_STATS_ADDR);
    Serial.println(F("):"));
    // names = Stats_s members, stored (raw) values; converted value in parentheses
    Serial.print(F("  uptimeSecs            ")); Serial.print(s.uptimeSecs);
    Serial.print(F(" (")); Serial.print(s.uptimeSecs / 86400ul);
    Serial.print(F(" d ")); Serial.print((s.uptimeSecs % 86400ul) / 3600ul);
    Serial.println(F(" h, saved once an hour)"));
    Serial.print(F("  numPowerOns           ")); Serial.println(s.numPowerOns);
    Serial.print(F("  numWarmResets         ")); Serial.println(s.numWarmResets); // without a power cut; all starts = sum
    printCrc(s.crc16, crc, F("SolarTimer starts counting from zero"));
}


// i: write a wrong CRC of the statistics
void invalidateStats()
{
    Stats_s s;
    if (!readStats(s))
        return;
    s.crc16 = calcCrc16(s) ^ 0xffff; // never equal to the correct CRC
    if (!writeStats(s, sizeof(s.crc16))) // only the CRC bytes
        return;
    Serial.println(F("Statistics invalidated - wrong CRC written."));
    showStats();
}


// f: write the correct CRC for the stored statistics
void fixStatsCrc()
{
    Stats_s s;
    if (!readStats(s))
        return;
    s.crc16 = calcCrc16(s);
    if (!writeStats(s, sizeof(s.crc16))) // only the CRC bytes
        return;
    Serial.println(F("Correct statistics CRC written - stored values are valid now."));
    showStats();
}


// k: clear the statistics (all counters 0, correct CRC)
void clearStats()
{
    Stats_s s; // default constructor = all zeros
    s.crc16 = calcCrc16(s);
    if (!writeStats(s))
        return;
    Serial.println(F("Statistics cleared."));
    showStats();
}


// h: list of the keys (also at start)
void printHelp()
{
    Serial.println(F(""));
    Serial.println(F("=== SolarTimer EEPROM config & statistics ==="));
    Serial.println(F("keys:"));
    Serial.println(F("'r' = read config"));
    Serial.println(F("'x' = invalidate config CRC"));
    Serial.println(F("'c' = correct config CRC"));
    Serial.println(F("'d' = store config defaults"));
    Serial.println(F("'z' = zero config memory"));
    Serial.println(F("'p' = fake position 50N 15E"));
    Serial.println(F("----"));
    Serial.println(F("'s' = read statistics"));
    Serial.println(F("'i' = invalidate statistics CRC"));
    Serial.println(F("'f' = correct statistics CRC"));
    Serial.println(F("'k' = clear statistics"));
    Serial.println(F("----"));
    Serial.println(F("'h' = help (this list)"));
}


void setup()
{
    Serial.begin(115200);
    Wire.begin(); // the AT24C library doesn't call it (in SolarTimer the LCD library does)

    printHelp();
    showConfig();
    showStats();
}


void loop()
{
    if (Serial.available()) {
        switch (Serial.read()) {
        case 'r': showConfig(); break;
        case 'x': invalidateConfig(); break;
        case 'c': fixConfigCrc(); break;
        case 'd': writeConfigDefaults(); break;
        case 'z': zeroConfig(); break;
        case 'p': writeFakePosition(); break;
        case 's': showStats(); break;
        case 'i': invalidateStats(); break;
        case 'f': fixStatsCrc(); break;
        case 'k': clearStats(); break;
        case 'h': printHelp(); break;
        }
    }
}
