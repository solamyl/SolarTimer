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

    // == SELECT ==
    if (buttonSelect.wasPressed()) {
        Serial.println(F("\n[SEL]"));
        backlightTS = nowTS;
        refreshScreen = true; //refresh always after keypress

        if (!backlightOn) {
            // just light up the display
        }
        else {
            nextScreen(); //advance to the next screen
        }
    }

    uint8_t scr = getActiveScreen();

    // == PLUS ==
    if (buttonPlus.wasPressed()) {
        Serial.println(F("\n[+]"));
        backlightTS = nowTS;
        refreshScreen = true; //refresh always after keypress
    
        if (!backlightOn) {
            // just light up the display
        }
        else if (scr == 0x10) {
            config.switchSunAltitude_x10 += 1;
            if (config.switchSunAltitude_x10 > 900)
                config.switchSunAltitude_x10 = 900;
        }
#ifdef FEATURE_SWITCH_DELAY
        else if (scr == 0x11) {
            config.switchTimeDelay += 10;
            if (config.switchTimeDelay > 990)
                config.switchTimeDelay = 990;
        }
#endif
    }

    // == MINUS ==
    if (buttonMinus.wasPressed()) {
        Serial.println(F("\n[-]"));
        backlightTS = nowTS;
        refreshScreen = true; //refresh always after keypress

        if (!backlightOn) {
            // just light up the display
        }
        else if (scr == 0x10) {
            config.switchSunAltitude_x10 -= 1;
            if (config.switchSunAltitude_x10 < -900)
                config.switchSunAltitude_x10 = -900;
        }
#ifdef FEATURE_SWITCH_DELAY
        else if (scr == 0x11) {
            config.switchTimeDelay -= 10;
            if (config.switchTimeDelay < 0)
                config.switchTimeDelay = 0;
        }
#endif
    }  
}
