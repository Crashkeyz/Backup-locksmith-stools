#include "rf.h"
#include "board_pins.h"
#include "storage.h"
#include "ui.h"
#include <RadioLib.h>
#include <SD.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

const RfBand RF_BANDS[RF_BAND_COUNT] = {
    {"315.00 MHz", "Car / garage remotes (US)", 315.00f},
    {"390.00 MHz", "Garage doors (US)", 390.00f},
    {"433.92 MHz", "Gates, doors, fobs (EU/AU)", 433.92f},
    {"868.30 MHz", "Gates and fobs (EU)", 868.30f},
    {"310.00 MHz", "Garage doors and gates (US)", 310.00f},
    {"303.875 MHz", "Garage doors and gates (US)", 303.875f},
    {"418.00 MHz", "Older gates and alarms (UK)", 418.00f},
    {"434.42 MHz", "Somfy gates and blinds (EU)", 434.42f},
    {"868.95 MHz", "Gates and fobs (EU)", 868.95f},
    {"915.00 MHz", "ISM band (US/AU)", 915.00f},
};

namespace {

constexpr int kDefaultBand = 2;         // 433.92 MHz
constexpr float kRxBitRate = 9.6f;      // kbps: fast enough slicer for OOK remotes
constexpr float kRxBandwidth = 270.0f;  // kHz
constexpr float kTxBitRate = 100.0f;    // kbps: modulator samples GDO0 at 800 kHz
constexpr float kCarrierMarginDb = 12.0f;
constexpr float kMinThresholdDbm = -85.0f;
constexpr float kMaxThresholdDbm = -55.0f;
constexpr uint32_t kPollIntervalUs = 250;
constexpr uint32_t kArmTimeoutUs = 15000000UL;  // 15 s
constexpr uint32_t kEndGapUs = 12000;           // 12 ms without carrier ends a burst
constexpr uint32_t kMaxCaptureUs = 2500000UL;   // 2.5 s hard limit
constexpr uint32_t kTrimTailUs = 800;

CC1101* radio = nullptr;

volatile uint32_t gEdgeTimes[RF_MAX_EDGES];
volatile uint16_t gEdgeCount = 0;
volatile uint32_t gFirstEdgeUs = 0;
volatile uint8_t gFirstIdleLevel = 0;

void IRAM_ATTR captureISR() {
  const uint32_t now = micros();
  if (gEdgeCount == 0) {
    gFirstEdgeUs = now;
    // The level before the first edge is the opposite of the level after it.
    gFirstIdleLevel = (digitalRead(BOARD_CC1101_GDO0) == HIGH) ? 0 : 1;
  }
  const uint16_t idx = gEdgeCount;
  if (idx < RF_MAX_EDGES) {
    gEdgeTimes[idx] = now - gFirstEdgeUs;
    gEdgeCount = idx + 1;
  }
}

void sortFloat(float* values, int n) {
  for (int i = 1; i < n; ++i) {
    const float v = values[i];
    int j = i - 1;
    while (j >= 0 && values[j] > v) {
      values[j + 1] = values[j];
      --j;
    }
    values[j + 1] = v;
  }
}

}  // namespace

