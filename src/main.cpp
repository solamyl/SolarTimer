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
#include "config.h"
#include "display.h"
#include "globals.h"


/**** GLOBALS ****/

// version string
const char * appVersion = "SolarTimer v1.2.1";

// The TinyGPSPlus object
TinyGPSPlus gps;
// The serial connection to the GPS device
SoftwareSerial ss(4/*RXpin*/, 3/*TXpin*/);

// uRTCLib rtc; RTC time is in UTC
uRTCLib rtc(0x68); //i2c addr

// eeprom memory 4096 bytes
AT24C32 eeprom(0x57); //i2c addr

// lcd display
LcdDisplay lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);  // address and size see globals.h, class FEATURE_LCD_UTF8 (globals.h)

// buttons
Button buttonSelect(9/*pin*/);
AutoRepeatButton buttonPlus(8/*pin*/, 1000/*delay*/, 100/*rate*/);
AutoRepeatButton buttonMinus(7/*pin*/, 1000/*delay*/, 100/*rate*/);
LongPressDetector detectReset(&buttonSelect, 3000);

// uptime counter (secs)
unsigned long uptimeSecs = 0;



// turn off the NMEA sentences TinyGPS++ doesn't use (GSV, GSA, VTG, GLL) -> only RMC + GGA remain,
// ~70 % less data on the 9600 Bd line (fewer dropped chars, less time in the SoftwareSerial RX interrupt)
// u-blox NEO-6M: $PUBX,40,<msg>,<rate I2C>,<UART1>,<UART2>,<USB>,<SPI>,0 with rate 0 = off
// (the same commands as tools/gps_passthrough). Checksum after '*' = XOR of all chars between '$' and '*',
// in hex; precomputed (Python: functools.reduce(lambda a, c: a ^ ord(c), "PUBX,40,GSV,0,0,0,0,0,0", 0)).
// Computing it at runtime cost +106..142 B flash (measured 2026-12-26), snprintf ~1.5 KB.
// temporary setting in the module's RAM only, nothing saved: after a power cycle the module sends all
// sentences again - and setup() runs again at the same power-up. Ignored by other modules (just more data).
static void gpsMinimalSentences()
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


/**** MAIN ****/

// watchdog off right after a reset, before the C runtime starts (section .init3): after a watchdog reset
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
    ss.begin(9600);

    // init rtc
    rtc.set_model(URTCLIB_MODEL_DS3231);
    //rtc.set_12hour_mode(false); //24h mode
    if (!rtc.enableBattery()) {
        Serial.println("RTC: battery error!");
        //const char * msg[] = {"RTC:", "battery error!", ""};
        //debugPrint(msg);
    }
    // refresh data from RTC HW in RTC class object so flags like rtc.lostPower(), rtc.getEOSCFlag(), etc, can get populated
    rtc.refresh();
    if (rtc.lostPower()) {
        Serial.print("RTC: power lost");
        Serial.print(" - resetting!");
        Serial.println();
        //const char * msg[] = {"RTC:", "power lost", " - resetting!", ""};
        //debugPrint(msg);
        // RTCLib::set(byte second, byte minute, byte hour, byte dayOfWeek, byte dayOfMonth, byte month, byte year)
        rtc.set(0, 0, 0, 6, 1, 1, 0);
        rtc.lostPowerClear();
    }

    // load config
    if (config.loadData() < 0) {
        // config is not valid
        Serial.print("EEPROM: invalid content");
        Serial.print(" - resetting!");
        Serial.println();
        //const char * msg[] = {"EEPROM:", "invalid content", " - resetting!", ""};
        //debugPrint(msg);
        config = Config_s(); //reseting with defaults
        config.updateCrc();
        config.saveData();
    }
    config.debugPrint();

    // buttons init
    buttonSelect.begin();
    buttonPlus.begin();
    buttonMinus.begin();
    detectReset.begin();

    // print misc info
    debugInfo();

    // GPS: only the sentences we use
    gpsMinimalSentences();

#ifdef FEATURE_WATCHDOG
    // watchdog on - from now on loop() must run at least once in 8 s, otherwise reset (see globals.h);
    // at the end of setup(): the start takes > 1 s (gpsMinimalSentences)
    wdt_enable(WDTO_8S);
    Serial.println(F("Watchdog: 8 s"));
#endif
}


// read waiting GPS data (see globals.h)
void pollGps()
{
    while (ss.available()) {
        gps.encode(ss.read());
    }
}


