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


unsigned long datetimeSetTS = 0; // last time of setting RTC clocks
static unsigned long positionSetTS = 0; // last time of setting gps position
bool gpsHdopFresh = false; // fresh GGA data (hdop + satellites), set by gpsUpdate() every second
bool gpsFixFresh = false;  // fresh location = GPS has a fix now, set by gpsUpdate() every second

// number of GPS module resets since last restart (diagnostic screen)
uint16_t gpsNumResets = 0;
// number of RMC/GGA mismatches since last restart (added to "GPS vadna data" on the diagnostic screen)
uint16_t gpsNumMismatches = 0;

// stats of "gps serial line" processed data, accumulate in periods of 10s
// stats period: 0:((millis()/10000ul)%2)==0, 1:((millis()/10000ul)%2)==1, -1:uninitialized
// index to following stats buckets (0 or 1)
static int8_t statsPeriod = -1;
// stats buckets
static unsigned long charsProcessed[2] = {0, 0};
//unsigned long sentencesWithFix[2] = {0, 0};
static unsigned long failedChecksum[2] = {0, 0};
static unsigned long passedChecksum[2] = {0, 0};

// 6 statsperiods (60 s) in a row without a valid sentence -> reset the module
static uint8_t silentPeriods = 0;
// stats periods since the last verified fix, see gpsUpdate()
static uint16_t noFixPeriods = 0;


// ===== verification of received GPS sentences =====

// RMC x GGA match: the last fix of each sentence (time hhmmsscc, NO_FIX = none)
struct NmeaFix {
    uint32_t time; //time in "decimal code" hhmmsscc (centiseconds)
    float lat, lng;
};
// no-fix constant for NmeaFix.time
constexpr uint32_t NO_FIX = UINT32_MAX; //0 = 00:00:00.00 = midnight is a valid time
// max. RMC x GGA difference of lat and lng (0.001 deg @50N: ~111 m N-S, ~72 m E-W)
constexpr float MATCH_TOLERANCE_DEG = 0.001;

// temporary storage for the last RMC and GGA fixes
static NmeaFix rmcFix = {NO_FIX, 0, 0};
static NmeaFix ggaFix = {NO_FIX, 0, 0};

// the last verified fix - gpsUpdate() uses it, not gps.* (a newer unverified sentence may have come since)
static unsigned long verifiedTS = 0; //millis() timestamp of the last verified fix
static DateTime verifiedTime; //verified date and time from the last fix
static float verifiedLat, verifiedLng; //verified position from the last fix
static int16_t verifiedHdop_x100; //HDOP of the verified fix (from its GGA) - decides about storing it
static uint8_t verifiedSats; //satellites of the verified fix (from its GGA) - sanity check


// pair RMC and GGA with the same fix time (any order), positions must agree within MATCH_TOLERANCE_DEG
// -> a corrupted sentence that passed the checksum never sets the RTC or the stored position
static void gpsRmcGgaMatch()
{
    bool isRmc = gps.date.isUpdated(); //sentence is RMC, date is only in RMC
    bool isGga = gps.hdop.isUpdated(); //sentence is GGA, hdop is only in GGA
    bool hasFix = gps.location.isUpdated() && gps.time.isUpdated(); //location is updated only if there is a fix

    // clear the "updated" flags for the next sentence
    gps.date.value();
    gps.hdop.value();
    uint32_t time = gps.time.value(); //when fix occurred, valid time in hhmmsscc
    gps.location.rawLat();

    if (isRmc == isGga)
        return; //both are false=any other sentence, both are true=WTF!?

    // RMC or GGA must have arrived. fill the corresponding storage structure
    NmeaFix &f = isRmc ? rmcFix : ggaFix;
    f.time = hasFix ? time : NO_FIX;
    f.lat = gps.location.lat(); // float: precise enough (~4e-6 deg), its code is already linked
    f.lng = gps.location.lng();

    // wait for the both sentences with the same time
    if (rmcFix.time == NO_FIX || rmcFix.time != ggaFix.time)
        return; //sentences don't have matching time, or no fix => just wait for the other one

    // both sentences have fix and the same time - check proximity of positions
    if (fabs(rmcFix.lat - ggaFix.lat) <= MATCH_TOLERANCE_DEG
            && fabs(rmcFix.lng - ggaFix.lng) <= MATCH_TOLERANCE_DEG) {
        // positions are close enough - store verified data
        verifiedTS = millis(); //nowTS of the last successful fix
        //noFixPeriods = 0; //we have a fix => reset counter

        verifiedTime = DateTime(gps.date.year(), gps.date.month(), gps.date.day(), // date from this pair's RMC
                gps.time.hour(), gps.time.minute(), gps.time.second());
        verifiedLat = f.lat;
        verifiedLng = f.lng;
        verifiedHdop_x100 = gps.hdop.value(); //the latest GGA = this pair's
        verifiedSats = gps.satellites.value();
    }
    else {
        Serial.println(F("\nGPS: RMC/GGA mismatch")); //everything is fine, but the positions don't match
        if (gpsNumMismatches < 0xFFFF)
            ++gpsNumMismatches;
    }

    // reset for future sentences
    rmcFix.time = ggaFix.time = NO_FIX; //each pair once
}


