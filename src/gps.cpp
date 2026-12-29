/*
 * handling of rtc and gps. calculations of the dates and times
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
#include <math.h>

#include <TinyGPSPlus.h>
#include <SoftwareSerial.h>
#include <uRTCLib.h>
#include <SolarCalculator.h>

#include "DateTime.h"
#include "eeprom.h"
#include "display.h"
#include "globals.h"


unsigned long datetimeSetTS = 0; // last time of setting clocks
unsigned long positionSetTS = 0; // last time of setting gps position
bool gpsHdopFresh = false; // fresh GGA data (hdop + satellites), set by gpsSync() every second
bool gpsFixFresh = false;  // fresh location = GPS has a fix now, set by gpsSync() every second

unsigned long switchTimesCalcTS = 0; // switch times re-calculation timestamp
static DateTime nextCalcUtc; // next re-calculation at the next solar noon (UTC)

DateTime sunsetTimeLocal; // sunset localtime
DateTime sunriseTimeLocal; // sunrise localtime
DateTime switchOnTimeUtc; // evening utc
DateTime switchOnTimeLocal; // evening localtime
DateTime switchOffTimeUtc; // morning utc
DateTime switchOffTimeLocal; // morning localtime

// european timezone CET (prague)
const TimeSpan TZ_offset(0, +01/*hh*/, 00/*mm*/, 0);
// EU summer time shift
const TimeSpan DST_offset(0, +01/*hh*/, 00/*mm*/, 0);

// stats of processed data, accumulate in periods of 10s
// stats period: 0:((millis()/10000ul)%2)==0, 1:((millis()/10000ul)%2)==1, -1:uninitialized
int8_t statsPeriod = -1;
unsigned long charsProcessed[2] = {0, 0};
//unsigned long sentencesWithFix[2] = {0, 0};
unsigned long failedChecksum[2] = {0, 0};
unsigned long passedChecksum[2] = {0, 0};



// return RTC current time (UTC) using DateTime object
DateTime rtcCurrentTime()
{
    uint8_t d = rtc.day();
    uint8_t m = rtc.month();
    if (d < 1 || d > 31 || m < 1 || m > 12) //probably rtc error
        return DateTime(); //return default date 01.01.2000 00:00:00

    return DateTime(rtc.year() + 2000, rtc.month(), rtc.day(), rtc.hour(), rtc.minute(), rtc.second());
}


// Hours as a float from midnight of the given day to the DateTime structure
// h >= 24 is OK (solar midnight = noon + 12 h); h < 0 (event in UTC on the previous day - only far east,
// never in CZ) works too, but is rounded up to 1 s off (truncation toward zero; exact rounding costs 42 B)
DateTime hoursToDateTime(double h, const DateTime& day)
{
    if (isnan(h) /*|| isinf(h)*/) //handle exceptional values
        return DateTime();
    return DateTime(day.year(), day.month(), day.day()) + TimeSpan(static_cast<long>(h * 3600.0 + 0.5));
}

