/*
 * GPS: reading the NMEA data, resync of the time to RTC and of the position to config, GPS test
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

#include <TinyGPSPlus.h>
#include <SoftwareSerial.h>

#include "DateTime.h"
#include "eeprom.h"
#include "display.h"
#include "globals.h"


unsigned long datetimeSetTS = 0; // last time of setting clocks
static unsigned long positionSetTS = 0; // last time of setting gps position
bool gpsHdopFresh = false; // fresh GGA data (hdop + satellites), set by gpsUpdate() every second
bool gpsFixFresh = false;  // fresh location = GPS has a fix now, set by gpsUpdate() every second

// stats of processed data, accumulate in periods of 10s
// stats period: 0:((millis()/10000ul)%2)==0, 1:((millis()/10000ul)%2)==1, -1:uninitialized
static int8_t statsPeriod = -1;
static unsigned long charsProcessed[2] = {0, 0};
//unsigned long sentencesWithFix[2] = {0, 0};
static unsigned long failedChecksum[2] = {0, 0};
static unsigned long passedChecksum[2] = {0, 0};



// read waiting GPS data (see globals.h)
// call this often to read all waiting GPS data and feed it to the NMEA parser
void gpsPoll()
{
    while (gpsSerial.available()) {
        gps.encode(gpsSerial.read());
    }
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
        gpsPoll();
    for (const char * p = cmds; char c = pgm_read_byte(p); ++p) {
        gpsSerial.write(c);
        if (c == '\n')
            delay(50); // a gap between the commands (as in gps_passthrough)
    }
    Serial.println(F("GPS: RMC+GGA only"));
}


// once per second: reception stats, fresh flags, resync of the RTC time and the stored position
// returns: 0=OK, -1=err no gps signal, +1=sync not necessary, +2=not good conditions for resync
int gpsUpdate(const DateTime& nowUtc)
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

        /*/Serial.print(F("charsProcessed="));
        Serial.println(charsProcessed[sp]);
        //Serial.print(F("sentencesWithFix="));
        //Serial.println(sentencesWithFix[sp]);
        Serial.print(F("failedChecksum="));
        Serial.println(failedChecksum[sp]);
        Serial.print(F("passedChecksum="));
        Serial.println(passedChecksum[sp]);*/

        // switch active periods
        statsPeriod = sp;
    }

    int16_t hdop_x100 = -1; //HDOP in hundredths (375 = 3.75), -1 = invalid value - integer: no float compares
    int8_t setTime = 0; //0=false, 1=set if necessary, 2=force
    bool setPosition = false;

    // freshness of the GPS data, once per second here - display and gpsTest() run after it in the same pass
    // (each TinyGPS++ age() is inlined: millis() call + 32-bit compare, ~35 B per use)
    gpsHdopFresh = gps.hdop.age() < GPS_FRESH_MS; // hdop + satellites (committed together from GGA)
    gpsFixFresh = gps.location.age() < GPS_FRESH_MS; // location is committed only from sentences with a fix

    /*Serial.print(F("hdopFresh="));
    Serial.print(gpsHdopFresh);
    Serial.print(F(", hdop.valid="));
    Serial.print(gps.hdop.isValid());
    Serial.print(F(", hdop="));
    Serial.print(gps.hdop.value());
    Serial.print(F(", config.hdop="));
    Serial.print(config.hdop_x100);
    Serial.print(F(", fixFresh="));
    Serial.print(gpsFixFresh);
    Serial.print(F(", location.valid="));
    Serial.print(gps.location.isValid());
    Serial.print(F(", sats="));
    Serial.print(gps.satellites.value());
    Serial.println();*/

    // check for gps input validity
    if (gpsHdopFresh) { // valid and fresh only - an old HDOP is not current
        int32_t h = gps.hdop.value(); // hundredths
        int sats = gps.satellites.value(); // committed from the same GGA as hdop -> fresh too
        if (h > 8000) {
            ; //useless value (> 80.00)
        }
        else if (h < 10 || sats < 3 || sats > 30) {
            Serial.print(F("\nGPS: suspicious data: hdop="));
            Serial.print(h); // hundredths
            Serial.print(F(", sats="));
            Serial.println(sats);
        }
        else
            hdop_x100 = h;
    }

    // decide what to do on signal quality
    if (hdop_x100 > 0) {
        if (hdop_x100 < config.hdop_x100) { //the best quality so far
            // we have reached the best hdop quality so far, set GPS and RTC
            setTime = 2; //force
            setPosition = true;
        }
        else if (hdop_x100 < 500) { //sufficient quality (< 5.00)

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
                setPosition = true;
            }
        }
        else if (hdop_x100 < 5000) { //quality is not good (< 50.00)

            if (nowUtc.year() == 2000/*probably RTC not set*/) {
                // poor, but we have at least something. set RTC
                setTime = 1; //if necessary
            }
            if (config.hdop_x100 < 0/*position not set*/) {
                // poor, but we have at least something. set position
                setPosition = true;
            }
        }
    }

    // if wanna set, but not valid or too old (1000 msec)
    // time also only with a fresh fix (date/time come from every RMC, even without a fix - from the module's own clock)
    if (setTime && (gps.date.age() > 1000 || gps.time.age() > 1000 || !gpsFixFresh/*no fresh fix*/)) {
        Serial.println(F("\nGPS: no reliable time yet"));
        setTime = 0; //false
    }
    if (setPosition && !gpsFixFresh) {
        Serial.println(F("\nGPS: no reliable position yet"));
        setPosition = false;
    }

    /*Serial.print(F("resync: nowTS="));
    Serial.print(nowTS);
    Serial.print(F(", rtcTS="));
    Serial.print(datetimeSetTS);
    Serial.print(F(", posTS="));
    Serial.print(positionSetTS);
    Serial.print(F(", hrsSince="));
    Serial.print(hoursSinceRtcResync);
    Serial.print(F(", rtcYear="));
    Serial.print(nowUtc.year());
    Serial.print(F(", hdop_x100="));
    Serial.println(hdop_x100);
    Serial.print(F(":  setTime="));
    Serial.print(setTime);
    Serial.print(F(", setLoc="));
    Serial.println(setPosition);*/

    // set new (updated) time in RTC module
    if (setTime) {
        // construct gps time
        DateTime gpsNow = DateTime(gps.date.year(), gps.date.month(), gps.date.day(),
                gps.time.hour(), gps.time.minute(), gps.time.second());

        // nowUtc is from RTC
        long timediff = (gpsNow - nowUtc).totalseconds();
        Serial.print(F("\nGPS: diff from RTC="));
        Serial.print(timediff);
        Serial.print(F("s"));

        // set if necessary
        if (setTime == 1) {
            if (abs(timediff) < 3/*secs*/) {
                // insignificant difference
                setTime = 0; //don't set
                datetimeSetTS = nowTS; //set flag, like it was set
                Serial.print(F(" - not updated"));
            }
        }

        // we need to set it
        if (setTime) {
            // the flag only after a verified write - otherwise the next second sets it again (the rules above
            // still hold), see rtcSet()
            if (rtcSet(gpsNow)) {
                datetimeSetTS = nowTS; //set flag
                Serial.print(F(" - updated"));
            }
        }
        Serial.println();
    }

    // store (update) GPS position in config struct
    if (setPosition) {
        Serial.print(F("\nGPS: position updated, hdop ")); // hundredths
        Serial.print(config.hdop_x100);
        Serial.print(F("=>"));
        Serial.println(hdop_x100);

        config.latitude = gps.location.lat();
        config.longitude = gps.location.lng();
        config.hdop_x100 = hdop_x100;

        positionSetTS = nowTS; //set flag
    }

    return 0;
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
