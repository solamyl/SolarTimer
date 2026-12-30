/*
 * real time clock DS3231 (the uRTCLib object rtc is in main.cpp): init, reset, setting with verification,
 * reading, tests. Conversion UTC -> local time (time zone + summer time).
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

#include <uRTCLib.h>

#include "DateTime.h"
#include "eeprom.h"
#include "globals.h"


// european timezone CET (prague)
static constexpr TimeSpan TZ_offset(0, +01/*hh*/, 00/*mm*/, 0);
// EU summer time shift
static constexpr TimeSpan DST_offset(0, +01/*hh*/, 00/*mm*/, 0);


// init the RTC (see globals.h)
void rtcInit()
{
    rtc.set_model(URTCLIB_MODEL_DS3231);
    //rtc.set_12hour_mode(false); //24h mode
    if (!rtc.enableBattery()) {
        Serial.println(F("RTC: battery error"));
        rtcBatteryFailed = true;
    }
    // refresh data from RTC HW in RTC class object so flags like rtc.lostPower(), rtc.getEOSCFlag(), etc, can get populated
    rtc.refresh();
    if (rtc.lostPower()) {
        rtcBatteryFailed = true; // the clock stopped while unpowered -> battery dead or missing
        Serial.println(F("RTC: power lost - reset"));
        rtcReset();
    }
}


// reset the RTC time to 01.01.2000 00:00:00 = "not set" (year 2000 -> no switching, resync at the next GPS fix)
void rtcReset()
{
    // uRTCLib::set(second, minute, hour, dayOfWeek, dayOfMonth, month, year) - 01.01.2000 was a Saturday (6)
    rtc.set(0, 0, 0, 6, 1, 1, 0);
    rtc.lostPowerClear();
}


// set the RTC to the given time (UTC) and verify it (see globals.h)
bool rtcSet(const DateTime& t)
{
    rtc.set(t.second(), t.minute(), t.hour(), t.dayOfTheWeek(), t.day(), t.month(), t.year() - 2000);
    rtc.lostPowerClear(); //for sure
    rtc.refresh();

    // verify the write (a spike on the bus can corrupt it, seen in the stress test).
    // Exact match: writing the seconds restarts the DS3231's 1 s countdown, so right after the write it reads
    // back exactly the written time. (operator== = unixtime() of both, cheaper than comparing the fields.)
    return rtcCurrentTime() == t;
}


// day and month read from the RTC are in range (otherwise probably an RTC error)
static bool rtcDateValid()
{
    uint8_t d = rtc.day();
    uint8_t m = rtc.month();
    return d >= 1 && d <= 31 && m >= 1 && m <= 12;
}


// return RTC current time (UTC) using DateTime object
DateTime rtcCurrentTime()
{
    if (!rtcDateValid()) //probably rtc error
        return DateTime(); //return default date 01.01.2000 00:00:00

    return DateTime(rtc.year() + 2000, rtc.month(), rtc.day(), rtc.hour(), rtc.minute(), rtc.second());
}


// check if it is US summer "daylight saving" time
// US DST rule is different from EU
// code taken from: https://github.com/andydoro/DST_RTC/blob/master/DST_RTC.cpp
bool isDST_US(const DateTime& dt)
{
    // Get the day of the week. 0 = Sunday, 6 = Saturday
    int8_t d = dt.day();
    int8_t m = dt.month();
    int8_t h = dt.hour();
    int8_t dow = dt.dayOfTheWeek();
    int8_t previousSunday = d - dow;

    bool dst = false; //Assume we're not in DST

    if (m > 3 && m < 11) dst = true; //DST is happening in America!
    //In the USA in March we are DST if the previous Sunday was on or after the 8th (and on or before the 14th).
    else if (m == 3)
    {
        if (dow == 0)  // if today is Sunday
        {
            if (previousSunday >= 8    // on or after 8th
                    && previousSunday <= 14     // but on or before 14th
                    && h >= 2)  // and at or after 2:00 AM
                dst = true;
            else if (previousSunday >= 15)  // it is a Sunday after the second Sunday
                dst = true;
        }
        else if (previousSunday >= 8) // it is not Sunday and we are after the change to DST
            dst = true;
    }
    //In November we must be before the first Sunday to be dst for USA.
    //In this case we are changing time at 2:00 AM so since the change to the previous Sunday
    //happens at midnight the previous Sunday is actually this Sunday at 2:00 AM
    //That means the previous Sunday must be on or before the 7th.
    else if (m == 11)   // November for the USA
    {
        if (dow == 0)   // if today is Sunday
        {
            if (previousSunday <= 7  // and it is also the first Sunday
                    && h <= 1)  // less than 2:00 AM
                dst = true;
        }
        else if (previousSunday <= 0)   // it is not yet the first Sunday and the previous Sunday was before Nov 1
            dst = true;
    }
    return dst;
}


// check if it is EU summer "daylight saving" time
// EU DST rule is different from US
// code taken from: https://github.com/andydoro/DST_RTC/blob/master/DST_RTC.cpp
bool isDST_EU(const DateTime& dt)
{
    // Get the day of the week. 0 = Sunday, 6 = Saturday
    int8_t d = dt.day();
    int8_t m = dt.month();
    int8_t h = dt.hour();
    int8_t dow = dt.dayOfTheWeek();
    int8_t previousSunday = d - dow;

    bool dst = false; //Assume we're not in DST

    if (m > 3 && m < 10) dst = true; //DST is happening in Europe!
    //In Europe in March, we are DST if the previous Sunday was on or after the 25th.
    else if (m == 3)
    {
        if (dow == 0)    // Today is Sunday
        {
            if (previousSunday >= 25  // and it is a Sunday on or after 25th (there can't be a Sunday in March after this)
                    && h >= 2)  // 2:00 AM for Europe
                dst = true;
        }
        else if (previousSunday >= 25) // if not Sunday and the last Sunday has passed
            dst = true;
    }
    //In October we must be before the last Sunday to be in DST for Europe.
    //In this case we are changing time at 2:00 AM so since the change to the previous Sunday
    //happens at midnight the previous Sunday is actually this Sunday at 2:00 AM
    //That means the previous Sunday must be on or before the 31st but after the 25th.
    else if (m == 10) // October for Europe
    {
        if (dow == 0)   // if today is Sunday
        {
            if (previousSunday >= 25  // and it is also on or after 25th
                    && h < 2)  // less than 2:00 AM for Europe
                dst = true;
            else if (previousSunday < 25)   // it is not yet the last Sunday
                dst = true;
        }
        else if (previousSunday < 25) // it is not Sunday
            dst = true;
    }
    return dst;
}


// conversion to localtime
// input: utc
// output: time adjusted to TZ and DST
DateTime localDateTime(const DateTime& dt)
{
    DateTime localtime = dt + TZ_offset;
    bool summerTime = isDST_EU(localtime);
    if (summerTime)
        localtime = localtime + DST_offset; // summer time is happening
    return localtime;
}


// test if realtime clock is responding
// return: 0=OK, -1=error
int rtcTest()
{
    if (rtc.refresh() == false)
        return -1; //error refreshing the data from rtc

    if (!rtcDateValid())
        return -1; //probably rtc error

    return 0;
}


// test of the RTC battery backup (see globals.h)
// return: 0=OK, -1=error
int rtcBatteryTest()
{
    if (rtcBatteryFailed)
        return -1; // at start-up: the clock had stopped during the power cut, or enableBattery() failed
    if (rtc.getEOSCFlag())
        return -1; // battery mode switched off - the clock would stop at the next power cut
    return 0;
}
