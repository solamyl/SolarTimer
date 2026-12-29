/*
 * misc print functions.
 *
 * SolarTimer
 * Timer switch for Arduino (fits Arduino Nano) that turns night lights
 * (like street lamps or decorative lighting) on/off depending on sunset/sunrise
 * at actual geo position. With GPS and RTC.
 *
 * Copyright (C) 2025 by Štěpán Škrob. Licensed under GNU GPL v3.0 license.
 * https://github.com/solamyl/SolarTimer
 */

#include <math.h>
#include <avr/pgmspace.h>

#include "DateTime.h"
#include "globals.h"


// common tail of all print functions: copy len chars of src into buf, right-aligned to reserve places
// returns: length of the output string stored in buf
static int printPadded(char * buf, const char * src, int len, int8_t reserve, bool terminate)
{
    int j = 0;
    while (j < reserve - len)
        buf[j++] = ' ';
    while (len-- > 0)
        buf[j++] = *(src++);

    if (terminate)
        buf[j] = '\0';
    return j;
}


// print fixed-point number (value / 10^decimals) into char buf[], e.g. (-25, 1) -> "-2.5", (5, 2) -> "0.05"
// common digit loop for printInt() and printFloat(), can be called directly for "x10" style integers
// returns: length of the output string stored in buf
int printFixed(char * buf, long value, int8_t decimals/*=0*/, bool forceSign/*=false*/, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    char tmp[14];
    char * p = tmp + sizeof(tmp); // digits are produced from the end
    unsigned long v = value < 0 ? -static_cast<unsigned long>(value) : value;
    do {
        *(--p) = '0' + (v % 10);
        v /= 10;
        if (--decimals == 0)
            *(--p) = '.';
    }
    while (v || decimals >= 0); // all integer digits, at least "0" before the decimal point

    if (value < 0)
        *(--p) = '-';
    else if (forceSign)
        *(--p) = '+';

    return printPadded(buf, p, tmp + sizeof(tmp) - p, reserve, terminate);
}


// print integer number into char buf[]
// buf - must be long enough to store the number
// value - a number to print
// reserve - how many places to reserve for right-aligning the number
// returns: length of the output string stored in buf
int printInt(char * buf, int value, bool forceSign/*=false*/, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    return printFixed(buf, value, 0, forceSign, reserve, terminate);
}


// print float number into char buf[]
// buf - must be long enough to store the number
// value - a number to print (|value| * 10^precision must fit into long)
// precision - how many decimal places
// reserve - how many places to reserve for right-aligning the number
// returns: length of the output string stored in buf
int printFloat(char * buf, float value, int8_t precision/*=1*/, bool forceSign/*=false*/, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    // check for exceptional values
    // NaN is more imprortant than +/-Inf here - SolarCalculator may return NaN under certain conditions
    // i.e. "no sunrise today" in polar regions, but it is already handled in code before calling this function
    /*if (isnan(value))
        return printString(buf, F("NaN"), reserve, terminate);*/
    /*if (isinf(value))
        return printString(buf, value < 0 ? F("-Inf") : F("+Inf"), reserve, terminate);*/

    bool neg = value < 0;
    if (neg)
        value = -value;

    // split off the integer part first and scale only the fraction - scaling the whole value
    // (e.g. 96.888046 * 10000) would lose the last digit in the float precision
    long intPart = static_cast<long>(value);
    float frac = value - intPart; // exact
    long scale = 1;
    for (int8_t p = precision; p > 0; --p) {
        frac *= 10.0f;
        scale *= 10;
    }
    long v = intPart * scale + static_cast<long>(frac + 0.5f); // round half up, carry goes into intPart

    return printFixed(buf, neg ? -v : v, precision, forceSign, reserve, terminate);
}


// copy string into char buf
// returns: length of the output string stored in buf
int printString(char * buf, const char * value, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    int len = 0;
    while (value[len] != '\0')
        ++len;
    return printPadded(buf, value, len, reserve, terminate);
}


// copy string from flash (F("...")) into char buf - the same as printString() above
// (copied from flash into tmp first, then the common printPadded(); tmp on the stack only during the call,
// like printFixed(); a longer string is cut to LCD_BUF_SIZE - 1 chars)
// returns: length of the output string stored in buf
int printString(char * buf, const __FlashStringHelper * value, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    PGM_P p = reinterpret_cast<PGM_P>(value);
    char tmp[LCD_BUF_SIZE];
    int len = 0;
    while (len < LCD_BUF_SIZE - 1 && (tmp[len] = pgm_read_byte(p + len)) != '\0')
        ++len;
    return printPadded(buf, tmp, len, reserve, terminate);
}


