#pragma once
#include <Arduino.h>

// BQ25896 charger on I2C address 0x6B.
// Starts continuous ADC measurement (battery voltage). Call once after Wire.begin().
bool powerInit();

// Returns 1 when USB/VBUS power is present, 0 when running on battery,
// -1 when the charger chip does not answer.
int8_t powerUsbPresent();

// Battery voltage in mV from the charger ADC, 0 when the reading is not ready,
// -1 when the charger chip does not answer.
int powerBatteryMv();

// Cuts the battery power path (BQ25896 BATFET_DIS, register 0x09 bit 5).
// Power is only removed when USB is not connected.
// Returns true when the charger accepted the command.
bool powerShutdown();