// poll everything that has to be served often: GPS serial buffer and buttons
// call ONLY from loop() between the finished steps, never from inside display(), calculateSwitchTimes() etc.:
// handleButtons() changes the program state - next screen + refreshScreen (display() clears it at its end,
// so a key press would be lost and the screen drawn half old / half new), config values (switch ON/OFF times
// computed with different settings), and RESET even sets the RTC, saves the config and reboots.
// Inside long operations call only pollGps() - it just feeds the NMEA parser.
static void pollInputs()
{
    pollGps();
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

    // if config has changed
    bool recalc = false;
    if (!config.isCrcValid()) {
        recalc = true;
        refreshScreen = true;
        config.updateCrc();
        config.saveData();
        config.debugPrint();
    }

    // refresh things - do once per second
    if (refreshScreen || (now - last) >= 999/*little bit less than 1sec*/) {

        Serial.print(now);
        Serial.print(" \t");

        // update uptime counter
        acc += now - last;
        uptimeSecs += acc / 1000;
        acc %= 1000;

        // get fresh time from RTC (I2C read only here - once per second, not on every loop() pass:
        // less bus traffic, so a spike from switching the contactor hits a transfer much less likely)
        rtc.refresh();
        
        DateTime nowUtc = rtcCurrentTime();
        char buf[32];
        printDateTime(buf, nowUtc);
        Serial.print(buf);
        Serial.print(" \t");

        // resync locality and rtc if necessary
        gpsSync(nowUtc);

        pollInputs(); //call often

        calculateSwitchTimes(nowUtc, recalc);
        checkSwitch(nowUtc);

        pollInputs(); //call often

unsigned long t1, t2;
t1=millis();
        // refresh display
        display(nowUtc);
t2=millis();Serial.print("display(): ");Serial.println(t2-t1);

        // notice timestamp of the last "refresh"
        last = now;
    }

    // handle gps and buttons - call often
    pollInputs();
}


// debug print to the serial console
// message is split into pieces for better sharing of parts of the messages
// one space is inserted between the strings
// last string must be empty "\0"
void debugPrint(const char * str[], bool newLine/*=true*/)
{
    int i = 0;
    while (str[i][0] != '\0') {
        Serial.print(str[i]);
        Serial.print(" ");
        i++;
    }
    if (newLine)
        Serial.println();
}


// misc debug info
void debugInfo()
{
    /*Serial.print("sizeof(gps)=");
    Serial.println(sizeof(gps));
    Serial.print("sizeof(ss)=");
    Serial.println(sizeof(ss));
    Serial.print("sizeof(rtc)=");
    Serial.println(sizeof(rtc));
    Serial.print("sizeof(eeprom)=");
    Serial.println(sizeof(eeprom));
    Serial.print("sizeof(lcd)=");
    Serial.println(sizeof(lcd));
    Serial.print("sizeof(buttonSelect)=");
    Serial.println(sizeof(buttonSelect));
    Serial.print("sizeof(buttonPlus)=");
    Serial.println(sizeof(buttonPlus));
    Serial.print("sizeof(buttonMinus)=");
    Serial.println(sizeof(buttonMinus));
    Serial.print("sizeof(detectReset)=");
    Serial.println(sizeof(detectReset));
    Serial.print("sizeof(uptimeSecs)=");
    Serial.println(sizeof(uptimeSecs));*/
    
    /*Serial.print("sizeof(config)=");
    Serial.println(sizeof(config));
    Serial.print("sizeof(DateTime::daysInMonth)=");
    Serial.println(sizeof(uint8_t)*12);
    Serial.print("sizeof(backlightTS)=");
    Serial.println(sizeof(backlightTS));
    Serial.print("sizeof(backlightOn)=");
    Serial.println(sizeof(backlightOn));
    Serial.print("sizeof(refreshScreen)=");
    Serial.println(sizeof(refreshScreen));
    Serial.print("sizeof(screenSelector)=");
    Serial.println(sizeof(screenSelector));*/

    /*Serial.print("sizeof(datetimeSetTS)=");
    Serial.println(sizeof(datetimeSetTS));
    Serial.print("sizeof(positionSetTS)=");
    Serial.println(sizeof(unsigned long));
    Serial.print("sizeof(switchTimesCalcTS)=");
    Serial.println(sizeof(unsigned long));
    Serial.print("sizeof(sunsetTimeLocal)=");
    Serial.println(sizeof(sunsetTimeLocal));
    Serial.print("sizeof(sunriseTimeLocal)=");
    Serial.println(sizeof(sunriseTimeLocal));
    Serial.print("sizeof(switchOnTimeUtc)=");
    Serial.println(sizeof(switchOnTimeUtc));
    Serial.print("sizeof(switchOnTimeLocal)=");
    Serial.println(sizeof(switchOnTimeLocal));
    Serial.print("sizeof(switchOffTimeUtc)=");
    Serial.println(sizeof(switchOffTimeUtc));
    Serial.print("sizeof(switchOffTimeLocal)=");
    Serial.println(sizeof(switchOffTimeLocal));
    Serial.print("sizeof(TZ_offset)=");
    Serial.println(sizeof(const TimeSpan));
    Serial.print("sizeof(DST_offset)=");
    Serial.println(sizeof(const TimeSpan));*/

    /*Serial.print("sizeof(currentSwitchState)=");
    Serial.println(sizeof(bool));
    Serial.print("sizeof(newSwitchState)=");
    Serial.println(sizeof(bool));
    Serial.print("sizeof(switchDelayStartTS)=");
    Serial.println(sizeof(unsigned long));*/

    /*Serial.print("sizeof(DateTime)=");
    Serial.println(sizeof(DateTime));
    Serial.print("sizeof(TimeSpan)=");
    Serial.println(sizeof(TimeSpan));
    Serial.print("sizeof(Button)=");
    Serial.println(sizeof(Button));
    Serial.print("sizeof(int)=");
    Serial.println(sizeof(int));
    Serial.print("sizeof(long)=");
    Serial.println(sizeof(long));
    Serial.print("sizeof(float)=");
    Serial.println(sizeof(float));*/
}