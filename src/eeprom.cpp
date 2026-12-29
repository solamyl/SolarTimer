/*
 * data stored in the external EEPROM (AT24C32): config, persistent statistics
 * (+ the start counters in .noinit RAM)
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
#include "eeprom.h"



// calc crc16 checksum (CCITT 0xffff)
// src:  https://stackoverflow.com/questions/10564491/function-to-calculate-a-crc16-checksum
// test: https://www.lammertbies.nl/comm/info/crc-calculation
//
uint16_t crc16Ccitt(const void * data, size_t length)
{
    const uint8_t *data_p = static_cast<const uint8_t *>(data);
    
    uint16_t crc = 0xffff;
    uint8_t x;

    while (length--) {
        x = (crc >> 8) ^ *(data_p++);
        x ^= x >> 4;
        crc = (crc << 8) ^ (static_cast<uint16_t>(x) << 12) ^ (static_cast<uint16_t>(x) << 5) ^ (static_cast<uint16_t>(x));
    }
    return crc;
}



// ======== EepromData - shared implementation ========

// checksum of the data after the crc16 (the first 2 bytes)
static uint16_t eepromDataCrc(const void * data, size_t size)
{
    return crc16Ccitt(static_cast<const uint8_t *>(data) + sizeof(uint16_t), size - sizeof(uint16_t));
}


bool eepromDataCrcValid(const void * data, size_t size)
{
    return *static_cast<const uint16_t *>(data) == eepromDataCrc(data, size);
}


void eepromDataUpdateCrc(void * data, size_t size)
{
    *static_cast<uint16_t *>(data) = eepromDataCrc(data, size);
}


// returns: 0=OK data valid, -1=read OK but checksum doesn't match (empty or damaged), -2=read error
int eepromDataLoad(uint16_t addr, void * data, size_t size)
{
    int n = eeprom.readBuffer(addr, static_cast<uint8_t *>(data), size);
    if (n != static_cast<int>(size) || eeprom.getLastError())
        return -2;
    return eepromDataCrcValid(data, size) ? 0 : -1;
}


// updates the checksum first; returns: 0=OK, -1=error
int eepromDataSave(uint16_t addr, void * data, size_t size)
{
    eepromDataUpdateCrc(data, size);
    int n = eeprom.writeBuffer(addr, static_cast<const uint8_t *>(data), size);
    if (n != static_cast<int>(size))
        return -1;
    return 0;
}



// ======== config object ========

// print object's content to Serial output
void Config_s::debugPrint() const
{
    Serial.print(F("Config: crc="));
    Serial.print(crc16, 16);
    Serial.print(F(" "));
    Serial.print(isCrcValid() ? F("OK") : F("FAIL"));
    Serial.print(F(" {lat="));
    Serial.print(latitude, 6);
    Serial.print(F(", lon="));
    Serial.print(longitude, 6);
    Serial.print(F(", hdop="));
    Serial.print(hdop_x100);
    Serial.print(F(", sunAlt="));
    Serial.print(switchSunAltitude_x10);
    Serial.print(F(", delay="));
    Serial.print(switchTimeDelay);
    Serial.println(F("}"));
}


// load the config, defaults if not valid (see eeprom.h)
void configLoad()
{
    // read - give it a few tries: a spike on the I2C bus should not reset the config
    int res = -2;
    for (uint8_t i = 0; i < 3 && res == -2; ++i) {
        res = config.loadData();
        delay(50); // small delay before retrying
    }
    if (res < 0) {
        if (res == -2)
            Serial.println(F("Config: eeprom read error - defaults"));
        else
            Serial.println(F("Config: invalid eeprom content - reset"));

        config = Config_s(); //reseting with defaults
        if (res == -1)
            config.saveData();
        else
            config.updateCrc(); // read error: keep the stored config (valid CRC -> loop() won't save)
    }
    //config.debugPrint();
}


// ======== persistent statistics ========

// restarts since the last power-up: .noinit = the C runtime doesn't clear it, so it survives a reset
// (watchdog, RESET procedure, reset button, program upload); after a power cut the RAM content is random ->
// the magic number doesn't match -> it was a power-up (a random match: 1 : 65536)
static uint16_t ramMagic __attribute__((section(".noinit")));
uint16_t numWarmResetsSincePowerOn __attribute__((section(".noinit")));
// only a power-up tells whether the RTC battery held the clock (OSF) -> cleared then, set by the RTC check
// in setup(); a restart keeps the result
bool rtcBatteryFailed __attribute__((section(".noinit")));
constexpr uint16_t RAM_MAGIC = 0x5A17;

// stats.uptimeSecs loaded at the start (the running total = this + uptimeSecs since the start)
static uint32_t statsStartSecs = 0;
// uptimeSecs of the last save
static unsigned long statsSavedSecs = 0;
// false = the stats couldn't be read at the start -> never save (don't overwrite the stored ones with zeros)
static bool statsSaveAllowed = true;


void Stats_s::debugPrint() const
{
    Serial.print(F("Stats: uptime="));
    Serial.print(uptimeSecs);
    Serial.print(F(" s, power-ons="));
    Serial.print(numPowerOns);
    Serial.print(F(", warm resets="));
    Serial.print(numWarmResets);
    Serial.print(F(" (since power-on "));
    Serial.print(numWarmResetsSincePowerOn);
    Serial.println(')');
}


// load the statistics and count this start (see eeprom.h)
void statsStart()
{
    // read - a few tries: a spike on the I2C bus right at the start must not reset the statistics
    int res = -2;
    for (uint8_t i = 0; i < 3 && res == -2; ++i) {
        res = stats.loadData();
        delay(50); // small delay before retrying
    }
    if (res == -2) {
        Serial.println(F("Stats: eeprom read error - saving stats disabled"));
        stats = Stats_s();
        statsSaveAllowed = false;
    }
    else if (res == -1) {
        Serial.println(F("Stats: invalid eeprom content - reset"));
        stats = Stats_s();
    }

    // this start: restart (RAM survived) or power-up
    if (ramMagic == RAM_MAGIC) {
        // RAM magic matches -> warm restart
        if (numWarmResetsSincePowerOn < 0xFFFF)
            ++numWarmResetsSincePowerOn;
        if (stats.numWarmResets < 0xFFFF)
            ++stats.numWarmResets;
    }
    else {
        // fresh start: RAM magic doesn't match -> power-up
        // initialize RAM variables that are not retained across power cycles
        ramMagic = RAM_MAGIC;
        numWarmResetsSincePowerOn = 0;
        rtcBatteryFailed = false;
        if (stats.numPowerOns < 0xFFFF)
            ++stats.numPowerOns;
    }

    statsStartSecs = stats.uptimeSecs;
    if (statsSaveAllowed)
        stats.saveData();
    //stats.debugPrint();
}


// keep the total uptime and save it once an hour (see eeprom.h)
// (AT24C32 ~1 million writes per page: once an hour = ~8800 writes a year -> ~100 years)
void statsUpdate()
{
    stats.uptimeSecs = statsStartSecs + uptimeSecs;

    if (uptimeSecs - statsSavedSecs >= 3600ul) {
        statsSavedSecs = uptimeSecs;
        if (statsSaveAllowed)
            stats.saveData();
    }
}


// test if eeprom is working
// return: 0=OK, -1=error, or >0 errors from getLastError()
int eepromTest()
{
    // read only - no write wear (AT24C32 ~1 million writes per page; the old test wrote one byte right after
    // the config, i.e. into the same 32 B page, on every redraw of the diagnostic screen)
    uint8_t stored[sizeof(Config_s)];
    int n = eeprom.readBuffer(EEPROM_CONFIG_ADDR, stored, sizeof(stored));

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
    // e.g. gpsUpdate() stored a new position in this loop() pass, loop() saves it at the start of the next one)
    if (config.isCrcValid() && memcmp(stored, &config, sizeof(stored)) != 0)
        return -1; // content differs

    return 0;
}
