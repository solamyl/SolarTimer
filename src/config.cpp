/*
 * class for config data stored inside flash memory
 *
 * SolarTimer
 * Timer switch for Arduino (fits Arduino Nano) that turns night lights
 * (like street lamps or decorative lighting) on/off depending on sunset/sunrise
 * at actual geo position. With GPS and RTC.
 *
 * Copyright (C) 2025 by Štěpán Škrob. Licensed under GNU GPL v3.0 license.
 * https://github.com/solamyl/SolarTimer
 */

#include <Arduino.h>

#include <at24c32.h>

#include "globals.h"
#include "config.h"


// app configuration
Config_s config;



// calc crc16 checksum (CCITT 0xffff)
// src:  https://stackoverflow.com/questions/10564491/function-to-calculate-a-crc16-checksum
// test: https://www.lammertbies.nl/comm/info/crc-calculation
//
uint16_t Config_s::calcCrc16() const
{
    const uint8_t *data_p = reinterpret_cast<const uint8_t *>(this) + sizeof(Config_s::crc16);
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


// checks if the checksum matches the stored content in the struct. 0=does not match, 1=match OK
bool Config_s::isCrcValid() const
{
    return crc16 == calcCrc16();
}


// update the stored checksum to match the config structure content
void Config_s::updateCrc()
{
    crc16 = calcCrc16();
}


// loads data from eeprom
// returns: 0=OK data valid, -1=error
int Config_s::loadData()
{
    int n = eeprom.readBuffer(0, reinterpret_cast<uint8_t *>(&config), sizeof(config));
    if (n != sizeof(config))
        return -1;
    return isCrcValid() ? 0 : -1;
}


// saves data to eeprom
// returns: 0=OK, -1=error
int Config_s::saveData() const
{
    int n = eeprom.writeBuffer(0, reinterpret_cast<uint8_t *>(&config), sizeof(config));
    if (n != sizeof(config))
        return -1;
    return 0;
}


// print object's content to Serial output
void Config_s::debugPrint() const
{
    /*Serial.print("config: crc=");
    Serial.print(crc16, 16);
    Serial.print(" ");
    Serial.print(isCrcValid() ? "OK" : "FAIL");
    Serial.print(" {lat=");
    Serial.print(latitude, 6);
    Serial.print(", lon=");
    Serial.print(longitude, 6);
    Serial.print(", hdop=");
    Serial.print(hdop_x100);
    Serial.print(", sunAlt=");
    Serial.print(switchSunAltitude_x10 / 10.0);
    Serial.print(", delay=");
    Serial.print(switchTimeDelay);
    Serial.println("}");*/
}


// test if eeprom is working
// return: 0=OK, -1=error, or >0 errors from getLastError()
int testEeprom()
{
    // read only - no write wear (AT24C32 ~1 million writes per page; the old test wrote one byte right after
    // the config, i.e. into the same 32 B page, on every redraw of the diagnostic screen)
    uint8_t stored[sizeof(Config_s)];
    int n = eeprom.readBuffer(0, stored, sizeof(stored));

    /**
     * getLastError() - returns result from the last performed operation.
     * The meaning of the values are:
     *  0 .. success
     *  1 .. length to long for buffer
     *  2 .. address send, NACK received - typically means no device at the address
     *  3 .. data send, NACK received
     *  4 .. other twi error (lost bus arbitration, bus error, ..)
     */
    int err = eeprom.getLastError();
    if (err)
        return err;
    if (n != sizeof(stored))
        return -1; // incomplete read

    // the stored config must match the one in RAM - except a change not saved yet (RAM CRC invalid:
    // e.g. gpsSync() stored a new position in this loop() pass, loop() saves it at the start of the next one)
    if (config.isCrcValid() && memcmp(stored, &config, sizeof(stored)) != 0)
        return -1; // content differs

    return 0;
}
