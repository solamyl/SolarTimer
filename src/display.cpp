/*
 * display functions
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
#include <LCDI2C_Generic.h>

#include "DateTime.h"
#include "eeprom.h"
#include "globals.h"
#include "display.h"


// backlight timestamp
// make backlight for some time since this timestamp
unsigned long backlightTS = 0;
// is backlight shining?
bool backlightOn = false;
// flag for redrawing whole info on the display
bool refreshScreen = true;

// selector for currently displayed screen (0=default "home" screen)
static uint8_t screenSelector = 0;
// (HEXADECIMAL) upper digit is the screen, lower digit is subscreen/certain value on the screen
// lower digit counts from 0 (x0 = the first/only subscreen)
// 1x = (default) date/time, switch times: 10 = sun altitude, 11 = switch delay
// 2x = gps info
// 3x = diagnostics: 30 = tests, 31 = since restart, 32 = totals (persistent statistics)
// 4x = version info
static uint8_t screenSequence[] = {0x10,
#ifdef FEATURE_SWITCH_DELAY
    0x11,
#endif
    0x20, 0x30, 0x31, 0x32, 0x40};

// local function prototype
// clears the shadow buffer for the LCD (used with FEATURE_LCD_UTF8)
static void lcdClearShadow();



// prepare an empty display line in buf (char buf[LCD_BUF_SIZE]): LCD_COLS spaces + '\0'
// the line is then built by writing at fixed positions (print functions with terminate=false),
// the gaps stay spaces. No truncation needed before lcdLine() - it shows max. LCD_COLS chars.
static void blankLine(char * buf)
{
    memset(buf, ' ', LCD_COLS);
    buf[LCD_COLS] = '\0';
}


// print "lat,lon" into a display line: 15 chars, 2x 7 chars right-aligned (4 decimals) + ',' in between,
// e.g. "50.0000,14.5800"; valid=false -> dashes "     --,     --" (no fix / no position)
static void printLatLon(char * buf, bool valid, float lat, float lon)
{
    if (valid) {
        printFloat(buf, lat, 4, false, 7, false);
        buf[7] = ',';
        printFloat(buf + 8, lon, 4, false, 7, false);
    }
    else {
        //buf[5] = buf[6] = '-'; // right-aligned in the 7 char fields
        buf[13] = buf[14] = '-';
    }
}


#ifdef FEATURE_LCD_INIT_REIMPLEMENTATION

// write one 4-bit nibble (upper 4 bits of n) to the LCD through the PCF8574 expander with an E pulse
// (expander pins: P0=RS, P1=RW, P2=E, P3=backlight, P4-P7=data; RS=0 = instruction);
// 2 bytes in one I2C transfer: E high, E low -> the LCD takes the nibble on the falling edge
static void lcdNibble(uint8_t n)
{
    n |= backlightOn ? 0x08 : 0x00; // keep the backlight as it is
    Wire.beginTransmission(LCD_I2C_ADDR);
    Wire.write(n | 0x04);
    Wire.write(n);
    Wire.endTransmission();
}

#endif


// get the display back in sync - a spike on the I2C bus can lose half of a byte (the display works in 4-bit mode,
// one byte = 2 nibbles), then every following byte is shifted by a nibble and the display shows garbage.
// The way see FEATURE_LCD_INIT_REIMPLEMENTATION (globals.h). Then everything is redrawn (shadow buffer cleared).
void lcdReinit()
{
#ifdef FEATURE_LCD_INIT_REIMPLEMENTATION
    // the HD44780 init sequence works from any state (datasheet fig. 24): 3x "8-bit mode" + "4-bit mode",
    // then the settings - the same steps as LCDI2C::begin() (lcd.init()), without its delay(1000) and clear();
    // the content (DDRAM) stays. Change it together with the library if it sets the display up differently.
    // The library gives no reason for its delay(1000) (taken over from LiquidCrystal_I2C, probably), the datasheets
    // need only 40 ms after power-up (HD44780; the power is stable long ago here) and the waits below.
    lcdNibble(0x30);
    delayMicroseconds(4500);
    lcdNibble(0x30);
    delayMicroseconds(4500);
    lcdNibble(0x30);
    delayMicroseconds(150);
    lcdNibble(0x20); // 4-bit mode
    lcd.command(0x28); // function set: 4-bit, 2 lines (= 4 lines of a 20x4), 5x8 font
    lcd.command(0x0C); // display on, no cursor, no blinking
    lcd.command(0x06); // entry mode: left to right, no display shift
#else
    lcd.init(); // ~1.1 s: delay(1000) inside, clears the display (it blinks)
#endif

    lcdClearShadow();
    refreshScreen = true;
}


// LCD line output (see FEATURE_LCD_UTF8 in globals.h)
// lcdHome() = start drawing at the first row, lcdLine(buf) = print one line and move to the next row,
// lcdFullRedraw() = draw also the lines after the first one (the screens return early if false)
#ifdef FEATURE_LCD_UTF8

// no shadow buffer here - every line is sent whole (~30-75 ms): the first line (time) every second,
// the others only on a full refresh (key press, config change, re-calc)
static bool lcdFullRedraw()
{
    return refreshScreen;
}


static void lcdClearShadow()
{
    // no shadow buffer, refreshScreen does the full redraw
}


static void lcdHome()
{
    // no wrapping: chars beyond the last (LCD_COLS-th) column are dropped (a too long line must not continue on the next row);
    // set here (cheap, just a flag) to keep all UTF-8 handling in this file
    lcd.setAutoNewLine(false);
    lcd.home();
}


static void lcdLine(const char * buf)
{
    lcd.println(buf); // UTF-8 decoding + line handling by the library (max. LCD_COLS chars, see lcdHome)

    // call often
    gpsPoll(); // a line takes ~75 ms (more than the GPS buffer lasts), but the library can't be split per char
    i2cCheck();
}

#else

// row for the next lcdLine()
static uint8_t lcdRow = 0;

// shadow buffer = what is on the display now; lcdLine() writes only the chars that differ
// (a normal second changes a few digits: display() from ~130 ms to a few ms, ~95 % less I2C traffic;
// one char = 6 separate I2C transfers in the LCD library). '\0' = unknown (never drawn) -> written for sure.
// Only lcdLine() may write to the display (lcd.init() in setup() is before the first draw, backlight doesn't
// change the content) - otherwise the shadow would not match and the changed chars would stay on the display.
static char lcdShadow[LCD_ROWS][LCD_COLS];
// an I2C timeout during this redraw -> skip the rest of it (with a stuck bus every char would take ~150 ms
// = 6 transfers x 25 ms timeout, the whole screen ~12 s); everything is redrawn next time (shadow cleared)
static bool lcdSkip = false;


// clear the shadow buffer for the LCD
static void lcdClearShadow()
{
    memset(lcdShadow, 0, sizeof(lcdShadow)); // '\0' = unknown -> every char is written again
}


// with the shadow buffer only the changed chars are sent -> redraw all lines every second
// (e.g. "doba behu", "serizeni pred" keep running); always true, the compiler drops the checks
static bool lcdFullRedraw()
{
    return true;
}


// move the cursor to the home position (row 0) and handle periodic full redraws
static void lcdHome()
{
    lcdRow = 0;
    lcdSkip = false;

    // once in ~60 redraws (~1 min) redraw complete screen - repairs broken characters
    // once in 1000 full redraws (~17 h, the exact number doesn't matter) reinitialize the display
    // Counted redraws, not RTC time (works with invalid time too).
    static uint8_t redraws = 0;
    static uint16_t fullRedraws = 0;
    if (++redraws >= 60) {
        redraws = 0;
        if (++fullRedraws >= 1000) {
            fullRedraws = 0;
            lcdReinit(); // clears the shadow buffer too (FEATURE_LCD_INIT_REIMPLEMENTATION: ~11 ms, no blink)
        }
        else
            lcdClearShadow();
    }
}


// write raw ASCII bytes, always the whole line of LCD_COLS chars (pad with spaces after the string end)
// - only the chars that differ from the shadow buffer; the cursor moves on by itself after a write,
//   so it is set only at the start of each run of changed chars
// cursor is set with the row - display rows are not consecutive in the display memory (20x4: 0x00, 0x40, 0x14, 0x54)
static void lcdLine(const char * buf)
{
    char * shadow = lcdShadow[lcdRow];
    bool cursorHere = false; // is the display cursor at position i?
    
    for (uint8_t i = 0; i < LCD_COLS && !lcdSkip; ++i) {
        char c = *buf;
        if (c != '\0')
            ++buf;
        else
            c = ' ';

        if (shadow[i] == c) {
            cursorHere = false; // skipped -> the cursor stays behind
            continue;
        }

        if (!cursorHere) {
            lcd.setCursor(i, lcdRow);
            cursorHere = true;
        }
        lcd.write(c);
        shadow[i] = c;

        // call often
        gpsPoll(); // one char = 6 I2C transfers (~1.6 ms); a full redraw (~130 ms) > 67 ms the GPS buffer lasts
        if (i2cCheck())
            lcdSkip = true; // the display is resynced, shadow cleared -> the rest next time
    }
    lcdRow = (lcdRow + 1u) % LCD_ROWS; // after the last row the first one (unsigned, power of 2 -> just & mask)
}

#endif


// kind of the value in labelValueLine()
enum class LineValue : uint8_t
{
    Number, // integer by printInt() (max. shown 32767)
    Delay,  // time span in secs by printDelay() ("59 min", "5 hod", "123 dni", ...)
    Dashes, // "--" = value unknown (the value is ignored)
    OkFail, // test result: 0 = "OK", otherwise "FAIL"
    None,   // no value - just the label (a text line, the value is ignored)
};


// one display line: label on the left, value right-aligned to the line end
// (the value field starts right after the label: a too long value first fills the gap, then it's cut)
// label in flash (F("...")): a plain "..." string is copied to RAM at the start, and RAM is short
static void labelValueLine(const __FlashStringHelper * label, unsigned long value, LineValue kind=LineValue::Number)
{
    char buf[LCD_BUF_SIZE];
    blankLine(buf);
    uint8_t col = printString(buf, label, 0, false);
    int8_t reserve = LCD_COLS - col;

    switch (kind) {
    case LineValue::Delay:
        printDelay(buf + col, value, reserve, false);
        break;
    case LineValue::Dashes:
        printString(buf + col, F("--"), reserve, false);
        break;
    case LineValue::OkFail:
        printString(buf + col, value ? F("FAIL") : F("OK"), reserve, false);
        break;
    case LineValue::None:
        break;
    default:
        printInt(buf + col, value > 32767ul ? 32767 : static_cast<int>(value), false, reserve, false);
    }
    lcdLine(buf);
}


// cycle between screens or values
void nextScreen()
{
    // advance to the next screen
    screenSelector = (screenSelector + 1) % (sizeof(screenSequence) / sizeof(uint8_t));
    refreshScreen = true;
}

// get currently displayed screen/value
uint8_t getActiveScreen()
{
    return screenSequence[screenSelector];
}


// print a message about close upcomming switch-state change
// return: true=msg was printed, false=nothing done
bool switchExpectedSoon(const DateTime& nowUtc)
{
    int8_t isComming = 0; //0=none, 1=ON, 2=OFF
    // empty switching interval (ON >= OFF) = the relay won't switch on -> no countdown. happens when time/position
    // is not valid (switch times not calculated, both at their default = RTC's "not set" year 2000 -> "in 0 sec")
    // or all day OFF (ON == OFF, see sunEvent)
    long diff = switchOnTimeUtc < switchOffTimeUtc ? timeToSwitch(nowUtc, true) : -1;
    if (diff >= 0 && diff <= 300) {
        // switch ON is comming
        isComming = 1;
    }
    else {
        diff = timeToSwitch(nowUtc, false);
        if (diff >= 0 && diff <= 300) {
            // switch OFF is comming
            isComming = 2;
        }
    }

    if (isComming) {
        char buf[LCD_BUF_SIZE];
        blankLine(buf);

        printString(buf, isComming == 1 ? F("ZAPNUTI ZA") : F("VYPNUTI ZA"), 0, false);
        //printString(buf + 3, "PNUTI ZA", 0, false);
        printInt(buf + 12, diff, false, 4, false);
        printString(buf + 17, F("sec"), 0, false);

        lcdLine(buf);

        backlightTS = millis(); //light up display
        return true; //comming soon msg printed
    }
    return false; //nothing happened
}


// draw screen on lcd display:
// 1 = home screen (default): date/time, subScreen 0 = sun altitude, 1 = switch delay; sunset-sunrise, switch times
void homeScreen(const DateTime& nowUtc, uint8_t subScreen)
{
    // začátek obrazovky
    //lcd.setCursor(0, 0);
    lcdHome();

    // ========= LINE 1 - local date/time
    DateTime nowLocal = localDateTime(nowUtc);
    char buf[LCD_BUF_SIZE];

    if (!switchExpectedSoon(nowUtc)) {
        // switch is not comming, normal msg
        blankLine(buf);

        printDate(buf, nowLocal, 3, false);
        printTime(buf + 12, nowLocal, 3, false);

        lcdLine(buf);
    }
    // když není potřeba refreshovat vše, ukonči
    if (!lcdFullRedraw())
        return;

    // ========= LINE 2 - vyska slunce / zpoždění spínače
    blankLine(buf);

    if (subScreen == 0) {
        printString(buf, F("slunce"), 0, false);
        printFixed(buf + 7, config.switchSunAltitude_x10, 1, true, 6, false); // x10 integer, no float
        printString(buf + 14, F("stupne"), 0, false);
        //printFloat(buf + 9, config.switchSunAltitude_x10 / 10.0, 1, true, 7, false);
        //printString(buf + 17, "st.", 0, false);
    }
#ifdef FEATURE_SWITCH_DELAY
    else if (subScreen == 1) {
        printString(buf, F("zpozdeni"), 0, false);
        printInt(buf + 9, config.switchTimeDelay, false, 7, false);
        printString(buf + 17, F("sec"), 0, false);
    }
#endif
    lcdLine(buf);

    // ========= LINE 3 - zapad
    blankLine(buf);

    printString(buf, F("zapad"), 0, false);
    printTime(buf + 9, sunsetTimeLocal, 2, false);
    buf[14] = '-';
    printTime(buf + 15, sunriseTimeLocal, 2, false);

    lcdLine(buf);

    // ========= LINE 4 - sviceni
    blankLine(buf);
    
    printString(buf, F("sviceni"), 0, false);
    printTime(buf + 9, switchOnTimeLocal, 2, false);
    buf[14] = '-';
    printTime(buf + 15, switchOffTimeLocal, 2, false);

    lcdLine(buf);
}


// draw screen on lcd display:
// 2 = gps screen: signal quality, current and stored position, time since the last RTC setting
void gpsScreen(const DateTime& nowUtc, uint8_t subScreen)
{
    // začátek obrazovky
    lcdHome();

    // ========= LINE 1 - GPS signal quality
    char buf[LCD_BUF_SIZE];
    if (!switchExpectedSoon(nowUtc)) {
        // switch is not comming, normal msg
        blankLine(buf);

        printString(buf, F("GPS"), 0, false);

        // fresh data only (GPS_FRESH_MS), otherwise dashes - old values would look like a working GPS
        // (hdop and satellites are committed together from GGA -> one flag for both, see gpsUpdate())
        if (gpsHdopFresh) {
            // signal quality 199/hdop - 1 [%], max 100 (hdop 2.00 = 98 %, 5.00 = 38 %), integer: hdop in hundredths
            int32_t hdop_x100 = gps.hdop.value();
            int pct = hdop_x100 > 0 ? static_cast<int>(19900l / hdop_x100 - 1) : 0;
            if (pct > 100)
                pct = 100;

            int n = printInt(buf + 4, pct, false, 0, false);
            buf[4 + n] = '%';

            printInt(buf + 9, gps.satellites.value(), false, 2, false);
        }
        else {
            //buf[4] = buf[5] = '-'; // "--%"
            //buf[6] = '%';

            buf[9] = buf[10] = '-';
        }
        printString(buf + 12, F("satelitu"), 0, false);

        lcdLine(buf);
    }

    // ========= LINE 2 - current position
    blankLine(buf);

    printString(buf, F("gps:"), 0, false);
    // fresh location = fix now, otherwise dashes
    printLatLon(buf + 5, gpsFixFresh, gps.location.lat(), gps.location.lng());
    
    lcdLine(buf);

    // když není potřeba refreshovat vše, ukonči
    if (!lcdFullRedraw())
        return;

    // ========= LINE 3 - stored position
    blankLine(buf);

    printString(buf, F("mem:"), 0, false);
    // no position stored yet (hdop_x100 = -1): dashes
    printLatLon(buf + 5, config.hdop_x100 >= 0, config.latitude, config.longitude);
    
    lcdLine(buf);

    // ========= LINE 4 - rtc sync
    // time since the last RTC setting, "--" = not set since restart
    labelValueLine(F("rtc sync pred"), (millis() - datetimeSetTS) / 1000ul,
            datetimeSetTS > 0 ? LineValue::Delay : LineValue::Dashes);
}


// draw screen on lcd display:
// 3 = screen3: diagnostics, subScreen 0 = tests, 1 = since restart, 2 = totals (persistent statistics)
// line 1 is replaced by the countdown before a switch (switchExpectedSoon), as on the other screens
void diagnosticScreen(const DateTime& nowUtc, uint8_t subScreen)
{
    // začátek obrazovky
    lcdHome();

    bool countdown = switchExpectedSoon(nowUtc);

    if (subScreen == 0) {
        if (!countdown)
            labelValueLine(F("GPS pozice/cas"), gpsTest(), LineValue::OkFail);
        // když není potřeba refreshovat vše, ukonči
        if (!lcdFullRedraw())
            return;
        labelValueLine(F("RTC hodinky"), rtcTest(), LineValue::OkFail);
        labelValueLine(F("EEPROM config"), eepromTest(), LineValue::OkFail);
        labelValueLine(F("RTC baterie"), rtcBatteryTest(), LineValue::OkFail); // after rtcTest() (rtc.refresh)
    }
    else if (subScreen == 1) {
        if (!countdown)
            labelValueLine(F("reset pred"), uptimeSecs, LineValue::Delay);
        if (!lcdFullRedraw())
            return;
        labelValueLine(F("I2C timeouty"), i2cNumTimeouts);
        // corrupted NMEA sentences: wrong checksum + passed it but RMC/GGA don't match (never both)
        labelValueLine(F("GPS vadna data"), gps.failedChecksum() + gpsNumMismatches);
        labelValueLine(F("GPS resety"), gpsNumResets); // GPS module resets (no valid sentence for 60 s)
    }
    else {
        if (!countdown)
            labelValueLine(F("beh celkem"), stats.uptimeSecs, LineValue::Delay);
        if (!lcdFullRedraw())
            return;
        labelValueLine(F("studene starty"), stats.numPowerOns); // cold starts (power-ups)
        labelValueLine(F("teple starty"), stats.numWarmResets); // warm starts (no power cut)
        labelValueLine(F("resety od zap."), numWarmResetsSincePowerOn); // warm starts since the last power-up
    }
}


// draw screen on lcd display:
// 4 = info screen: version, build date, contacts
void infoScreen(const DateTime& nowUtc, uint8_t subScreen)
{
    // začátek obrazovky
    lcdHome();

    if (!switchExpectedSoon(nowUtc)) {
        // switch is not comming, normal msg
        labelValueLine(F(APP_VERSION), 0, LineValue::None); // APP_VERSION see globals.h
    }
    // když není potřeba refreshovat vše, ukonči
    if (!lcdFullRedraw())
        return;

#if 1
    labelValueLine(F("build: " __DATE__), 0, LineValue::None);
#else
    char buf[LCD_BUF_SIZE];
    blankLine(buf);
    printString(buf, F("build"), 0, false);
    printString(buf + 9, F(__DATE__), 11, false);
    lcdLine(buf);
#endif

    labelValueLine(F("solamyl@seznam.cz"), 0, LineValue::None);
    labelValueLine(F("github.com/solamyl/"), 0, LineValue::None);
}


// show info on display
void display(const DateTime& nowUtc)
{
    // check backlight state
    // BUG: display will light up by itself once in 49days... (overflow)
    if (millis() - backlightTS < 60000ul/*60sec*/) {
        // should be ON
        if (!backlightOn) {
            lcd.backlight();
            backlightOn = true;
        }
    }
    else {
        // should be OFF
        if (backlightOn) {
            lcd.noBacklight();
            backlightOn = false;
            // switch back to default screen
            screenSelector = 0;
            refreshScreen = true;
        }
    }

    // pro jistotu obnovuj celý display jednou za minutu
    if (nowUtc.second() == 0)
        refreshScreen = true;

    // switch on selected screen
    uint8_t scr = (getActiveScreen() & 0xf0) >> 4;
    uint8_t sub = (getActiveScreen() & 0x0f);

    if (scr == 1) 
        homeScreen(nowUtc, sub);
    else if (scr == 2)
        gpsScreen(nowUtc, sub);
    else if (scr == 3)
        diagnosticScreen(nowUtc, sub);
    else
        infoScreen(nowUtc, sub);

    // clear flag
    refreshScreen = false;
}
