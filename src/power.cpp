#include "power.h"
#include <Wire.h>

namespace {

constexpr uint8_t kBq25896Addr = 0x6B;
constexpr uint8_t kRegAdcControl = 0x02;
constexpr uint8_t kRegBatfetControl = 0x09;
constexpr uint8_t kRegStatus = 0x0B;
constexpr uint8_t kRegVbatAdc = 0x0E;
constexpr uint8_t kBATFET_DIS = 0x20;  // bit 5: force BATFET off

bool readReg(uint8_t reg, uint8_t& value) {
  Wire.beginTransmission(kBq25896Addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }
  if (Wire.requestFrom((uint8_t)kBq25896Addr, (size_t)1) != 1) {
    return false;
  }
  value = (uint8_t)Wire.read();
  return true;
}

bool writeReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kBq25896Addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

}  // namespace

bool powerInit() {
  uint8_t reg = 0;
  if (!readReg(kRegAdcControl, reg)) {
    return false;
  }
  // CONV_START (bit 7) + CONV_RATE (bit 6): continuous ADC conversion, about once per second.
  return writeReg(kRegAdcControl, reg | 0x80 | 0x40);
}

int8_t powerUsbPresent() {
  uint8_t status = 0;
  if (!readReg(kRegStatus, status)) {
    return -1;
  }
  const uint8_t bus = (status >> 5) & 0x07;
  // VBUS_STAT: 0 = no input, 7 = OTG boost. All other values are USB or adapter input.
  return (bus != 0 && bus != 7) ? 1 : 0;
}

int powerBatteryMv() {
  uint8_t reg = 0;
  if (!readReg(kRegVbatAdc, reg)) {
    return -1;
  }
  const uint8_t raw = reg & 0x7F;
  if (raw == 0) {
    return 0;  // ADC value not ready yet
  }
  // VBAT_ADC: 2304 mV base, 20 mV per step.
  return (int)raw * 20 + 2304;
}

bool powerShutdown() {
  uint8_t reg = 0;
  if (!readReg(kRegBatfetControl, reg)) {
    return false;
  }
  return writeReg(kRegBatfetControl, reg | kBATFET_DIS);
}
