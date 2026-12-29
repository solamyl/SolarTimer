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

#pragma once
#ifndef __SOLARTIMER_EEPROM_H__
#define __SOLARTIMER_EEPROM_H__


// AT24C32 EEPROM layout: 4096 B = 128 pages x 32 B; a write never touches another page
// (a power cut during a write can damage only the page being written)
constexpr uint16_t EEPROM_CONFIG_ADDR = 0;  // Config_s, page 0 (page 1 left free for growth)
constexpr uint16_t EEPROM_STATS_ADDR = 64;  // Stats_s, page 2


// crc16 checksum (CCITT 0xffff) of a block of data
uint16_t crc16Ccitt(const void * data, size_t length);

// shared implementation of EepromData (not a template -> in flash only once)
// data = the whole struct, crc16 in its first 2 bytes, the checksum is over the rest
bool eepromDataCrcValid(const void * data, size_t size);
void eepromDataUpdateCrc(void * data, size_t size);
int eepromDataLoad(uint16_t addr, void * data, size_t size);
int eepromDataSave(uint16_t addr, void * data, size_t size);


// base of a struct stored in EEPROM with a checksum: struct Xyz_s : EepromData<Xyz_s, EEPROM_XYZ_ADDR> {...};
// The address and the size are template parameters (known at compile time) - not members: the whole struct
// is written to EEPROM byte by byte, a member (or a vtable pointer of virtual methods) would be stored too.
// The methods are one-line wrappers of the shared functions above (each instantiation = its own copy).
template <class T, uint16_t ADDR>
struct EepromData
{
    uint16_t crc16; // first in the struct (the base is laid out before the members of T)

    EepromData() : crc16(0)
    {
    }

    // checks if the checksum matches the stored content in the struct. 0=does not match, 1=match OK
    bool isCrcValid() const { return eepromDataCrcValid(this, sizeof(T)); }
    // update the stored checksum to match the struct content
    void updateCrc() { eepromDataUpdateCrc(this, sizeof(T)); }

    // loads data from eeprom
    // returns: 0=OK data valid, -1=read OK but checksum doesn't match (empty or damaged), -2=read error
    int loadData() { return eepromDataLoad(ADDR, this, sizeof(T)); }
    // saves data to eeprom (updates the checksum first)
    // returns: 0=OK, -1=error
    int saveData() { return eepromDataSave(ADDR, this, sizeof(T)); }
};



// ======== config object ========

// the EEPROM structs are "packed" with fixed-size types (int16_t, not int): the same layout everywhere -
// on AVR packed changes nothing (no padding there), but the VS Code IntelliSense computes the layout like on x64
// (int = 4 B, float/uint32_t aligned to 4 B -> padding) and its static_assert would fail without it
struct __attribute__((packed)) Config_s : EepromData<Config_s, EEPROM_CONFIG_ADDR>
{
    // DateTime positionTimeUtc;
    float latitude;
    float longitude;
    int16_t hdop_x100; // HDOP of the stored position in hundredths (gps.hdop.value(), 375 = 3.75), -1 = no position
    // switch lights on when sun the is lower than this (in tenth of degs)
    int16_t switchSunAltitude_x10;
    // delay switching the switch by this number of seconds
    int16_t switchTimeDelay;

    // default values in default constructor (noinline: used 3x, each inlined copy costs ~70 B)
    __attribute__((noinline)) Config_s()
        : latitude(0.0), longitude(0.0), hdop_x100(-1), switchSunAltitude_x10(-25), switchTimeDelay(0)
    {
    }

    // print object's content to Serial output
    void debugPrint() const;
};
// the layout stored in EEPROM - must not change (stored configs, tools/eeprom_config has its own copy)
static_assert(sizeof(Config_s) == 16, "Config_s layout in EEPROM changed");


// app configuration
extern Config_s config;

// load the config from the EEPROM - call in setup() once, after Wire is up; if not valid (CRC), the defaults
// are used and saved (the sun altitude is set again by the buttons, the position comes again from GPS)
void configLoad();



// ======== persistent statistics ========

// persistent statistics in EEPROM (EEPROM_STATS_ADDR) - survive power cuts and the RESET procedure
struct __attribute__((packed)) Stats_s : EepromData<Stats_s, EEPROM_STATS_ADDR>
{
    // added in 1 hour increments
    uint32_t uptimeSecs;    // total running time [s] (saved once an hour - a power cut loses max. the last hour)

    // total number of starts = numPowerOns + numWarmResets
    uint16_t numPowerOns;   // cold starts (after a power-up)
    uint16_t numWarmResets; // warm starts (no power cut): watchdog, RESET procedure, reset button, program upload

    // noinline: used 3x, inlined copies cost more than a call
    __attribute__((noinline)) Stats_s() : uptimeSecs(0), numPowerOns(0), numWarmResets(0)
    {
    }

    // print object's content to Serial output
    void debugPrint() const;
};
static_assert(sizeof(Stats_s) == 10, "Stats_s layout in EEPROM changed");


// persistent statistics
extern Stats_s stats;
// number of warm resets since the last power-up (in RAM that survives a reset, not in EEPROM)
extern uint16_t numWarmResetsSincePowerOn;
// RTC battery backup failed (also in RAM that survives a reset): at the last power-up the clock had stopped during
// the power cut (OSF flag - battery dead/missing), or the battery mode could not be enabled; see rtcBatteryTest()
extern bool rtcBatteryFailed;

// load the statistics and count this start (power-up or restart) - call in setup() once, after Wire is up
// and before the RTC check (a power-up clears rtcBatteryFailed)
void statsStart();
// keep stats.uptimeSecs up to date and save it once an hour - call once per second after uptimeSecs is updated
void statsUpdate();


// test if eeprom is working - read only: the stored config must be readable and the same as config in RAM
// return: 0=OK, -1=incomplete read or content differs, or >0 errors from getLastError()
int eepromTest();


#endif // __SOLARTIMER_EEPROM_H__
