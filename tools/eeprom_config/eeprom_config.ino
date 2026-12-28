/*
 * EEPROM config - test tool for SolarTimer
 *
 * Shows the configuration stored in the external EEPROM (AT24C32 at 0x57 on
 * the RTC module) and can change it for testing how SolarTimer handles a valid,
 * invalid, default or zeroed config.
 *
 * Config layout = struct Config_s from src/config.h (included directly, so it
 * stays in sync), stored at EEPROM address 0. The first 2 bytes are crc16
 * (CRC16-CCITT, init 0xFFFF, over the rest of the struct). With a wrong CRC
 * SolarTimer reports "EEPROM: invalid content" at start and resets the config
 * to defaults (position unknown -> waits for a GPS fix, sun altitude -2.5 deg,
 * delay 0 s).
 *
 * Keys in the Serial Monitor (send with Enter):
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
 * Nothing is written without a key - a reset/upload alone doesn't change anything.
 *
 * Serial Monitor: 115200 Bd. Upload it, do the change, then upload SolarTimer again.
 */

#include <Arduino.h>
#include <Wire.h>
#include <at24c32.h>

#include "config.h" // from ../../src (see build_flags in platformio.ini)

AT24C32 eeprom(0x57); //i2c addr, same as SolarTimer


// CRC16-CCITT (init 0xFFFF) over the struct without the crc16 field
// must stay the same as Config_s::calcCrc16() in src/config.cpp
uint16_t calcCrc16(const Config_s &c)
{
    const uint8_t *data_p = reinterpret_cast<const uint8_t *>(&c) + sizeof(Config_s::crc16);
    unsigned int length = sizeof(Config_s) - sizeof(Config_s::crc16);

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


// read the config from EEPROM, return false on an I2C error
bool readConfig(Config_s &c)
{
    int n = eeprom.readBuffer(0, reinterpret_cast<uint8_t *>(&c), sizeof(c));
    if (n != static_cast<int>(sizeof(c)) || eeprom.getLastError() != 0) {
        printError(F("read"));
        return false;
    }
    return true;
}


// write len bytes of the config from the start (address 0), return false on an I2C error
bool writeConfig(const Config_s &c, size_t len = sizeof(Config_s))
{
    int n = eeprom.writeBuffer(0, reinterpret_cast<const uint8_t *>(&c), len);
    if (n != static_cast<int>(len) || eeprom.getLastError() != 0) {
        printError(F("write"));
        return false;
    }
    return true;
}


void printHex16(uint16_t v)
{
    Serial.print(F("0x"));
    if (v < 0x1000) Serial.print('0');
    if (v < 0x100) Serial.print('0');
    if (v < 0x10) Serial.print('0');
    Serial.print(v, HEX);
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
    Serial.println(F(" B at address 0):"));
    Serial.print(F("  latitude   ")); Serial.println(c.latitude, 6);
    Serial.print(F("  longitude  ")); Serial.println(c.longitude, 6);
    Serial.print(F("  hdop_x100  ")); Serial.println(c.hdop_x100); // hundredths, -1 = no position
    Serial.print(F("  sun alt.   ")); Serial.println(c.switchSunAltitude_x10 / 10.0, 1);
    Serial.print(F("  delay [s]  ")); Serial.println(c.switchTimeDelay);
    Serial.print(F("  crc stored ")); printHex16(c.crc16);
    Serial.print(F(", computed ")); printHex16(crc);
    Serial.println(c.crc16 == crc ? F("  -> VALID") : F("  -> INVALID (SolarTimer resets it to defaults)"));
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
void fixCrc()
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
void writeDefaults()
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


void setup()
{
    Serial.begin(115200);
    Wire.begin(); // the AT24C library doesn't call it (in SolarTimer the LCD library does)

    Serial.println(F(""));
    Serial.println(F("=== SolarTimer EEPROM config ==="));
    Serial.println(F("keys:"));
    Serial.println(F("'r' = read config"));
    Serial.println(F("'x' = invalidate CRC"));
    Serial.println(F("'c' = correct CRC"));
    Serial.println(F("'d' = store defaults"));
    Serial.println(F("'z' = zero memory"));
    Serial.println(F("'p' = fake position 50N 15E"));
    showConfig();
}


void loop()
{
    if (Serial.available()) {
        switch (Serial.read()) {
        case 'r': showConfig(); break;
        case 'x': invalidateConfig(); break;
        case 'c': fixCrc(); break;
        case 'd': writeDefaults(); break;
        case 'z': zeroConfig(); break;
        case 'p': writeFakePosition(); break;
        }
    }
}
