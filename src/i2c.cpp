/*
 * I2C bus: timeout, bus clear after a stuck transfer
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
#include <Wire.h>

#include "display.h"
#include "globals.h"


// number of I2C timeouts since restart
uint16_t i2cNumTimeouts = 0;


// I2C timeout (see globals.h)
void i2cInit()
{
    // a stuck transfer ends after I2C_TIMEOUT_US, true = the TWI hardware is reset; see i2cCheck()
    // (without it Wire waits forever - the program freezes, e.g. after a spike from the contactor)
    // set before Wire.begin() (lcd.init() calls it) - Wire.begin() keeps the setting
    Wire.setWireTimeout(I2C_TIMEOUT_US, true);
}


// release the I2C bus: a timeout in the middle of a byte can leave a slave holding SDA low (it waits for the
// rest of the byte) - the master then can't send anything. Up to 9 SCL pulses let the slave finish the byte
// and let SDA go, then STOP. The same as tools/stress_test.
static void busClear()
{
    TWCR = 0; // TWI off, the pins are plain I/O again
    pinMode(SDA, INPUT); // high = released, external pull-ups
    pinMode(SCL, INPUT);
    for (uint8_t i = 0; i < 9 && digitalRead(SDA) == LOW; i++) {
        pinMode(SCL, OUTPUT); // PORT bit is 0 -> drives low
        delayMicroseconds(5);
        pinMode(SCL, INPUT);
        delayMicroseconds(5);
    }
    pinMode(SDA, OUTPUT); // STOP: SDA low -> high while SCL is high
    delayMicroseconds(5);
    pinMode(SDA, INPUT);
    delayMicroseconds(5);
    Wire.begin(); // TWI on again (the timeout setting stays)
}


// check the I2C timeout flag (see globals.h)
bool i2cCheck()
{
    if (!Wire.getWireTimeoutFlag())
        return false;
    Wire.clearWireTimeoutFlag();

    if (i2cNumTimeouts < 0xFFFF)
        ++i2cNumTimeouts;
    Serial.print(F("\nI2C timeout #"));
    Serial.println(i2cNumTimeouts);

    busClear(); // always - harmless when the bus is free (just a STOP)
    lcdReinit(); // the display may have lost half of a byte
    return true;
}