// ===== gps functions =====

// read waiting GPS data (see globals.h)
// call this often to read all waiting GPS data and feed it to the NMEA parser
void gpsPoll()
{
    while (gpsSerial.available()) {
        if (gps.encode(gpsSerial.read())) //gps.encode() returns true if a valid sentence was parsed
            gpsRmcGgaMatch(); //run check procedure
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


// GPS module reset when no valid sentence arrives (hung module), see README "4b"
// UBX-CFG-RST cold start + HW reset (the hardest one: clears all stored data, a fix takes >= 30 s),
// then the module sends all sentences again
static void gpsReset()
{
    // reset command to gps module
    static const uint8_t cmd[] PROGMEM = {0xB5, 0x62, 0x06, 0x04, 0x04, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x0C, 0x5D};
    
    Serial.println(F("\nGPS: module reset"));
    for (uint8_t i = 0; i < sizeof(cmd); ++i)
        gpsSerial.write(pgm_read_byte(cmd + i));

    Serial.println(F("Blocking wait for 1s"));
    delay(1000); // let the module restart (incoming chars don't matter now)

    if (gpsNumResets < 0xFFFF)
        ++gpsNumResets;

    gpsMinimalSentences(); // no more waiting in this function (millis() > 1000), ~0.2 s
}


// once per second: reception stats, fresh flags, resync of the RTC time and the stored position
// returns: 0=OK, -1=err no gps signal, +1=sync not necessary, +2=not good conditions for resync
int gpsUpdate(const DateTime& nowUtc)
{
    unsigned long nowTS = millis();
    unsigned int hoursSinceRtcResync = (nowTS - datetimeSetTS) / (3600ul * 1000ul);

    // update stats of processed data
    // sp=pointer to actually displayed, otherSp=gathered data for next period
    int8_t sp = (nowTS / 10000ul) % 2;
    if (sp != statsPeriod) {
        // sp points to the "new production" period, otherSp is initialized for gathering data
        // gps library counters report cumulative values since the module start
        int8_t otherSp = (sp + 1) % 2;

        // store counter's "start offset" to the new period,
        // then finish currently used period stats (diff from its start offset)
        charsProcessed[otherSp] = gps.charsProcessed();
        charsProcessed[sp] = charsProcessed[otherSp] - charsProcessed[sp];
        //sentencesWithFix[otherSp] = gps.sentencesWithFix();
        //sentencesWithFix[sp] = sentencesWithFix[otherSp] - sentencesWithFix[sp];
        failedChecksum[otherSp] = gps.failedChecksum();
        failedChecksum[sp] = failedChecksum[otherSp] - failedChecksum[sp];
        passedChecksum[otherSp] = gps.passedChecksum();
        passedChecksum[sp] = passedChecksum[otherSp] - passedChecksum[sp];

        /*/Serial.print(F("charsProcessed="));
        Serial.println(charsProcessed[sp]);
        //Serial.print(F("sentencesWithFix="));
        //Serial.println(sentencesWithFix[sp]);
        Serial.print(F("failedChecksum="));
        Serial.println(failedChecksum[sp]);
        Serial.print(F("passedChecksum="));
        Serial.println(passedChecksum[sp]);*/

        // 60 sec without a valid sentence => reset gps module
        // if at least one valid sentence received reset counter, otherwise increment
        silentPeriods = passedChecksum[sp] ? 0 : silentPeriods + 1;
        if (silentPeriods >= 6) { //if one minute of silence
            silentPeriods = 0;
            gpsReset();
        }

        // ~2.3 days (20000 periods) without a verified fix => reset (may indicate a stuck gps)
        // !! EXPENSIVE TEST (32-bit compare) !!
        noFixPeriods = (nowTS - verifiedTS < 10000ul) ? 0 : noFixPeriods + 1; //reset if we recently had a fix
        if (noFixPeriods >= 20000) {
            noFixPeriods = 0;
            gpsReset();
        }

        // switch active period
        statsPeriod = sp;
    }

    int16_t hdop_x100 = -1; //HDOP in hundredths (375 = 3.75), -1 = invalid value - integer: no float compares
    int8_t setTime = 0; //0=false, 1=set if necessary, 2=force
    bool setPosition = false;

    // freshness of the GPS data, once per second here - now used only for display and gpsTest()
    // (each TinyGPS++ age() is inlined: millis() call + 32-bit compare, ~35 B per use)
    // !! EXPENSIVE TEST (32-bit compare) !!
    gpsHdopFresh = gps.hdop.age() < GPS_FRESH_MS; //hdop + satellites (committed together from GGA)
    gpsFixFresh = gps.location.age() < GPS_FRESH_MS; //location is committed only from sentences with a fix

    // msec since last verified GPS fix. condition will fail every 49 days (millis() overflow)
    unsigned long verifiedAge = verifiedTS ? nowTS - verifiedTS : ULONG_MAX; // see gpsRmcGgaMatch()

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
    if (verifiedAge < GPS_FRESH_MS) { // HDOP of the verified fix only - the time and position stored come from it
        int16_t h = verifiedHdop_x100; // hundredths
        int sats = verifiedSats;
        if (h > 8000) {
            ; //useless value (> 80.00)
        }
        else if (h < 10/*0.1=too good to be true*/
                || sats < 3/*not enough for fix*/
                || sats > 30/*too many to be true*/) {
            Serial.print(F("\nGPS: suspicious data: hdop="));
            Serial.print(h); // hundredths
            Serial.print(F(", sats="));
            Serial.println(sats);
        }
        else
            hdop_x100 = h; //verified hdop value from a fix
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
        else { //quality is not good (< 80.00, worse values are dropped above)

            if (nowUtc.year() == 2000/*probably RTC not set*/
                    || datetimeSetTS == 0/*rtc was not set since restart*/
                    || hoursSinceRtcResync >= 168/*long time since RTC resync*/) {
                // poor, but the time of a verified fix is accurate anyway (HDOP matters for the position)
                setTime = 1; //if necessary
            }
            if (hdop_x100 < 5000/*< 50.00*/ && config.hdop_x100 < 0/*position not set*/) {
                // poor, but we have at least something. set position
                setPosition = true;
            }
        }
    }

    // if wanna set, but no verified fix (RMC==GGA) or too old (1000 msec)
    // (date/time come from every RMC, even without a fix - from the module's own clock, the pair needs a fix)
    if (setTime && verifiedAge > 1000) {
        Serial.println(F("\nGPS: no reliable time yet"));
        setTime = 0; //false
    }
    if (setPosition && verifiedAge >= GPS_FRESH_MS) {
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
        DateTime gpsNow = verifiedTime;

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

        config.latitude = verifiedLat;
        config.longitude = verifiedLng;
        config.hdop_x100 = hdop_x100; //verified hdop value from a fix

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