// sun event in UTC for the given day: what = 0 transit (solar noon), 1 sunrise, 2 sunset,
// 3 solar midnight after the noon (= noon + 12 h, the night between the day and the next one)
// altitude of the sun centre in degrees (SUNRISESET_STD_ALTITUDE = official sunrise/sunset)
static DateTime sunEvent(const DateTime& day, int8_t what, double altitude)
{
    // call often
    pollGps(); // the float calculation takes a while, called 5x in a row

    double h[3]; // transit, sunrise, sunset (hours UTC)
    calcSunriseSunset(day.year(), day.month(), day.day(), config.latitude, config.longitude,
            h[0], h[1], h[2], altitude);
    double t = what == 3 ? h[0] + 12.0 : h[what];
    // the sun doesn't reach the altitude - NaN is returned
    // KNOWN BUG: following solution is not correct and will not work in polar areas (behind
    // the polar circle) where the sun could be all day above or bellow the horizont.
    // the proper solution is to obtain min/max sun altitude and evalueate it agains
    // "sunAltitude" setting. but it is too expensive (limited program space) for this marginal case
    if (isnan(t)) {
        if (altitude > SUNRISESET_STD_ALTITUDE)
            t = h[0]; // higher altitude: solar noon - ON today's noon, OFF tomorrow's noon = all day ON
        else if (what == 1)
            // lower altitude, sunrise: the midnight of the previous day (= of the switch-ON day) - exactly
            // the same moment as the sunset fallback below -> empty interval = all day OFF
            // (noon(next day) - 12 h would differ by the daily shift of solar noon, up to ~30 s -> relay blink)
            return sunEvent(day - TimeSpan(86400l), 3, altitude);
        else
            t = h[0] + 12.0; // lower altitude, sunset: the following solar midnight
    }
    return hoursToDateTime(t, day);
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


// turn off the NMEA sentences TinyGPS++ doesn't use (GSV, GSA, VTG, GLL) -> only RMC + GGA remain,
// ~70 % less data on the 9600 Bd line (fewer dropped chars, less time in the SoftwareSerial RX interrupt)
// u-blox NEO-6M: $PUBX,40,<msg>,<rate I2C>,<UART1>,<UART2>,<USB>,<SPI>,0 with rate 0 = off
// (the same commands as tools/gps_passthrough). Checksum after '*' = XOR of all chars between '$' and '*',
// in hex; precomputed (Python: functools.reduce(lambda a, c: a ^ ord(c), "PUBX,40,GSV,0,0,0,0,0,0", 0)).
// Computing it at runtime cost +106..142 B flash (measured 2026-12-26), snprintf ~1.5 KB.
// temporary setting in the module's RAM only, nothing saved: after a power cycle the module sends all
// sentences again - and setup() runs again at the same power-up. Ignored by other modules (just more data).
void gpsMinimalSentences()
{
    static const char cmds[] PROGMEM =
        "$PUBX,40,GSV,0,0,0,0,0,0*59\r\n"
        "$PUBX,40,GSA,0,0,0,0,0,0*4E\r\n"
        "$PUBX,40,VTG,0,0,0,0,0,0*5E\r\n"
        "$PUBX,40,GLL,0,0,0,0,0,0*5C\r\n";

    while (millis() < 1000) // let the GPS module boot after power-up
        pollGps();
    for (const char * p = cmds; char c = pgm_read_byte(p); ++p) {
        ss.write(c);
        if (c == '\n')
            delay(50); // a gap between the commands (as in gps_passthrough)
    }
    Serial.println(F("GPS: RMC+GGA only"));
}


// GPS sync: time to RTC and position to config
// returns: 0=OK, -1=err no gps signal, +1=sync not necessary, +2=not good conditions for resync
int gpsSync(const DateTime& nowUtc)
{
    unsigned long nowTS = millis();
    unsigned int hoursSinceRtcResync = (nowTS - datetimeSetTS) / (3600ul * 1000ul);

    // update stats of processed data
    int8_t sp = (nowTS / 10000ul) % 2;
    if (sp != statsPeriod) {
        // sp would be a new "production" period, otherSp is initialized for gathering data
        int8_t otherSp = (sp + 1) % 2;

        // finish new period stats
        charsProcessed[sp] = gps.charsProcessed() - charsProcessed[sp];
        //sentencesWithFix[sp] = gps.sentencesWithFix() - sentencesWithFix[sp];
        failedChecksum[sp] = gps.failedChecksum() - failedChecksum[sp];
        passedChecksum[sp] = gps.passedChecksum() - passedChecksum[sp];

        // store init-counts in the other period
        charsProcessed[otherSp] = gps.charsProcessed();
        //sentencesWithFix[otherSp] = gps.sentencesWithFix();
        failedChecksum[otherSp] = gps.failedChecksum();
        passedChecksum[otherSp] = gps.passedChecksum();

        /*/Serial.print("charsProcessed=");
        Serial.println(charsProcessed[sp]);
        //Serial.print("sentencesWithFix=");
        //Serial.println(sentencesWithFix[sp]);
        Serial.print("failedChecksum=");
        Serial.println(failedChecksum[sp]);
        Serial.print("passedChecksum=");
        Serial.println(passedChecksum[sp]);*/

        // switch active periods
        statsPeriod = sp;
    }

    int16_t hdop_x100 = -1; //HDOP in hundredths (375 = 3.75), -1 = invalid value - integer: no float compares
    int8_t setTime = 0; //0=false, 1=set if necessary, 2=force
    bool setLocation = false;

    // freshness of the GPS data, once per second here - display and gpsTest() run after it in the same pass
    // (each TinyGPS++ age() is inlined: millis() call + 32-bit compare, ~35 B per use)
    gpsHdopFresh = gps.hdop.age() < GPS_FRESH_MS; // hdop + satellites (committed together from GGA)
    gpsFixFresh = gps.location.age() < GPS_FRESH_MS; // location is committed only from sentences with a fix

    /*Serial.print("hdopFresh=");
    Serial.print(gpsHdopFresh);
    Serial.print(", hdop.valid=");
    Serial.print(gps.hdop.isValid());
    Serial.print(", hdop=");
    Serial.print(gps.hdop.value());
    Serial.print(", config.hdop=");
    Serial.print(config.hdop_x100);
    Serial.print(", fixFresh=");
    Serial.print(gpsFixFresh);
    Serial.print(", location.valid=");
    Serial.print(gps.location.isValid());
    Serial.print(", sats=");
    Serial.print(gps.satellites.value());
    Serial.println();*/

    // check for gps input validity
    if (gpsHdopFresh) { // valid and fresh only - an old HDOP is not current
        int32_t v = gps.hdop.value(); // hundredths
        int sats = gps.satellites.value(); // committed from the same GGA as hdop -> fresh too
        if (v > 8000) {
            ; //useless value (> 80.00)
        }
        else if (v < 10 || sats < 3 || sats > 30) {
            Serial.print("resync: suspicious GPS data: hdop=");
            Serial.print(v); // hundredths
            Serial.print(", sats=");
            Serial.println(sats);
        }
        else
            hdop_x100 = v;
    }

    // decide what to do on signal quality
    if (hdop_x100 > 0) {
        if (hdop_x100 < config.hdop_x100) { //the best quality so far
            // we have reached the best quality so far, set GPS and RTC
            setTime = 2; //force
            setLocation = true;
        }
        else if (hdop_x100 < 400) { //sufficient quality (< 4.00)

            if (hdop_x100 < 200/*great*/ && hoursSinceRtcResync >= 1/*short time since RTC resync*/) {
                // great quality, set RTC
                setTime = 2; //force
            }
            else if (datetimeSetTS == 0/*rtc was not set since restart*/
                    || hoursSinceRtcResync >= 168/*long time since RTC resync*/) {
                // still ok quality, set RTC
                setTime = 1; //if necessary
            }
            if (positionSetTS == 0/*position was not set since restart*/) {
                // sufficient value for replacing stored value
                setLocation = true;
            }
        }
        else if (hdop_x100 < 5000) { //quality is not good (< 50.00)

            if (nowUtc.year() == 2000/*probably RTC not set*/) {
                // poor, but we may have someting. set RTC
                setTime = 1; //if necessary
            }
            if (config.hdop_x100 < 0/*position not set*/) {
                // poor, but we may have something. set position
                setLocation = true;
            }
        }
    }

    // if wanna set, but not valid or too old (1000 msec)
    // time also only with a fresh fix (date/time come from every RMC, even without a fix - from the module's own clock)
    if (setTime && (!gps.date.isValid() || !gps.time.isValid() || gps.date.age() > 1000 || gps.time.age() > 1000
            || !gpsFixFresh/*no fresh fix*/)) {
        Serial.println("resync: GPS time not valid");
        setTime = 0; //false
    }
    if (setLocation && (!gps.location.isValid() || gps.location.age() > 1000)) {
        Serial.println("resync: GPS pos not valid");
        setLocation = false;
    }

    /*Serial.print("resync: nowTS=");
    Serial.print(nowTS);
    Serial.print(", rtcTS=");
    Serial.print(datetimeSetTS);
    Serial.print(", posTS=");
    Serial.print(positionSetTS);
    Serial.print(", hrsSince=");
    Serial.print(hoursSinceRtcResync);
    Serial.print(", rtcYear=");
    Serial.print(nowUtc.year());
    Serial.print(", hdop_x100=");
    Serial.println(hdop_x100);
    Serial.print(":  setTime=");
    Serial.print(setTime);
    Serial.print(", setLoc=");
    Serial.println(setLocation);*/

    // set new (updated) time in RTC module
    if (setTime) {
        // construct gps time
        DateTime gpsNow = DateTime(gps.date.year(), gps.date.month(), gps.date.day(),
                gps.time.hour(), gps.time.minute(), gps.time.second());

        // nowUtc is from RTC
        long timediff = (gpsNow - nowUtc).totalseconds();
        Serial.print("resync: RTC diff ");
        Serial.print(timediff);
        Serial.print(" sec");

        // set if necessary
        if (setTime == 1) {
            if (abs(timediff) < 3/*secs*/) {
                // insignificant difference
                setTime = 0; //don't set
                datetimeSetTS = nowTS; //set flag, like it was set
                Serial.print(" - not modified");
            }
        }
        Serial.println();

        // we need to set it
        if (setTime) {
            rtc.set(gpsNow.second(), gpsNow.minute(), gpsNow.hour(), gpsNow.dayOfTheWeek(),
                    gpsNow.day(), gpsNow.month(), gpsNow.year() - 2000);
            rtc.lostPowerClear(); //for sure
            rtc.refresh();

            // verify the write (a spike on the bus can corrupt it, seen in the stress test): if the read-back time
            // differs, don't set the flag -> the next second sets it again (the rules above still hold).
            // Exact match: writing the seconds restarts the DS3231's 1 s countdown, so right after the write it reads
            // back exactly the written time. (operator== = unixtime() of both, cheaper than comparing the fields.)
            if (rtcCurrentTime() == gpsNow)
                datetimeSetTS = nowTS; //set flag
        }
    }

    // store (update) GPS position in config struct
    if (setLocation) {
        Serial.print("resync: GPS hdop "); // hundredths
        Serial.print(config.hdop_x100);
        Serial.print("=>");
        Serial.print(hdop_x100);
        Serial.println();

        config.latitude = gps.location.lat();
        config.longitude = gps.location.lng();
        config.hdop_x100 = hdop_x100;

        positionSetTS = nowTS; //set flag
    }

    return 0;
}


// calc all the dates
// inputs: force - recalc even if it was recalculated shortly
// returns: 0=OK, -1=err/problem, +1=not necessary
int calculateSwitchTimes(const DateTime& nowUtc, bool force/*=false*/)
{
    // utc time
    //DateTime nowUtc = rtcCurrentTime();
    unsigned long nowTS = millis();
    unsigned long secsSinceLastCalc = (nowTS - switchTimesCalcTS) / (1000ul);

    if (!force && nowUtc.year() > 2000 && switchTimesCalcTS > 0 && secsSinceLastCalc < 3600ul
            && nowUtc < nextCalcUtc) {
        // times have been calculated recently (re-calc every hour - GPS position / RTC resync - and at solar noon)
        //Serial.println("calc: not necessary");
        return +1; //not necessary
    }

    if (nowUtc.year() == 2000/*rtc not set*/ || config.hdop_x100 < 0/*position not valid*/) {
        Serial.println("calc: time+pos not valid");
        return -1; // input data not valid
    }

    Serial.println("calc: switch times");

    // "transit" = solar noon = the time of the highest altitude of the sun
    // if we are:
    // - before noon: sw-on=yesterday, sw-off=today
    // - after noon: sw-on=today, sw-off=tomorrow
    // re-calc exactly at the next solar noon: in the morning the display still shows today's switch-OFF time,
    // and in the all-day-ON fallback (OFF = solar noon, see sunEvent) the new interval starts in the same second
    // (calculateSwitchTimes runs before checkSwitch) - no gap. Tomorrow's noon is known only approximately
    // (today's + 24 h, it moves up to ~30 s/day) -> re-calc 60 s earlier, that one sets the exact noon.
    DateTime swOnDay = sunEvent(nowUtc, 0, SUNRISESET_STD_ALTITUDE); //date when to switch on (solar noon)
    if (nowUtc < swOnDay) { //now is before noon - lights-ON period has started yesterday
        nextCalcUtc = swOnDay;
        swOnDay = swOnDay - TimeSpan(86400l);
    }
    else
        nextCalcUtc = swOnDay + TimeSpan(86400l - 60l);
    DateTime swOffDay = swOnDay + TimeSpan(86400l); //date when to switch off (next day)

    // official sunset / sunrise (shown on the display)
    sunsetTimeLocal = localDateTime(sunEvent(swOnDay, 2, SUNRISESET_STD_ALTITUDE));
    sunriseTimeLocal = localDateTime(sunEvent(swOffDay, 1, SUNRISESET_STD_ALTITUDE));

    // switch-ON / switch-OFF time = sunset / sunrise, but with specified altitude
    double altitude = SUNRISESET_STD_ALTITUDE + config.switchSunAltitude_x10 / 10.0;
    switchOnTimeUtc = sunEvent(swOnDay, 2, altitude);
    switchOffTimeUtc = sunEvent(swOffDay, 1, altitude);

#ifdef FEATURE_SWITCH_DELAY
    switchOnTimeLocal = localDateTime(switchOnTimeUtc + TimeSpan(config.switchTimeDelay));
    switchOffTimeLocal = localDateTime(switchOffTimeUtc + TimeSpan(config.switchTimeDelay));
#else
    switchOnTimeLocal = localDateTime(switchOnTimeUtc);
    switchOffTimeLocal = localDateTime(switchOffTimeUtc);
#endif

    char buf[32];
    Serial.print("ON-loc:  ");
    printDateTime(buf, switchOnTimeLocal);
    Serial.println(buf);
    Serial.print("OFF-loc: ");
    printDateTime(buf, switchOffTimeLocal);
    Serial.println(buf);

    // values changed redraw screen
    refreshScreen = true;

    // mark calc time
    switchTimesCalcTS = nowTS;
    return 0; // OK
}


// test if GPS is responding
// BUG: this test will indicate an error in first 10sec after device boot
// return: 0=OK, -1=error
int gpsTest()
{
    // hdop value and num of satellites should be working almost always (GGA every second, even without a fix)
    // (satellites are committed together with hdop; gpsHdopFresh is false also when never valid)
    if (!gpsHdopFresh)
        return -1;

    // check amount of processed data (in 10sec period)
    if (charsProcessed[statsPeriod] < 100)
        return -1; //no data on serial line, gps not connected?
    if (failedChecksum[statsPeriod] > passedChecksum[statsPeriod])
        return -1; //probably wrong serial line speed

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


// test if realtime clock is responding
// return: 0=OK, -1=error
int rtcTest()
{
    if (rtc.refresh() == false)
        return -1; //error refreshing the data from rtc

    uint8_t d = rtc.day();
    uint8_t m = rtc.month();
    if (d < 1 || d > 31 || m < 1 || m > 12)
        return -1; //probably rtc error

    return 0;
}