#if 0
// print delay (millis) in form from msec to days
// returns: length of the output string stored in buf
int printDelay(char * buf, unsigned long value, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    uint16_t d = value / 86400000ul;
    uint8_t h = (value / 3600000ul) % 24;
    uint8_t m = (value / 60000ul) % 60;
    uint8_t s = (value / 1000) % 60;
    uint16_t ms = value % 1000;

    char tmp[12];
    int i = 0;
    if (d > 0) {
        i = printInt(tmp, d, false, 0, false);
        i += printString(tmp + i, F("dni"), 4, false);
    }
    else if (h > 0) {
        i = printInt(tmp, h, false, 0, false);
        i += printString(tmp + i, F("hod"), 4, false);
    }
    else if (m > 0) {
        i = printInt(tmp, m, false, 0, false);
        i += printString(tmp + i, F("min"), 4, false);
    }
    else if (s > 0) {
        i = printInt(tmp, s, false, 0, false);
        i += printString(tmp + i, F("sec"), 4, false);
    }
    else {
        i = printInt(tmp, ms, false, 0, false);
        i += printString(tmp + i, F("msec"), 4, false);
    }

    int r = reserve - i;
    if (r < 0)
        r = 0;

    // copy result into output
    int j = 0;
    while (j < r)
        buf[j++] = ' ';
    while (i > 0) {
        buf[j] = tmp[j - r];
        ++j;
        --i;
    }

    if (terminate)
        buf[j] = '\0';
    return j;
}

#else

// print delay (secs) in form from secs to days, e.g. "12 dni", "3 hod", "59 min", "0 sec",
// from 1000 days years with 2 decimals: "2.73 let" (year = 365.25 days)
// returns: length of the output string stored in buf
int printDelay(char * buf, unsigned long value, int8_t reserve/*=0*/, bool terminate/*=true*/)
{
    static const unsigned long unitSecs[] PROGMEM = {86400ul, 3600ul, 60ul, 1ul};
    static const char unitNames[] PROGMEM = "dnihodminseclet"; // 3 chars per unit

    // biggest unit not greater than the value (seconds for 0)
    uint8_t u = 0;
    unsigned long unit;
    while ((unit = pgm_read_dword(&unitSecs[u])) > value && u < 3)
        ++u;

    char tmp[12];
    int i;
    if (value >= 1000ul * 86400ul) { // from 1000 days years with 2 decimals ("2.73 let")
        i = printFixed(tmp, value / 315576ul/*1/100 of 365.25 days*/, 2, false, 0, false);
        u = 4;
    }
    else
        i = printFixed(tmp, value / unit, 0, false, 0, false);
    tmp[i++] = ' ';
    for (uint8_t k = 0; k < 3; ++k)
        tmp[i++] = pgm_read_byte(&unitNames[u * 3 + k]);

    return printPadded(buf, tmp, i, reserve, terminate);
}
#endif


// print 2 digits with leading zero (00-99)
// returns: pointer after the digits
static char * put2(char * p, uint8_t x)
{
    p[0] = '0' + x / 10;
    p[1] = '0' + x % 10;
    return p + 2;
}


// print date in the form dd.mm.yyyy
// precision - 1=dd., 2=dd.mm., 3=dd.mm.yyyy
// returns: number of bytes produced (always 10)
int printDate(char * buf, const DateTime& date, int8_t precision/*=3*/, bool terminate/*=true*/)
{
    char * p = put2(buf, date.day());
    if (precision >= 2) {
        *(p++) = '.';
        p = put2(p, date.month());
        if (precision >= 3) {
            uint16_t y = date.year();
            *(p++) = '.';
            p = put2(p, y / 100);
            p = put2(p, y % 100);
        }
    }

    if (terminate)
        *p = '\0';
    return p - buf;
}


// print time in the form of hh:mm:ss
// precision - 1=hh, 2=hh:mm, 3=hh:mm:ss
// returns: length of the output string stored in buf
int printTime(char * buf, const DateTime& time, int8_t precision/*=3*/, bool terminate/*=true*/)
{
    char * p = put2(buf, time.hour());
    if (precision >= 2) {
        *(p++) = ':';
        p = put2(p, time.minute());
        if (precision >= 3) {
            *(p++) = ':';
            p = put2(p, time.second());
        }
    }

    if (terminate)
        *p = '\0';
    return p - buf;
}


// print date and time in form of dd.mm.yyyy hh:mm:ss
int printDateTime(char * buf, const DateTime& dateTime, int8_t precision/*=3*/, bool terminate/*=true*/)
{
    int j = printDate(buf, dateTime, 3, false);
    buf[j++] = ' ';
    j += printTime(buf + j, dateTime, precision, false);

    if (terminate)
        buf[j] = '\0';
    return j;
}

