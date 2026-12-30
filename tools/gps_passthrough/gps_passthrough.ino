/*
 * GPS passthrough + config - test tool for SolarTimer
 *
 * Copies everything the GPS module sends to the USB serial port, so the raw
 * NMEA sentences ($GPRMC, $GPGGA, $GPGSV, ...) can be watched in the Serial
 * Monitor. Same wiring as SolarTimer: GPS TX -> D4, GPS RX <- D3, 9600 Bd.
 *
 * Sentences sent by the NEO-6M with factory settings (once per second):
 *   sentence      content                                      size    used by SolarTimer
 *   $GPRMC        time, date, position, fix validity           ~70 B   YES (TinyGPS++)
 *   $GPVTG        speed and course over ground                 ~35 B   no
 *   $GPGGA        time, position, fix quality, satellites,     ~75 B   YES (TinyGPS++)
 *                 HDOP, altitude
 *   $GPGSA        satellites used, DOP values                  ~65 B   no
 *   $GPGSV x3-4   satellites in view (elevation, azimuth,      ~70 B   no
 *                 signal strength), one per 4 satellites       each
 *   $GPGLL        position and time                            ~50 B   no
 *   $GPTXT        firmware/version info, only after power-up           no
 * Total ~500-600 B/s, but only RMC + GGA (~145 B/s) are needed.
 *
 * At start it turns off the NMEA sentences TinyGPS++ doesn't use (GSV, GSA,
 * VTG, GLL), so only RMC + GGA remain (u-blox NEO-6M, $PUBX,40 command).
 * The setting is temporary - only the module's current config in RAM is changed,
 * nothing is saved. After a power cycle the module starts with all sentences on
 * again (the backup battery keeps time/ephemeris, not this setting). A permanent
 * save would need the binary UBX-CFG-CFG command, which this tool doesn't send.
 *
 * Keys in the Serial Monitor (send with Enter):
 *   s = sentences: toggle minimal (RMC + GGA only) / all (default)
 *   c = cold start + HW reset (UBX-CFG-RST, the same command SolarTimer sends when no
 *       valid sentence comes for 60 s; clears ephemeris etc., a fix takes >= 30 s)
 *   r = hot start + HW reset (keeps ephemeris, fast fix) - to compare
 *   h = help (list of keys)
 * After a reset the module sends all sentences again (starts with $GPTXT); the fix is
 * back when RMC shows 'A' instead of 'V'.
 * Every 10 s a line "# ... B/s" shows the data rate on the GPS line
 * (default ~500-600 B/s, minimal ~150 B/s; 9600 Bd = max ~960 B/s).
 *
 * Serial Monitor: 115200 Bd (faster than the GPS, so nothing gets lost).
 * Upload it, look at the output, then upload SolarTimer again.
 */

#include <Arduino.h>
#include <SoftwareSerial.h>

// 1 = send the minimal config at start, 0 = leave the module as it is
#define GPS_MINIMAL_AT_START 1

SoftwareSerial ss(4/*RXpin*/, 3/*TXpin*/);

// sentences TinyGPS++ doesn't use
const char * const unusedSentences[] = {"GSV", "GSA", "VTG", "GLL"};
//const char * const unusedSentences[] = {};

bool allSentences = !GPS_MINIMAL_AT_START; // current module output (the module's default = all)
unsigned long bytesCount = 0;
unsigned long statsTS = 0;


// send an NMEA command "$<body>*<checksum>\r\n" to the GPS
// checksum = XOR of all characters between '$' and '*'
void sendNmea(const char *body)
{
    uint8_t cs = 0;
    for (const char *p = body; *p; ++p)
        cs ^= static_cast<uint8_t>(*p);

    char tail[6];
    snprintf(tail, sizeof(tail), "*%02X\r\n", cs);

    ss.print('$');
    ss.print(body);
    ss.print(tail);

    Serial.print(F("# sent: $"));
    Serial.print(body);
    Serial.print(tail);
}


// turn the unused sentences off (rate 0) or on again (rate 1)
// $PUBX,40,<msg>,<rddc>,<rus1>,<rus2>,<rusb>,<rspi>,<reserved>
// rates per port: I2C(DDC), UART1, UART2, USB, SPI - the module talks on UART1
void setUnusedSentences(bool on)
{
    allSentences = on;
    char body[40];
    for (const char *msg : unusedSentences) {
        snprintf(body, sizeof(body), "PUBX,40,%s,%d,%d,0,%d,0,0",
                 msg, on, on, on);
        sendNmea(body);
        delay(50);
    }
}


// UBX-CFG-RST: resetMode 0x00 = HW reset (module watchdog), navBbrMask 0xFFFF cold / 0x0000 hot start
// (NEO-6M_protocol.pdf ch. 31.19; the last 2 bytes = UBX checksum, precomputed)
const uint8_t coldReset[] = {0xB5, 0x62, 0x06, 0x04, 0x04, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x0C, 0x5D};
const uint8_t hotReset[]  = {0xB5, 0x62, 0x06, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x64};

void sendReset(const uint8_t *cmd, const __FlashStringHelper *name)
{
    ss.write(cmd, 12);
    allSentences = true; // a reset brings back the default config
    Serial.println();
    Serial.print(F("# sent: "));
    Serial.print(name);
    Serial.println(F(" start + HW reset"));
    Serial.println();
}


void printHelp()
{
    Serial.println();
    Serial.println(F("=== GPS passthrough ==="));
    Serial.println(F("keys:"));
    Serial.println(F("'s' = sentences: minimal (RMC+GGA) / all"));
    Serial.println(F("'c' = cold start + HW reset"));
    Serial.println(F("'r' = hot start + HW reset"));
    Serial.println(F("'h' = help (this list)"));
    Serial.println();
}


void setup()
{
    Serial.begin(115200);
    ss.begin(9600);
    printHelp();

#if GPS_MINIMAL_AT_START
    delay(1000); // let the GPS module boot after power-up
    setUnusedSentences(false);
#endif
    statsTS = millis();
}


void loop()
{
    // just copy one serial port to another: GPS -> USB serial
    while (ss.available()) {
        Serial.write(ss.read());
        ++bytesCount;
    }

    // keys from the Serial Monitor
    if (Serial.available()) {
        char c = Serial.read();
        if (c == 's')
            setUnusedSentences(!allSentences);
        else if (c == 'c')
            sendReset(coldReset, F("cold"));
        else if (c == 'r')
            sendReset(hotReset, F("hot"));
        else if (c == 'h')
            printHelp();
    }

    // data rate every 10 s
    unsigned long now = millis();
    if (now - statsTS >= 10000) {
        Serial.println();
        Serial.print(F("# "));
        Serial.print(bytesCount / 10);
        Serial.println(F(" B/s"));
        Serial.println();
        bytesCount = 0;
        statsTS = now;
    }
}