namespace {

// Antenna switch position for a frequency:
// 0 = 300-348 MHz (SW1=1, SW0=0), 1 = 387-464 MHz (SW1=1, SW0=1),
// 2 = 779-928 MHz (SW1=0, SW0=1).
uint8_t antennaForFreq(float mhz) {
  if (mhz < 350.0f) return 0;
  if (mhz < 500.0f) return 1;
  return 2;
}

int nearestBandIndex(float mhz) {
  int best = 0;
  float bestD = 1e9f;
  for (int i = 0; i < RF_BAND_COUNT; ++i) {
    const float d = fabsf(RF_BANDS[i].mhz - mhz);
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

void applyAntennaPins(uint8_t antenna) {
  switch (antenna) {
    case 0:
      digitalWrite(BOARD_CC1101_SW1, HIGH);
      digitalWrite(BOARD_CC1101_SW0, LOW);
      break;
    case 1:
      digitalWrite(BOARD_CC1101_SW1, HIGH);
      digitalWrite(BOARD_CC1101_SW0, HIGH);
      break;
    default:
      digitalWrite(BOARD_CC1101_SW1, LOW);
      digitalWrite(BOARD_CC1101_SW0, HIGH);
      break;
  }
  delay(2);
}

}  // namespace

float RfTool::frequencyMhz() const {
  return RF_BANDS[_band].mhz;
}

bool RfTool::begin() {
  _available = false;
  _monitoring = false;

  pinMode(BOARD_CC1101_CS, OUTPUT);
  digitalWrite(BOARD_CC1101_CS, HIGH);
  pinMode(BOARD_CC1101_SW0, OUTPUT);
  pinMode(BOARD_CC1101_SW1, OUTPUT);
  pinMode(BOARD_CC1101_GDO0, INPUT);

  if (radio == nullptr) {
    radio = new CC1101(new Module(BOARD_CC1101_CS, BOARD_CC1101_GDO0, RADIOLIB_NC,
                                  BOARD_CC1101_GDO2, tft.getSPIinstance()));
  }

  _band = kDefaultBand;
  applyAntennaPins(antennaForFreq(RF_BANDS[_band].mhz));
  if (radio->begin(RF_BANDS[_band].mhz) != RADIOLIB_ERR_NONE) {
    return false;
  }
  radio->setOOK(true);
  radio->setOutputPower(10);  // max PA output: best replay range with the external antenna
  radio->setFrequencyDeviation(20.0f);
  radio->setBitRate(kRxBitRate);
  radio->setRxBandwidth(kRxBandwidth);
  radio->standby();
  _chipVersion = (int8_t)radio->getChipVersion();
  _available = true;
  return true;
}

void RfTool::setBand(int index) {
  if (index < 0) index = 0;
  if (index >= RF_BAND_COUNT) index = RF_BAND_COUNT - 1;
  cancelCapture();
  _monitoring = false;
  if (radio != nullptr && _available) {
    radio->standby();
  }
  pinMode(BOARD_CC1101_GDO0, INPUT);
  _band = index;
  applyAntennaPins(antennaForFreq(RF_BANDS[index].mhz));
  if (radio != nullptr && _available) {
    radio->setFrequency(RF_BANDS[index].mhz);
  }
}

bool RfTool::startMonitor() {
  return tuneMonitor(RF_BANDS[_band].mhz);
}

bool RfTool::tuneMonitor(float mhz) {
  if (!_available || radio == nullptr) {
    return false;
  }
  cancelCapture();
  _monitoring = false;
  radio->standby();
  pinMode(BOARD_CC1101_GDO0, INPUT);
  applyAntennaPins(antennaForFreq(mhz));
  radio->setFrequency(mhz);
  radio->setOOK(true);
  radio->setBitRate(kRxBitRate);
  radio->setRxBandwidth(kRxBandwidth);
  if (radio->receiveDirectAsync() != RADIOLIB_ERR_NONE) {
    return false;
  }
  _monitoring = true;
  delay(2);
  return true;
}

float RfTool::readRssi() {
  if (!_available || radio == nullptr) {
    return -120.0f;
  }
  return radio->getRSSI();
}

void RfTool::stop() {
  cancelCapture();
  _monitoring = false;
  if (radio != nullptr && _available) {
    radio->standby();
  }
  pinMode(BOARD_CC1101_GDO0, INPUT);
}

void RfTool::armCapture() {
  if (!_available) {
    return;
  }
  cancelCapture();

  // Noise floor: median of nine quick RSSI samples.
  float samples[9];
  for (int i = 0; i < 9; ++i) {
    samples[i] = readRssi();
    delayMicroseconds(400);
  }
  sortFloat(samples, 9);
  float threshold = samples[4] + kCarrierMarginDb;
  if (threshold < kMinThresholdDbm) threshold = kMinThresholdDbm;
  if (threshold > kMaxThresholdDbm) threshold = kMaxThresholdDbm;
  _thresholdDbm = threshold;

  gEdgeCount = 0;
  _capState = 1;
  _armedAtUs = micros();
  _lastPollUs = 0;
}

void RfTool::cancelCapture() {
  if (_capState == 2) {
    detachInterrupt(digitalPinToInterrupt(BOARD_CC1101_GDO0));
  }
  _capState = 0;
}

int8_t RfTool::capturePoll(RfCapture& out) {
  if (_capState == 0 || !_available) {
    return 0;
  }
  const uint32_t now = micros();
  if ((uint32_t)(now - _lastPollUs) < kPollIntervalUs) {
    return 0;
  }
  _lastPollUs = now;
  const bool carrier = readRssi() > _thresholdDbm;

  if (_capState == 1) {
    if (carrier) {
      gEdgeCount = 0;
      _capStartUs = now;
      _lastStrongUs = now;
      pinMode(BOARD_CC1101_GDO0, INPUT);
      attachInterrupt(digitalPinToInterrupt(BOARD_CC1101_GDO0), captureISR, CHANGE);
      _capState = 2;
    } else if ((uint32_t)(now - _armedAtUs) > kArmTimeoutUs) {
      _capState = 0;
      return -1;
    }
    return 0;
  }

  // Recording: finish on carrier loss, full buffer or the hard time limit.
  if (carrier) {
    _lastStrongUs = now;
  }
  const bool gap = (uint32_t)(now - _lastStrongUs) > kEndGapUs;
  const bool full = gEdgeCount >= RF_MAX_EDGES;
  const bool tooLong = (uint32_t)(now - _capStartUs) > kMaxCaptureUs;
  if (!(gap || full || tooLong)) {
    return 0;
  }

  detachInterrupt(digitalPinToInterrupt(BOARD_CC1101_GDO0));
  _capState = 0;

  // Drop edges that arrived after the carrier faded (receiver noise).
  const uint32_t limitUs =
      (_lastStrongUs >= _capStartUs) ? (_lastStrongUs - _capStartUs + kTrimTailUs) : 0;
  uint16_t n = 0;
  while (n < gEdgeCount && gEdgeTimes[n] <= limitUs) {
    ++n;
  }
  if (n < 2) {
    return -1;
  }

  out.freqMhz = RF_BANDS[_band].mhz;
  out.idleLevel = gFirstIdleLevel ? 1 : 0;
  out.count = n;
  for (uint16_t i = 0; i < n; ++i) {
    out.timesUs[i] = gEdgeTimes[i];
  }
  return 1;
}

bool RfTool::replay(const RfCapture& cap, uint8_t repeats) {
  if (!_available || radio == nullptr || cap.count < 2 || repeats == 0) {
    return false;
  }
  cancelCapture();
  _monitoring = false;
  radio->standby();
  pinMode(BOARD_CC1101_GDO0, INPUT);

  // Select the antenna switch position from the captured frequency.
  _band = nearestBandIndex(cap.freqMhz);
  applyAntennaPins(antennaForFreq(cap.freqMhz));

  radio->standby();
  radio->setFrequency(cap.freqMhz);
  radio->setOOK(true);
  if (radio->setBitRate(kTxBitRate) != RADIOLIB_ERR_NONE) {
    radio->setBitRate(38.4f);
  }

  pinMode(BOARD_CC1101_GDO0, OUTPUT);
  digitalWrite(BOARD_CC1101_GDO0, cap.idleLevel);
  const int16_t st = radio->transmitDirectAsync();
  if (st != RADIOLIB_ERR_NONE) {
    radio->standby();
    pinMode(BOARD_CC1101_GDO0, INPUT);
    applyAntennaPins(antennaForFreq(RF_BANDS[_band].mhz));
    return false;
  }

  // Let the PLL and PA settle at the idle level, then send the edge list `repeats` times.
  digitalWrite(BOARD_CC1101_GDO0, cap.idleLevel);
  delayMicroseconds(2500);
  const uint32_t totalStart = micros();
  for (uint8_t r = 0; r < repeats; ++r) {
    if (r > 0 && (uint32_t)(micros() - totalStart) > 2500000UL) {
      break;  // keep the total transmit time short
    }
    uint8_t level = cap.idleLevel;
    const uint32_t t0 = micros();
    for (uint16_t i = 0; i < cap.count; ++i) {
      const uint32_t target = cap.timesUs[i];
      while ((int32_t)(micros() - t0) < (int32_t)target) {
      }
      level ^= 1;
      digitalWrite(BOARD_CC1101_GDO0, level);
    }
    // A burst normally ends at the idle level. If the capture was cut mid-pulse, finish it.
    if (level != cap.idleLevel) {
      delayMicroseconds(600);
      digitalWrite(BOARD_CC1101_GDO0, cap.idleLevel);
    }
    delayMicroseconds(20000);  // gap between repeated sends
  }
  delayMicroseconds(1200);

  radio->standby();
  pinMode(BOARD_CC1101_GDO0, INPUT);
  applyAntennaPins(antennaForFreq(RF_BANDS[_band].mhz));
  radio->setFrequency(RF_BANDS[_band].mhz);
  radio->setBitRate(kRxBitRate);
  return true;
}

bool rfSaveCapture(const RfCapture& cap, char* savedName, size_t savedNameSize) {
  if (!storageReady() || cap.count < 2 || storageFull()) {
    return false;
  }
  char path[64];
  int index = 1;
  for (; index < 1000; ++index) {
    snprintf(path, sizeof(path), "/keybench/captures/sig_%03d.sig", index);
    if (!SD.exists(path)) {
      break;
    }
  }
  if (index >= 1000) {
    return false;
  }
  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    return false;
  }

  String line;
  line.reserve(64 + cap.count * 7);
  line += "#keybench signal v1\n";
  char hdr[64];
  snprintf(hdr, sizeof(hdr), "freq=%.2f\nidle=%u\ncount=%u\nt=", cap.freqMhz,
           (unsigned)cap.idleLevel, (unsigned)cap.count);
  line += hdr;
  for (uint16_t i = 0; i < cap.count; ++i) {
    line += String(cap.timesUs[i]);
    if (i + 1 < cap.count) {
      line += ',';
    }
  }
  line += '\n';

  const size_t written = f.write((const uint8_t*)line.c_str(), line.length());
  f.close();
  if (written != line.length()) {
    SD.remove(path);
    return false;
  }
  if (savedName != nullptr && savedNameSize > 0) {
    snprintf(savedName, savedNameSize, "sig_%03d.sig", index);
  }
  return true;
}

bool rfLoadCapture(const char* path, RfCapture& cap) {
  File f = SD.open(path, FILE_READ);
  if (!f) {
    return false;
  }
  cap.freqMhz = 0.0f;
  cap.count = 0;
  cap.idleLevel = 0;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.startsWith("freq=")) {
      cap.freqMhz = line.substring(5).toFloat();
    } else if (line.startsWith("idle=")) {
      cap.idleLevel = (uint8_t)line.substring(5).toInt();
    } else if (line.startsWith("t=")) {
      const char* p = line.c_str() + 2;
      while (*p != '\0' && cap.count < RF_MAX_EDGES) {
        char* end = nullptr;
        const unsigned long value = strtoul(p, &end, 10);
        if (end == p) break;
        cap.timesUs[cap.count++] = (uint32_t)value;
        p = (*end == ',') ? end + 1 : end;
      }
    }
  }
  f.close();
  return cap.count >= 2 && cap.freqMhz > 100.0f;
}
