#pragma once
#include <Arduino.h>

struct RfBand {
  const char* label;  // e.g. "433.92 MHz"
  const char* use;    // locksmith work hint, e.g. "Gates, doors, fobs (EU/AU)"
  float mhz;
};

constexpr int RF_BAND_COUNT = 10;
extern const RfBand RF_BANDS[RF_BAND_COUNT];

constexpr int RF_MAX_EDGES = 1024;

// One OOK burst. timesUs[] are edge timestamps in microseconds from the first edge.
// idleLevel is the GDO0 level before the first edge (carrier off).
struct RfCapture {
  float freqMhz;
  uint16_t count;
  uint8_t idleLevel;
  uint32_t timesUs[RF_MAX_EDGES];
};

class RfTool {
 public:
  bool begin();
  bool available() const { return _available; }
  int8_t chipVersion() const { return _chipVersion; }

  void setBand(int index);
  int band() const { return _band; }
  float frequencyMhz() const;

  // Starts asynchronous serial RX on the current preset band.
  bool startMonitor();
  // Starts asynchronous serial RX on any frequency (keeps the preset index unchanged).
  bool tuneMonitor(float mhz);
  float readRssi();
  void stop();

  // Raw OOK burst capture in asynchronous serial RX mode (data on GDO0).
  void armCapture();
  // Returns 0 while waiting, 1 when `out` is filled, -1 when nothing usable was found.
  int8_t capturePoll(RfCapture& out);
  void cancelCapture();

  // Replays one capture in asynchronous serial TX mode (data driven on GDO0).
  // `repeats` sends the edge list several times with a short gap in between.
  bool replay(const RfCapture& cap, uint8_t repeats = 1);

 private:
  bool _available = false;
  bool _monitoring = false;
  int8_t _chipVersion = -1;
  int _band = 2;

  uint8_t _capState = 0;  // 0 idle, 1 armed, 2 recording
  uint32_t _armedAtUs = 0;
  uint32_t _capStartUs = 0;
  uint32_t _lastStrongUs = 0;
  uint32_t _lastPollUs = 0;
  float _thresholdDbm = -75.0f;
};

// File helpers: /keybench/captures/sig_NNN.sig
bool rfSaveCapture(const RfCapture& cap, char* savedName, size_t savedNameSize);
bool rfLoadCapture(const char* path, RfCapture& cap);
