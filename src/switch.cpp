/*
 * switch times from the sun (sunset / sunrise at the set sun altitude) and control of the switch (relay)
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

#include <SolarCalculator.h>

#include "DateTime.h"
#include "eeprom.h"
#include "display.h"
#include "globals.h"


// pin for controling the switch (LOW=active, switch is ON)
constexpr int switchPin = 12;

// switch state: true=ON, false=OFF
static bool currentSwitchState = false;
#ifdef FEATURE_SWITCH_DELAY
// planned future switch state: true=ON, false=OFF
static bool newSwitchState = false;
// if currentSwState!=newSwState, then here is the start of the delay period (millis())
static unsigned long switchDelayStartTS;
#endif


static unsigned long switchTimesCalcTS = 0; // switch times re-calculation timestamp
static DateTime nextCalcUtc; // next re-calculation at the next solar noon (UTC)

DateTime sunsetTimeLocal; // sunset localtime
DateTime sunriseTimeLocal; // sunrise localtime
DateTime switchOnTimeUtc; // evening utc
DateTime switchOnTimeLocal; // evening localtime
DateTime switchOffTimeUtc; // morning utc
DateTime switchOffTimeLocal; // morning localtime


// initialize the switch pin for output
void initSwitch()
{
    //this should make the pin being already in HIGH state during the pinmode change to OUTPUT
    pinMode(switchPin, INPUT_PULLUP);
    delay(1);
    pinMode(switchPin, OUTPUT);
    digitalWrite(switchPin, HIGH); //for sure, but should be already in HIGH state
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
    gpsPoll(); // the float calculation takes a while, called 5x in a row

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
        //Serial.println(F("calc: not necessary"));
        return +1; //not necessary
    }

    if (nowUtc.year() == 2000/*rtc not set*/ || config.hdop_x100 < 0/*position not valid*/) {
        Serial.println(F("\nSwitch: time or position is not valid"));
        return -1; // input data not valid
    }

    //Serial.println(F("\nSwitch: calculating switch times"));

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

    // debug print position and switch times
    char buf[32];
    Serial.print(F("\n\nGPS position:   "));
    //printFloat(buf, config.latitude, 6);
    printFloat(buf, config.latitude, 4, false, 7, false); //for optimizer - the same call as in display.cpp
    buf[7] = ',';
    buf[8] = ' ';
    //printFloat(buf, config.longitude, 6);
    printFloat(buf + 9, config.longitude, 4, false, 7, false); //for optimizer - the same call as in display.cpp
    buf[16] = '\0'; // terminate the string
    Serial.println(buf);

    Serial.print(F("Sw-ON (local):  "));
    printDateTime(buf, switchOnTimeLocal);
    Serial.println(buf);
    Serial.print(F("Sw-OFF (local): "));
    printDateTime(buf, switchOffTimeLocal);
    Serial.println(buf);

    // values changed redraw screen
    refreshScreen = true;

    // mark calc time
    switchTimesCalcTS = nowTS;
    return 0; // OK
}


// set the relay to the given state: true=ON, false=OFF
static void setSwitch(bool state)
{
    if (state) {
        Serial.println(F("\n*** ON ***"));
        digitalWrite(switchPin, LOW); //lights on
    }
    else  {
        Serial.println(F("\n*** OFF ***"));
        digitalWrite(switchPin, HIGH); //lights off
    }
    //currentSwitchState = state;
    currentSwitchState = !digitalRead(switchPin); //get the real value, LOW=switch is ON
}


// check switch status
// switch as necessary according to the current time and desired state
// returns: the real inspected state of the switch (true=ON, false=OFF)
bool checkSwitch(const DateTime& nowUtc)
{
    // check for desired state
    bool desiredState = nowUtc >= switchOnTimeUtc && nowUtc < switchOffTimeUtc;

#ifdef FEATURE_SWITCH_DELAY
    unsigned long nowTS = millis();

    // if the switch is switched different than desired
    if (currentSwitchState != desiredState) {
        if (newSwitchState != desiredState) {
            // start countdown of time delay
            switchDelayStartTS = nowTS;
            newSwitchState = desiredState;
        }
    }
    else {
        // current state is the same as desired. reset any possible future changes
        newSwitchState = desiredState;
    }

    // if plan to switch to the new state
    if (newSwitchState != currentSwitchState) {

        /*Serial.print(F("desir="));
        Serial.print(desiredState);
        Serial.print(F(", cur="));
        Serial.print(currentSwitchState);
        Serial.print(F(", new="));
        Serial.print(newSwitchState);
        Serial.print(F(", switch delay="));
        Serial.print(nowTS - switchDelayStartTS);
        Serial.print(F(", config delay="));
        Serial.println(static_cast<unsigned long>(config.switchTimeDelay) * 1000ul);*/

        unsigned long cfgDelay = static_cast<unsigned long>(config.switchTimeDelay) * 1000ul;
        if (nowTS - switchDelayStartTS >= cfgDelay) {
            // time delay has elapsed
            setSwitch(newSwitchState);
        }
    }
#else
    // no delay - switch as soon as the desired state changes
    if (currentSwitchState != desiredState)
        setSwitch(desiredState);
#endif

    // inspect real state (true=switch is ON)
    return !digitalRead(switchPin); // LOW=switch is ON
}


// return number of seconds to the nearest switch to the given state
// state = true for switch-ON, false for switch-OFF
// a negative value on return = already was switched
long timeToSwitch(const DateTime& nowUtc, bool state)
{
    if (currentSwitchState == state)
        return -1; //already switched to the desired state
#ifdef FEATURE_SWITCH_DELAY
    if (newSwitchState == state && currentSwitchState != state) {
        // the new state is awaited
        long diff = (millis() - switchDelayStartTS) / 1000ul;
        return config.switchTimeDelay - diff;
    }
    long diff = ((state ? switchOnTimeUtc : switchOffTimeUtc) - nowUtc).totalseconds() + config.switchTimeDelay;
#else
    long diff = ((state ? switchOnTimeUtc : switchOffTimeUtc) - nowUtc).totalseconds();
#endif
    return diff;
}


