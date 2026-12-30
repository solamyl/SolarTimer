/*
 * main program functions setup() and loop()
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

#include <TinyGPSPlus.h>
#include <SoftwareSerial.h>
#include <uRTCLib.h>
#include <at24c32.h>
#include <LCDI2C_Generic.h>
#include <Mini_Button.h>

#include "DateTime.h"
#include "eeprom.h"
#include "display.h"
#include "globals.h"


/**** GLOBALS ****/

// The TinyGPSPlus object
TinyGPSPlus gps;
// The serial connection to the GPS device
SoftwareSerial gpsSerial(4/*RXpin*/, 3/*TXpin*/);

// uRTCLib rtc; RTC time is in UTC
uRTCLib rtc(0x68); //i2c addr

// eeprom memory 4096 bytes
AT24C32 eeprom(0x57); //i2c addr
// app configuration and persistent statistics - stored in the EEPROM (see eeprom.h)
Config_s config;
Stats_s stats;

// lcd display
LcdDisplay lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);  // address and size see globals.h, class FEATURE_LCD_UTF8 (globals.h)

// buttons
Button buttonSelect(9/*pin*/);
AutoRepeatButton buttonPlus(8/*pin*/, 1000/*delay*/, 100/*rate*/);
AutoRepeatButton buttonMinus(7/*pin*/, 1000/*delay*/, 100/*rate*/);
LongPressDetector detectReset(&buttonSelect, 3000);

// uptime counter (secs)
unsigned long uptimeSecs = 0;



// WATCHDOG OFF right after a reset, before the C runtime starts (section .init3): after a watchdog reset
// (FEATURE_WATCHDOG or the RESET procedure in buttons.cpp) it stays on with the shortest timeout (16 ms)
// and would reset the program again and again during the start.
// Optiboot (nano_new) already does the same before it starts the program (MCUSR = 0, watchdog off), so this
// is just a safety net for a board without a bootloader (uploaded by an ISP programmer). It doesn't help with
// the old bootloader (nano_old) - that one loops before the program starts, see FEATURE_WATCHDOG (globals.h).
// Always compiled in, also with FEATURE_WATCHDOG off (the RESET procedure restarts through the watchdog), ~10 B.
void earlyInit() __attribute__((naked, used, section(".init3")));
void earlyInit()
{
    MCUSR = 0; // WDRF (watchdog reset flag) must be cleared, otherwise the watchdog can't be turned off
    wdt_disable();
}



/**** MAIN ****/

void setup()
{
    // put your setup code here, to run once:
    Serial.begin(115200);
    while (!Serial) {
        ;
    }

    // I2C timeout - before the first transfer
    i2cInit();

    // display init
    lcd.init();

    // prepare output
    initSwitch();

    // serial port to gps
    gpsSerial.begin(9600);

    // persistent statistics: count this start (power-up or restart) - before the RTC check
    // (rtcBatteryFailed is cleared at a power-up, the check below can only set it)
    statsStart();

    // init rtc (battery mode, clock stopped during the power cut -> reset)
    rtcInit();

    // load config (defaults if not valid)
    configLoad();

    // buttons init
    buttonSelect.begin();
    buttonPlus.begin();
    buttonMinus.begin();
    detectReset.begin();

    // GPS: only the sentences we use
    gpsMinimalSentences();

#ifdef FEATURE_WATCHDOG
    // watchdog on - from now on loop() must run at least once in 8 s, otherwise reset (see globals.h);
    // at the end of setup(): the start takes > 1 s (gpsMinimalSentences)
    wdt_enable(WDTO_8S);
    Serial.println(F("Watchdog: 8s"));
#endif

    Serial.println(F("Setup complete\n===\n"));
}


// poll everything that has to be served often: GPS serial buffer and buttons
// call ONLY from loop() between the finished steps, never from inside display(), calculateSwitchTimes() etc.:
// handleButtons() changes the program state - next screen + refreshScreen (display() clears it at its end,
// so a key press would be lost and the screen drawn half old / half new), config values (switch ON/OFF times
// computed with different settings), and RESET even sets the RTC, saves the config and reboots.
// Inside long operations call only gpsPoll() - it just feeds the NMEA parser.
static void pollInputs()
{
    gpsPoll();
    i2cCheck(); // after the I2C operations of the previous step (RTC, EEPROM, display)
    handleButtons();
}


void loop()
{
#ifdef FEATURE_WATCHDOG
    wdt_reset(); // the program is alive (a loop() pass takes max. a few hundred ms, see the I2C timeout)
#endif

    // put your main code here, to run repeatedly:
    // timestamp (from millis()) of the last screen update (not loop() run!!)
    static unsigned long last = 0;
    // accumulator of milisecs for updating uptime counter
    static unsigned int acc = 0;

    unsigned long now = millis();
    //Serial.println(now);

    // if config has changed in RAM (invalid CRC)
    // save it, re-calc the switch times and redraw the screen
    bool recalc = false;
    if (!config.isCrcValid()) {
        recalc = true;
        refreshScreen = true;
        config.saveData();
        //config.debugPrint();
    }

    // refresh things - do once per second
    if (refreshScreen || (now - last) >= 999/*little bit less than 1sec*/) {

        Serial.print(now);
        Serial.print(F(" \t"));

        // update uptime counter
        acc += now - last;
        uptimeSecs += acc / 1000;
        acc %= 1000;
        statsUpdate(); // total uptime, saved once an hour

        // get fresh time from RTC (I2C read only here - once per second, not on every loop() pass:
        // less bus traffic, so a spike from switching the contactor hits a transfer much less likely)
        rtc.refresh();
        
        DateTime nowUtc = rtcCurrentTime();
        char buf[32];
        printDateTime(buf, nowUtc);
        Serial.print(buf);
        Serial.print(F(" \t"));

        // current config hdop and seconds since last RTC resync
        Serial.print(config.hdop_x100);
        Serial.print(F(", "));
        Serial.print((now - datetimeSetTS) / 1000);
        Serial.print(F(" \t"));

        // resync locality and rtc if necessary
        gpsUpdate(nowUtc);

        Serial.print(gps.hdop.value());
        Serial.print(F("-"));
        Serial.print(gps.satellites.value());
        Serial.print(gpsFixFresh ? F(" fix") : F(" ---"));
        Serial.print(F(" \t"));

        pollInputs(); //call often

        calculateSwitchTimes(nowUtc, recalc);
        bool sw = checkSwitch(nowUtc);
        Serial.print(sw ? F("ON") : F("OFF"));
        Serial.print(F(" \t"));

        pollInputs(); //call often

//unsigned long t1, t2;
//t1=millis();
        // refresh display
        display(nowUtc);
//t2=millis();Serial.print(F("display(): "));Serial.println(t2-t1);

        // end of 1 sec line
        Serial.println();

        // notice timestamp of the last "refresh"
        last = now;
    }

    // handle gps and buttons - call often
    pollInputs();
}

