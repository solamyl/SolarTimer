/*
 * button handling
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
#include <avr/wdt.h>

#include "eeprom.h"
#include "display.h"
#include "globals.h"


// add delta to v, keep v within lo..hi interval
static void clampAdd(int16_t &v, int16_t delta, int16_t lo, int16_t hi)
{
    v += delta;
    if (v > hi) v = hi;
    if (v < lo) v = lo;
}


// handle buttons
// call often for being responsive
void handleButtons()
{
    //Serial.println(F("handleButtons()"));
    unsigned long nowTS = millis();

    buttonSelect.read();
    buttonPlus.read();
    buttonMinus.read();
    detectReset.read();

    // == RESET ==
    if (detectReset.wasPressed()) {
        Serial.println(F("\n[RESET]"));

        lcd.noBacklight(); //give sign of reset activation

        rtcReset();

        config = Config_s(); //reset config with defaults
        config.saveData();

        //Serial.println(F("!! Configuration and RTC was set to defaults !!"));
        Serial.println(F("Config and RTC - reset"));
        Serial.println(F("Restarting"));
        delay(1);

        // this should cause the device reboot - set the watchdog for the shortest timeout and wait
        // BUT: old bootloader does not disable watchdog after the restart, so it will cycle in restarts indefinitely
        wdt_enable(WDTO_15MS);   // shortest timeout

        while (true) {
            Serial.println(F("."));
            delay(5);
        }
        // this place should never be reached
    }

    // == SELECT, PLUS, MINUS ==
    int8_t sel, plus, minus;
    if ((sel = buttonSelect.wasPressed()))
        Serial.println(F("\n[SEL]"));
    if ((plus = buttonPlus.wasPressed()))
        Serial.println(F("\n[+]"));
    if ((minus = buttonMinus.wasPressed()))
        Serial.println(F("\n[-]"));

    if (sel + plus + minus == 0)
        return; //no button pressed

    backlightTS = nowTS; //light 60s from now
    refreshScreen = true; //redraw display after keypress
    if (!backlightOn) //if backlight was not on
        return; //just light up the display, don't process the keys

    if (sel)
        nextScreen(); //advance to the next screen

    uint8_t scr = getActiveScreen();
    if (scr == 0x10) //sun altitude +/-
        clampAdd(config.switchSunAltitude_x10, (plus - minus), -900, 900);
#ifdef FEATURE_SWITCH_DELAY
    else if (scr == 0x11) //switch delay +/-
        clampAdd(config.switchTimeDelay, (plus - minus) * 10, 0, 990);
#endif
}
