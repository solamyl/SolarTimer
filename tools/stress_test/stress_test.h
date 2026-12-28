// types for stress_test.ino - in a header, because the Arduino .ino preprocessor puts function prototypes
// above the code, before types defined in the sketch itself
#pragma once
#include <stdint.h>

enum Dev : uint8_t { D_RTC, D_RTCW, D_EEP, D_LCD, D_COUNT };
enum Err : uint8_t { E_OK, E_DATALONG, E_NACK_ADDR, E_NACK_DATA, E_OTHER, E_TIMEOUT, E_SHORT, E_BADDATA, E_COUNT };

struct Stats {
    uint32_t switches;
    uint32_t ok[D_COUNT];
    uint32_t err[D_COUNT];
    uint32_t errKind[E_COUNT];
    uint32_t i2cNear;      // I2C errors near a relay edge
    uint32_t busClears;    // SDA held low after an error -> bus cleared
    uint32_t gpsChars, gpsOk, gpsBadCrc, gpsBadFormat, gpsNear;
    uint32_t gpsOverflow;  // RX buffer overflows = chars dropped (an error too: SolarTimer would lose the sentence;
                           // cause is slow polling, not interference - that is why it is a separate count)
    uint16_t maxGapMs;     // longest time between two pollGps() calls (64 B buffer = ~67 ms at 9600 Bd)
};
