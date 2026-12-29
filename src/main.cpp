#include <Arduino.h>
#include <SD.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board_pins.h"
#include "input.h"
#include "nfc.h"
#include "power.h"
#include "rf.h"
#include "storage.h"
#include "ui.h"

namespace {

NfcReader nfc;
RfTool rf;

enum Screen : uint8_t {
  SCR_HOME,
  SCR_NFC,
  SCR_RF_BAND,
  SCR_RF_LIVE,
  SCR_RF_RESULT,
  SCR_RF_SAVED,
  SCR_FIND,
  SCR_SELFTEST,
  SCR_POWER,
  SCR_GUIDE,
  SCR_ABOUT,
};
Screen screen = SCR_HOME;

void enterNfc();
void enterBandPicker();
void enterRfLive();
void enterSaved();
void enterFind();
void enterSelfTest();
void enterPower();
void enterGuide();
void enterAbout();

int wrapMove(int value, int count, int delta) {
  if (count <= 0) return 0;
  value += delta;
  value %= count;
  if (value < 0) value += count;
  return value;
}

void uidToHex(const uint8_t* uid, uint8_t len, char* out, size_t outSize) {
  size_t pos = 0;
  out[0] = '\0';
  for (uint8_t i = 0; i < len && pos + 4 < outSize; ++i) {
    pos += (size_t)snprintf(out + pos, outSize - pos, i ? " %02X" : "%02X", uid[i]);
  }
}

// ===================== Home =====================

const char* const kHomeItems[] = {"Sub-GHz Remote", "Find Frequency", "Saved Signals",
                                  "NFC Card Check", "Work Guide", "Self-Test",
                                  "Power", "About"};
constexpr int kHomeCount = 8;
constexpr int kHomeRows = 5;
int homeSel = 0;
int homeTop = 0;

void adjustHomeTop() {
  if (homeSel < homeTop) homeTop = homeSel;
  if (homeSel >= homeTop + kHomeRows) homeTop = homeSel - kHomeRows + 1;
  if (homeTop > kHomeCount - kHomeRows) homeTop = kHomeCount - kHomeRows;
  if (homeTop < 0) homeTop = 0;
}

// Short SD status for screen headers: free space, or a warning when space is low.
const char* sdHeaderTag() {
  static char buf[16];
  if (!storageReady()) return "no SD";
  if (storageFull()) return "SD FULL";
  if (storageLow()) return "SD LOW";
  const uint64_t freeMb = storageFreeBytes() / (1024ULL * 1024ULL);
  if (freeMb >= 1024ULL) {
    snprintf(buf, sizeof(buf), "SD %.1fG", freeMb / 1024.0);
  } else {
    snprintf(buf, sizeof(buf), "SD %uM", (unsigned)freeMb);
  }
  return buf;
}

void drawHome() {
  ui::menu("BACK UP LOCKSMITHS TOOLS", kHomeItems, kHomeCount, homeSel, homeTop, "Turn: move   Press: open",
           sdHeaderTag());
}

void enterHome() {
  screen = SCR_HOME;
  drawHome();
}

void handleHome(const InputEvents& ev) {
  if (ev.turn != 0) {
    homeSel = wrapMove(homeSel, kHomeCount, ev.turn);
    adjustHomeTop();
    drawHome();
    return;
  }
  if (!ev.click) return;
  switch (homeSel) {
    case 0: enterBandPicker(); break;
    case 1: enterFind(); break;
    case 2: enterSaved(); break;
    case 3: enterNfc(); break;
    case 4: enterGuide(); break;
    case 5: enterSelfTest(); break;
    case 6: enterPower(); break;
    default: enterAbout(); break;
  }
}

// ===================== NFC card check =====================

NfcCard nfcCard;
bool nfcFound = false;
bool nfcSaved = false;
bool nfcError = false;
const char* nfcErrorText = "";
uint32_t nfcAnimMs = 0;
uint8_t nfcDots = 0;

void drawNfcScanDots() {
  static char dots[16];
  nfcDots = (uint8_t)((nfcDots + 1) % 4);
  snprintf(dots, sizeof(dots), "Scanning%.*s", (int)nfcDots, "...");
  ui::text(ui::W / 2, 108, dots, 1, ui::COL_ACCENT, ui::COL_BG, 1);
}

void drawNfcScanning() {
  ui::clearBody();
  ui::header("NFC CARD CHECK", sdHeaderTag());
  ui::footer("Hold: back");
  ui::text(ui::W / 2, 52, "Hold card on reader", 2, ui::COL_TEXT, ui::COL_BG, 1);
  ui::text(ui::W / 2, 82, "MIFARE / NTAG / DESFire / Ultralight", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
  nfcDots = 0;
  drawNfcScanDots();
  nfcAnimMs = millis();
}

void drawNfcCardInfo() {
  ui::clearBody();
  ui::header("NFC CARD CHECK", nfcSaved ? "SAVED" : sdHeaderTag());
  ui::footer("Press: next card   Hold: back");

  char uid[40];
  uidToHex(nfcCard.uid, nfcCard.uidLen, uid, sizeof(uid));
  ui::text(10, 26, "UID", 1, ui::COL_MUTED);
  ui::text(10, 36, uid, 2, ui::COL_ACCENT);
  ui::text(10, 58, nfcCard.type, 2, ui::COL_TEXT);

  char meta[56];
  snprintf(meta, sizeof(meta), "ATQA %04X   SAK %02X   UID len %u", nfcCard.atqa,
           nfcCard.sak, (unsigned)nfcCard.uidLen);
  ui::text(10, 80, meta, 1, ui::COL_MUTED);
  tft.fillRect(10, 93, ui::W - 20, 1, ui::COL_PANEL);

  // Wrap the NDEF / note text into up to four lines of 50 characters.
  const char* note = nfcCard.note[0] ? nfcCard.note : "No NDEF data";
  const size_t len = strlen(note);
  constexpr size_t kLineChars = 50;
  for (size_t start = 0, line = 0; start < len && line < 4; start += kLineChars, ++line) {
    char buf[52];
    size_t n = len - start;
    if (n > kLineChars) n = kLineChars;
    memcpy(buf, note + start, n);
    buf[n] = '\0';
    ui::text(10, 99 + line * 11, buf, 1, ui::COL_TEXT);
  }
}

void drawNfcError() {
  ui::clearBody();
  ui::header("NFC CARD CHECK", "ERROR");
  ui::footer("Press / Hold: back");
  ui::text(ui::W / 2, 54, nfcErrorText, 2, ui::COL_ERR, ui::COL_BG, 1);
  ui::text(ui::W / 2, 84, "Check the PN532 reader on the board.", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
}

void enterNfc() {
  screen = SCR_NFC;
  nfcFound = false;
  nfcSaved = false;
  nfcError = false;
  if (!nfc.ready() && !nfc.begin()) {
    nfcError = true;
    nfcErrorText = "PN532 not found";
    drawNfcError();
    return;
  }
  drawNfcScanning();
}

void handleNfc(const InputEvents& ev) {
  if (nfcError) {
    if (ev.click || ev.back) enterHome();
    return;
  }
  if (ev.back) {
    enterHome();
    return;
  }
  if (nfcFound) {
    if (ev.click) {
      nfcFound = false;
      nfcSaved = false;
      drawNfcScanning();
    }
    return;
  }

  NfcCard card;
  if (nfc.pollCard(card)) {
    nfcCard = card;
    nfcFound = true;
    char uid[40];
    uidToHex(card.uid, card.uidLen, uid, sizeof(uid));
    char line[260];
    snprintf(line, sizeof(line), "t=%lus uid=%s type=%s atqa=%04X sak=%02X info=%s",
             (unsigned long)(millis() / 1000), uid, card.type, card.atqa, card.sak,
             card.note[0] ? card.note : "none");
    nfcSaved = storageAppendNfc(line);
    drawNfcCardInfo();
    return;
  }

  const uint32_t now = millis();
  if ((uint32_t)(now - nfcAnimMs) >= 350) {
    nfcAnimMs = now;
    drawNfcScanDots();
  }
}

// ===================== Sub-GHz live =====================

RfCapture liveCap;
int rfBand = 2;
enum RfMode : uint8_t { RF_MODE_LIVE, RF_MODE_ARMED, RF_MODE_RESULT };
RfMode rfMode = RF_MODE_LIVE;
int rfActionSel = 0;
const char* const kResultActions[] = {"Replay x3", "Save to SD", "Done"};
constexpr int kResultActionCount = 3;
char rfStatus[48] = "";
uint32_t rfLastBarMs = 0;
float rfPeak = -100.0f;
bool rfMonitorOk = false;

void drawActionRows(const char* const* items, int count, int selected, int16_t y0) {
  for (int i = 0; i < count; ++i) {
    const int16_t y = (int16_t)(y0 + i * 26);
    const bool sel = (i == selected);
    const uint16_t bg = sel ? ui::COL_ACCENT : ui::COL_BG;
    const uint16_t fg = sel ? ui::COL_SEL_FG : ui::COL_TEXT;
    if (sel) {
      tft.fillRoundRect(8, y, ui::W - 16, 22, 4, bg);
    }
    ui::text(18, y + 3, items[i], 2, fg, bg);
  }
}

void drawRfUnavailable() {
  ui::clearBody();
  ui::header("SUB-GHZ REMOTE", "no radio");
  ui::footer("Press: retry   Hold: back");
  ui::text(ui::W / 2, 52, "CC1101 not found", 2, ui::COL_ERR, ui::COL_BG, 1);
  ui::text(ui::W / 2, 82, "The onboard Sub-GHz radio did not answer.", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
}

void drawRfLiveFrame() {
  ui::clearBody();
  ui::header("SUB-GHZ REMOTE", RF_BANDS[rfBand].label);
  ui::footer("Turn: band   Press: capture   Hold: back");
  tft.fillRect(10, 50, 300, 15, ui::COL_PANEL);
  ui::text(10, 80, RF_BANDS[rfBand].use, 1, ui::COL_MUTED);
  ui::text(10, 92, "Press: record   Turn: next band", 1, ui::COL_MUTED);
  if (rfStatus[0] != '\0') {
    ui::text(10, 108, rfStatus, 1, ui::COL_ACCENT);
  }
}

void drawRfLiveDynamic(float rssi) {
  char num[20];
  snprintf(num, sizeof(num), "%.0f dBm", rssi);
  ui::text(10, 28, num, 2, rssi > -70.0f ? ui::COL_ACCENT : ui::COL_TEXT);

  // Clear the peak marker strips, then redraw the bar.
  tft.fillRect(10, 44, 300, 6, ui::COL_BG);
  tft.fillRect(10, 65, 300, 8, ui::COL_BG);
  tft.fillRect(10, 50, 300, 15, ui::COL_PANEL);

  int w = (int)((rssi + 100.0f) / 70.0f * 300.0f);
  if (w < 0) w = 0;
  if (w > 300) w = 300;
  const uint16_t col =
      rssi > -60.0f ? ui::COL_ERR : (rssi > -75.0f ? ui::COL_WARN : ui::COL_OK);
  if (w > 0) {
    tft.fillRect(10, 50, w, 15, col);
  }
  int pw = (int)((rfPeak + 100.0f) / 70.0f * 300.0f);
  if (pw < 0) pw = 0;
  if (pw > 299) pw = 299;
  tft.drawFastVLine(10 + pw, 44, 23, ui::COL_TEXT);
}

void drawRfArmed() {
  ui::clearBody();
  ui::header("SUB-GHZ REMOTE", RF_BANDS[rfBand].label);
  ui::footer("Press: cancel   Hold: back");
  ui::text(ui::W / 2, 42, "LISTENING", 2, ui::COL_ACCENT, ui::COL_BG, 1);
  ui::text(ui::W / 2, 72, "Press the remote button near the antenna.", 1, ui::COL_TEXT,
           ui::COL_BG, 1);
  ui::text(ui::W / 2, 86, "Recording starts when a carrier is seen.", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
  ui::text(ui::W / 2, 108, "Keep the remote 10-30 cm away.", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
}

void drawRfStatusLine(int16_t y) {
  tft.fillRect(0, y, ui::W, 10, ui::COL_BG);
  if (rfStatus[0] != '\0') {
    ui::text(10, y, rfStatus, 1, ui::COL_ACCENT);
  }
}

void drawRfResult() {
  ui::clearBody();
  ui::header("CAPTURE", RF_BANDS[rfBand].label);
  ui::footer("Turn: move   Press: choose   Hold: back");
  char info[64];
  const uint32_t lenMs =
      liveCap.count ? liveCap.timesUs[liveCap.count - 1] / 1000UL : 0;
  snprintf(info, sizeof(info), "Edges: %u    Length: %u ms", (unsigned)liveCap.count,
           (unsigned)lenMs);
  ui::text(10, 26, info, 1, ui::COL_TEXT);
  drawRfStatusLine(38);
  drawActionRows(kResultActions, kResultActionCount, rfActionSel, 52);
}

void enterRfLive() {
  screen = SCR_RF_LIVE;
  rfMode = RF_MODE_LIVE;
  rfStatus[0] = '\0';
  rfPeak = -100.0f;
  rfLastBarMs = 0;
  if (!rf.available() && !rf.begin()) {
    rfMonitorOk = false;
    drawRfUnavailable();
    return;
  }
  rf.setBand(rfBand);
  rfMonitorOk = rf.startMonitor();
  if (!rfMonitorOk) {
    snprintf(rfStatus, sizeof(rfStatus), "Radio start failed.");
  }
  drawRfLiveFrame();
  rfLastBarMs = 0;
}

void handleRfLive(const InputEvents& ev) {
  if (!rf.available()) {
    if (ev.click) enterRfLive();
    else if (ev.back) enterHome();
    return;
  }

  if (rfMode == RF_MODE_LIVE) {
    if (ev.back) {
      rf.stop();
      enterHome();
      return;
    }
    if (ev.turn != 0) {
      rfBand = wrapMove(rfBand, RF_BAND_COUNT, ev.turn);
      rfPeak = -100.0f;
      rfStatus[0] = '\0';
      rf.setBand(rfBand);
      rfMonitorOk = rf.startMonitor();
      if (!rfMonitorOk) {
        snprintf(rfStatus, sizeof(rfStatus), "Radio start failed.");
      }
      drawRfLiveFrame();
      rfLastBarMs = 0;
      return;
    }
    if (ev.click) {
      rf.armCapture();
      rfMode = RF_MODE_ARMED;
      drawRfArmed();
      return;
    }
    const uint32_t now = millis();
    if (rfMonitorOk && (uint32_t)(now - rfLastBarMs) >= 80) {
      rfLastBarMs = now;
      const float rssi = rf.readRssi();
      if (rssi > rfPeak) rfPeak = rssi;
      drawRfLiveDynamic(rssi);
    }
    return;
  }

  // RF_MODE_ARMED
  if (ev.back) {
    rf.cancelCapture();
    rf.stop();
    enterHome();
    return;
  }
  if (ev.click) {
    rf.cancelCapture();
    rfMode = RF_MODE_LIVE;
    drawRfLiveFrame();
    rfLastBarMs = 0;
    return;
  }
  const int8_t result = rf.capturePoll(liveCap);
  if (result == 1) {
    rfMode = RF_MODE_RESULT;
    rfActionSel = 0;
    rfStatus[0] = '\0';
    drawRfResult();
  } else if (result == -1) {
    rfMode = RF_MODE_LIVE;
    snprintf(rfStatus, sizeof(rfStatus), "No signal found. Try again.");
    drawRfLiveFrame();
    rfLastBarMs = 0;
  }
}

void handleRfResult(const InputEvents& ev) {
  if (ev.back) {
    rfMode = RF_MODE_LIVE;
    rfStatus[0] = '\0';
    rfPeak = -100.0f;
    if (rf.available()) rf.startMonitor();
    drawRfLiveFrame();
    rfLastBarMs = 0;
    return;
  }
  if (ev.turn != 0) {
    rfActionSel = wrapMove(rfActionSel, kResultActionCount, ev.turn);
    drawRfResult();
    return;
  }
  if (!ev.click) return;

  if (rfActionSel == 0) {
    snprintf(rfStatus, sizeof(rfStatus), "Transmitting x3...");
    drawRfStatusLine(38);
    const bool ok = rf.replay(liveCap, 3);
    snprintf(rfStatus, sizeof(rfStatus), ok ? "Signal sent x3." : "Transmit failed.");
    drawRfResult();
  } else if (rfActionSel == 1) {
    char name[SAVED_NAME_LEN];
    if (storageReady() && storageFull()) {
      snprintf(rfStatus, sizeof(rfStatus), "SD full. Delete old signals.");
    } else if (rfSaveCapture(liveCap, name, sizeof(name))) {
      snprintf(rfStatus, sizeof(rfStatus), "Saved: %s", name);
    } else {
      snprintf(rfStatus, sizeof(rfStatus),
               storageReady() ? "Save failed." : "No SD card.");
    }
    drawRfResult();
  } else {
    rfMode = RF_MODE_LIVE;
    rfStatus[0] = '\0';
    rfPeak = -100.0f;
    if (rf.available()) rf.startMonitor();
    drawRfLiveFrame();
    rfLastBarMs = 0;
  }
}

// ===================== Band picker =====================

int bandSel = 2;
int bandTop = 0;

void adjustBandTop() {
  if (bandSel < bandTop) bandTop = bandSel;
  if (bandSel >= bandTop + 5) bandTop = bandSel - 4;
  if (bandTop > RF_BAND_COUNT - 5) bandTop = RF_BAND_COUNT - 5;
  if (bandTop < 0) bandTop = 0;
}

void drawBandPicker() {
  ui::clearBody();
  ui::header("SUB-GHZ BAND", "RF");
  ui::footer("Turn: band   Press: use   Hold: back");
  constexpr int kRows = 5;
  for (int i = 0; i < kRows && (bandTop + i) < RF_BAND_COUNT; ++i) {
    const int idx = bandTop + i;
    const int16_t y = (int16_t)(ui::HEADER_H + 4 + i * 24);
    const bool sel = (idx == bandSel);
    const uint16_t bg = sel ? ui::COL_ACCENT : ui::COL_BG;
    const uint16_t fg = sel ? ui::COL_SEL_FG : ui::COL_TEXT;
    if (sel) tft.fillRoundRect(8, y, ui::W - 16, 22, 4, bg);
    ui::text(16, y + 2, RF_BANDS[idx].label, 2, fg, bg);
    ui::text(ui::W - 14, y + 8, RF_BANDS[idx].use, 1,
             sel ? ui::COL_SEL_FG : ui::COL_MUTED, bg, 2);
  }
}

void enterBandPicker() {
  screen = SCR_RF_BAND;
  bandSel = rfBand;
  bandTop = 0;
  adjustBandTop();
  drawBandPicker();
}

void handleBandPicker(const InputEvents& ev) {
  if (ev.back) {
    enterHome();
    return;
  }
  if (ev.turn != 0) {
    bandSel = wrapMove(bandSel, RF_BAND_COUNT, ev.turn);
    adjustBandTop();
    drawBandPicker();
    return;
  }
  if (ev.click) {
    rfBand = bandSel;
    enterRfLive();
  }
}

// ===================== Saved signals =====================

constexpr int kMaxSaved = 24;
RfCapture savedCap;
char savedNames[kMaxSaved][SAVED_NAME_LEN];
int savedCount = 0;
int savedSel = 0;
int savedTop = 0;
enum SavedMode : uint8_t { SAVED_LIST, SAVED_DETAIL };
SavedMode savedMode = SAVED_LIST;
int savedActionSel = 0;
const char* const kSavedActions[] = {"Replay x3", "Delete file", "Cancel"};
constexpr int kSavedActionCount = 3;

void adjustSavedTop() {
  if (savedSel < savedTop) savedTop = savedSel;
  if (savedSel >= savedTop + 5) savedTop = savedSel - 4;
  if (savedTop < 0) savedTop = 0;
}

void refreshSavedList() {
  savedCount = storageReady() ? storageListCaptures(savedNames, kMaxSaved) : 0;
  if (savedSel >= savedCount) savedSel = savedCount > 0 ? savedCount - 1 : 0;
  if (savedTop > savedSel) savedTop = savedSel;
  adjustSavedTop();
}

void drawSavedList() {
  if (savedCount == 0) {
    ui::clearBody();
    ui::header("SAVED SIGNALS", "0");
    ui::footer("Hold: back");
    ui::text(ui::W / 2, 54, "No saved signals.", 2, ui::COL_TEXT, ui::COL_BG, 1);
    ui::text(ui::W / 2, 84,
             storageReady() ? "Capture one in Sub-GHz Remote." : "Insert an SD card to save signals.",
             1, ui::COL_MUTED, ui::COL_BG, 1);
    return;
  }
  const char* ptrs[kMaxSaved];
  for (int i = 0; i < savedCount; ++i) ptrs[i] = savedNames[i];
  char right[16];
  snprintf(right, sizeof(right), "%d/%d", savedSel + 1, savedCount);
  ui::menu("SAVED SIGNALS", ptrs, savedCount, savedSel, savedTop,
           "Turn: select  Press: open  Hold: back", right);
}

void drawSavedDetail() {
  ui::clearBody();
  ui::header("SAVED SIGNAL", savedNames[savedSel]);
  ui::footer("Turn: move   Press: choose   Hold: back");
  char info[72];
  const uint32_t lenMs =
      savedCap.count ? savedCap.timesUs[savedCap.count - 1] / 1000UL : 0;
  snprintf(info, sizeof(info), "%.2f MHz    %u edges    %u ms", savedCap.freqMhz,
           (unsigned)savedCap.count, (unsigned)lenMs);
  ui::text(10, 26, info, 1, ui::COL_TEXT);
  drawRfStatusLine(38);
  drawActionRows(kSavedActions, kSavedActionCount, savedActionSel, 52);
}

void enterSaved() {
  screen = SCR_RF_SAVED;
  savedMode = SAVED_LIST;
  savedSel = 0;
  savedTop = 0;
  rfStatus[0] = '\0';
  if (rf.available()) rf.stop();
  refreshSavedList();
  drawSavedList();
}

void openSavedDetail() {
  char path[64];
  snprintf(path, sizeof(path), "/keybench/captures/%s", savedNames[savedSel]);
  if (rfLoadCapture(path, savedCap)) {
    savedMode = SAVED_DETAIL;
    savedActionSel = 0;
    rfStatus[0] = '\0';
    drawSavedDetail();
  }
}

void backToSavedList() {
  savedMode = SAVED_LIST;
  refreshSavedList();
  drawSavedList();
}

void handleSaved(const InputEvents& ev) {
  if (savedMode == SAVED_LIST) {
    if (ev.back) {
      enterHome();
      return;
    }
    if (ev.turn != 0) {
      if (savedCount > 0) {
        savedSel = wrapMove(savedSel, savedCount, ev.turn);
        adjustSavedTop();
      }
      drawSavedList();
    }
    if (ev.click && savedCount > 0) {
      openSavedDetail();
    }
    return;
  }

  // SAVED_DETAIL
  if (ev.back) {
    backToSavedList();
    return;
  }
  if (ev.turn != 0) {
    savedActionSel = wrapMove(savedActionSel, kSavedActionCount, ev.turn);
    drawSavedDetail();
    return;
  }
  if (!ev.click) return;

  if (savedActionSel == 0) {
    snprintf(rfStatus, sizeof(rfStatus), "Transmitting x3...");
    drawRfStatusLine(38);
    const bool ok = rf.replay(savedCap, 3);
    snprintf(rfStatus, sizeof(rfStatus), ok ? "Signal sent x3." : "Transmit failed.");
    drawSavedDetail();
  } else if (savedActionSel == 1) {
    char path[64];
    snprintf(path, sizeof(path), "/keybench/captures/%s", savedNames[savedSel]);
    if (SD.remove(path)) {
      backToSavedList();
    } else {
      snprintf(rfStatus, sizeof(rfStatus), "Delete failed.");
      drawSavedDetail();
    }
  } else {
    backToSavedList();
  }
}

// ===================== Find Frequency =====================

constexpr int kFindDwellMs = 330;
constexpr int kFindSettleMs = 70;
constexpr int kFindSampleMs = 45;
constexpr float kFindMinDeltaDb = 12.0f;
constexpr float kFindMinPeakDbm = -85.0f;
constexpr int kFindTopCount = 3;

enum FindMode : uint8_t { FIND_SCAN, FIND_RESULT };
FindMode findMode = FIND_SCAN;
float findPeak[RF_BAND_COUNT];
float findFloor[RF_BAND_COUNT];
float findHopMax = -120.0f;
float findRssiNow = -120.0f;
float findBestDelta = -100.0f;
int findBest = -1;
int findIndex = 0;
uint32_t findHopStartMs = 0;
uint32_t findNextSampleMs = 0;
int findResults[kFindTopCount];
int findResultCount = 0;

void finderResetStats() {
  for (int i = 0; i < RF_BAND_COUNT; ++i) {
    findPeak[i] = -200.0f;
    findFloor[i] = 1000.0f;
  }
  findBest = -1;
  findBestDelta = -100.0f;
  findResultCount = 0;
}

void finderRecordHop() {
  const float v = findHopMax < -120.0f ? -120.0f : findHopMax;
  if (v < findFloor[findIndex]) findFloor[findIndex] = v;
  if (v > findPeak[findIndex]) findPeak[findIndex] = v;
  if (findFloor[findIndex] < 500.0f) {
    const float delta = findPeak[findIndex] - findFloor[findIndex];
    if (delta > findBestDelta) {
      findBestDelta = delta;
      findBest = findIndex;
    }
  }
}

void finderStartHop(int index) {
  findIndex = index;
  findHopMax = -120.0f;
  findRssiNow = -120.0f;
  findHopStartMs = millis();
  findNextSampleMs = findHopStartMs + kFindSettleMs;
  rf.tuneMonitor(RF_BANDS[index].mhz);
}

void finderBuildResults() {
  bool used[RF_BAND_COUNT] = {false};
  findResultCount = 0;
  for (int k = 0; k < kFindTopCount; ++k) {
    int pick = -1;
    for (int i = 0; i < RF_BAND_COUNT; ++i) {
      if (used[i] || findFloor[i] > 500.0f) continue;
      if (findPeak[i] < kFindMinPeakDbm) continue;
      if ((findPeak[i] - findFloor[i]) < kFindMinDeltaDb) continue;
      if (pick < 0 || findPeak[i] > findPeak[pick]) pick = i;
    }
    if (pick < 0) break;
    used[pick] = true;
    findResults[findResultCount++] = pick;
  }
}

void drawFindScanFrame() {
  ui::clearBody();
  ui::header("FIND FREQUENCY", "press: stop");
  ui::footer("Press: stop and show   Hold: back");
  tft.fillRect(10, 50, 300, 15, ui::COL_PANEL);
  ui::text(10, 86, "Press the remote a few times, 1 s each.", 1, ui::COL_MUTED);
  ui::text(10, 118, "Sweeps 10 bands, about 3 s per pass.", 1, ui::COL_MUTED);
}

void drawFindScanDynamic() {
  char buf[48];
  tft.fillRect(0, 26, ui::W, 18, ui::COL_BG);
  ui::text(10, 28, RF_BANDS[findIndex].label, 2, ui::COL_ACCENT);
  snprintf(buf, sizeof(buf), "%.0f dBm", findRssiNow);
  ui::text(ui::W - 10, 28, buf, 2, ui::COL_TEXT, ui::COL_BG, 2);

  tft.fillRect(10, 50, 300, 15, ui::COL_PANEL);
  int w = (int)((findRssiNow + 100.0f) / 70.0f * 300.0f);
  if (w < 0) w = 0;
  if (w > 300) w = 300;
  const uint16_t col =
      findRssiNow > -60.0f ? ui::COL_ERR : (findRssiNow > -75.0f ? ui::COL_WARN : ui::COL_OK);
  if (w > 0) {
    tft.fillRect(10, 50, w, 15, col);
  }

  tft.fillRect(10, 70, 300, 12, ui::COL_BG);
  ui::text(10, 72, RF_BANDS[findIndex].use, 1, ui::COL_MUTED);

  tft.fillRect(10, 100, 300, 12, ui::COL_BG);
  if (findBest >= 0 && findBestDelta >= kFindMinDeltaDb) {
    snprintf(buf, sizeof(buf), "Best: %s   %.0f dBm", RF_BANDS[findBest].label,
             findPeak[findBest]);
    ui::text(10, 102, buf, 1, ui::COL_ACCENT);
  } else {
    ui::text(10, 102, "Best: searching...", 1, ui::COL_MUTED);
  }
}

void drawFindResult() {
  ui::clearBody();
  ui::header("FIND RESULT", "press: again");
  ui::footer("Press: scan again   Hold: back");
  if (findResultCount == 0) {
    ui::text(ui::W / 2, 48, "No remote found.", 2, ui::COL_TEXT, ui::COL_BG, 1);
    ui::text(ui::W / 2, 78, "Press the remote more times, closer to", 1, ui::COL_MUTED,
             ui::COL_BG, 1);
    ui::text(ui::W / 2, 90, "the antenna, then scan again.", 1, ui::COL_MUTED,
             ui::COL_BG, 1);
    return;
  }
  ui::text(10, 28, "Signal found on:", 2, ui::COL_ACCENT);
  for (int k = 0; k < findResultCount; ++k) {
    const int i = findResults[k];
    char buf[72];
    snprintf(buf, sizeof(buf), "%d. %s   peak %.0f dBm   noise %.0f dBm", k + 1,
             RF_BANDS[i].label, findPeak[i], findFloor[i]);
    ui::text(10, 52 + k * 14, buf, 1, k == 0 ? ui::COL_TEXT : ui::COL_MUTED);
  }
  ui::text(10, 100, "Open Sub-GHz Remote, turn to that band,", 1, ui::COL_MUTED);
  ui::text(10, 112, "then press to record and replay.", 1, ui::COL_MUTED);
}

void enterFind() {
  screen = SCR_FIND;
  findMode = FIND_SCAN;
  finderResetStats();
  if (!rf.available() && !rf.begin()) {
    ui::clearBody();
    ui::header("FIND FREQUENCY", "no radio");
    ui::footer("Press: retry   Hold: back");
    ui::text(ui::W / 2, 52, "CC1101 not found", 2, ui::COL_ERR, ui::COL_BG, 1);
    ui::text(ui::W / 2, 82, "The onboard Sub-GHz radio did not answer.", 1, ui::COL_MUTED,
             ui::COL_BG, 1);
    return;
  }
  drawFindScanFrame();
  finderStartHop(0);
  drawFindScanDynamic();
}

void handleFind(const InputEvents& ev) {
  if (ev.back) {
    if (rf.available()) rf.stop();
    enterHome();
    return;
  }
  if (!rf.available()) {
    if (ev.click) enterFind();
    return;
  }
  if (findMode == FIND_RESULT) {
    if (ev.click) enterFind();
    return;
  }

  // FIND_SCAN
  if (ev.click) {
    finderRecordHop();
    rf.stop();
    finderBuildResults();
    findMode = FIND_RESULT;
    drawFindResult();
    return;
  }
  const uint32_t now = millis();
  if ((int32_t)(now - findNextSampleMs) >= 0) {
    findNextSampleMs = now + kFindSampleMs;
    const float r = rf.readRssi();
    if (r > findHopMax) findHopMax = r;
    findRssiNow = r;
    drawFindScanDynamic();
  }
  if ((uint32_t)(now - findHopStartMs) >= (uint32_t)kFindDwellMs) {
    finderRecordHop();
    finderStartHop((findIndex + 1) % RF_BAND_COUNT);
    drawFindScanDynamic();
  }
}

// ===================== Self-test =====================

struct SelfTestState {
  bool sdOk = false;
  bool rfOk = false;
  int8_t rfRev = -1;
  bool nfcOk = false;
  uint32_t nfcFw = 0;
  int turns = 0;
} st;

void runSelfTest() {
  st.sdOk = storageReady() || storageBegin();
  if (!rf.available()) rf.begin();
  rf.stop();
  st.rfOk = rf.available();
  st.rfRev = rf.chipVersion();
  st.nfcOk = nfc.ready() || nfc.begin();
  st.nfcFw = nfc.firmwareVersion();
}

void drawSelfTestRow(int16_t y, const char* label, const char* value, uint16_t color) {
  ui::text(10, y, label, 2, ui::COL_TEXT);
  ui::text(150, y, value, 2, color);
}

void drawSelfTestTurns() {
  char buf[24];
  snprintf(buf, sizeof(buf), "turns: %d", st.turns);
  tft.fillRect(150, 125, 160, 18, ui::COL_BG);
  ui::text(150, 125, buf, 2, ui::COL_MUTED);
}

void drawSelfTest() {
  ui::clearBody();
  ui::header("SELF-TEST", "Press: rerun");
  ui::footer("Turn: encoder test   Press: rerun   Hold: back");
  char val[24];

  drawSelfTestRow(25, "Display", "PASS", ui::COL_OK);

  // SD card: show free space; yellow when below 50 MB, red when missing.
  if (!st.sdOk) {
    drawSelfTestRow(45, "SD card", "NOT FOUND", ui::COL_ERR);
  } else {
    const uint64_t freeB = storageFreeBytes();
    const bool low = storageLow();
    if (freeB >= 1024ULL * 1024ULL * 1024ULL) {
      snprintf(val, sizeof(val), "%s %.1fG", low ? "LOW" : "PASS",
               freeB / (1024.0 * 1024.0 * 1024.0));
    } else {
      snprintf(val, sizeof(val), "%s %uM", low ? "LOW" : "PASS",
               (unsigned)(freeB / (1024ULL * 1024ULL)));
    }
    drawSelfTestRow(45, "SD card", val, low ? ui::COL_WARN : ui::COL_OK);
  }

  // ESP32 flash: free space in the 6.4 MB app partition =
  // OTA slot size (ESP.getFreeSketchSpace) minus the running firmware.
  const uint32_t appKb = ESP.getFreeSketchSpace() / 1024UL;
  const uint32_t sketchKb = ESP.getSketchSize() / 1024UL;
  if (appKb > sketchKb) {
    snprintf(val, sizeof(val), "PASS %.1fM", (appKb - sketchKb) / 1024.0);
  } else {
    snprintf(val, sizeof(val), "PASS --");
  }
  drawSelfTestRow(65, "Flash", val, ui::COL_OK);

  if (st.rfOk) {
    snprintf(val, sizeof(val), "PASS 0x%02X", (unsigned)(st.rfRev < 0 ? 0 : st.rfRev));
  } else {
    snprintf(val, sizeof(val), "NOT FOUND");
  }
  drawSelfTestRow(85, "CC1101", val, st.rfOk ? ui::COL_OK : ui::COL_ERR);

  if (st.nfcOk) {
    snprintf(val, sizeof(val), "PASS %u.%u", (unsigned)((st.nfcFw >> 16) & 0xFF),
             (unsigned)((st.nfcFw >> 8) & 0xFF));
  } else {
    snprintf(val, sizeof(val), "NOT FOUND");
  }
  drawSelfTestRow(105, "PN532", val, st.nfcOk ? ui::COL_OK : ui::COL_ERR);

  ui::text(10, 125, "Encoder", 2, ui::COL_MUTED);
  drawSelfTestTurns();
}

void enterSelfTest() {
  screen = SCR_SELFTEST;
  st.turns = 0;
  runSelfTest();
  drawSelfTest();
}

void handleSelfTest(const InputEvents& ev) {
  if (ev.back) {
    enterHome();
    return;
  }
  if (ev.click) {
    st.turns = 0;
    runSelfTest();
    drawSelfTest();
    return;
  }
  if (ev.turn != 0) {
    st.turns += ev.turn;
    drawSelfTestTurns();
  }
}

// ===================== Power =====================

enum PowerMode : uint8_t { PWR_MENU, PWR_CONFIRM };
PowerMode powerMode = PWR_MENU;
int powerSel = 0;
int powerConfirmSel = 0;
char powerStatus[64] = "";
const char* const kPowerItems[] = {"Power off", "Restart", "Back"};
constexpr int kPowerCount = 3;
const char* const kPowerConfirmItems[] = {"Yes, power off", "Cancel"};
constexpr int kPowerConfirmCount = 2;

const char* powerTag() {
  const int8_t usb = powerUsbPresent();
  if (usb == 1) return "USB";
  if (usb == 0) return "battery";
  return "no PMU";
}

void drawPowerMenu() {
  ui::clearBody();
  ui::header("POWER", powerTag());
  ui::footer("Turn: move   Press: choose   Hold: back");
  drawActionRows(kPowerItems, kPowerCount, powerSel, 26);
  char bat[40];
  const int mv = powerBatteryMv();
  if (mv > 2500) {
    snprintf(bat, sizeof(bat), "Battery %.2f V", mv / 1000.0f);
  } else {
    snprintf(bat, sizeof(bat), "Battery --");
  }
  ui::text(10, 104, bat, 1, ui::COL_MUTED);
  ui::text(10, 116, "Power off stops the board completely. To start it", 1, ui::COL_MUTED);
  ui::text(10, 127, "again, press the PWR key or connect USB.", 1, ui::COL_MUTED);
  if (powerStatus[0] != '\0') {
    ui::text(10, 139, powerStatus, 1, ui::COL_ACCENT);
  }
}

void drawPowerConfirm() {
  ui::clearBody();
  ui::header("POWER OFF", powerTag());
  ui::footer("Turn: move   Press: choose   Hold: back");
  ui::text(ui::W / 2, 28, "Power off now?", 2, ui::COL_ACCENT, ui::COL_BG, 1);
  drawActionRows(kPowerConfirmItems, kPowerConfirmCount, powerConfirmSel, 52);
  ui::text(10, 116, "To start the board again: press the PWR key", 1, ui::COL_MUTED);
  ui::text(10, 127, "or connect USB.", 1, ui::COL_MUTED);
  if (powerStatus[0] != '\0') {
    ui::text(10, 139, powerStatus, 1, ui::COL_WARN);
  }
}

void enterPower() {
  screen = SCR_POWER;
  powerMode = PWR_MENU;
  powerSel = 0;
  powerStatus[0] = '\0';
  drawPowerMenu();
}

void restartBoard() {
  ui::fillScreen(ui::COL_BG);
  ui::text(ui::W / 2, 64, "Restarting...", 2, ui::COL_ACCENT, ui::COL_BG, 1);
  ui::text(ui::W / 2, 92, "Restarts the board and all radios.", 1, ui::COL_MUTED, ui::COL_BG, 1);
  delay(250);
  if (rf.available()) rf.stop();
  ESP.restart();
}

void powerOffNow() {
  ui::fillScreen(ui::COL_BG);
  ui::text(ui::W / 2, 64, "Powering off...", 2, ui::COL_ACCENT, ui::COL_BG, 1);
  ui::text(ui::W / 2, 92, "PWR key or USB starts the board again.", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
  delay(350);
  if (rf.available()) rf.stop();
  if (!powerShutdown()) {
    powerMode = PWR_CONFIRM;
    snprintf(powerStatus, sizeof(powerStatus), "Shutdown command failed.");
    drawPowerConfirm();
    return;
  }
  // The battery path should be cut now. Turn off the rest as well.
  digitalWrite(DISPLAY_BL, LOW);
  digitalWrite(BOARD_PWR_EN, LOW);
  while (true) {
    delay(1000);
  }
}

void handlePower(const InputEvents& ev) {
  if (powerMode == PWR_MENU) {
    if (ev.back) {
      enterHome();
      return;
    }
    if (ev.turn != 0) {
      powerSel = wrapMove(powerSel, kPowerCount, ev.turn);
      powerStatus[0] = '\0';
      drawPowerMenu();
      return;
    }
    if (!ev.click) return;
    if (powerSel == 0) {
      powerMode = PWR_CONFIRM;
      powerConfirmSel = 0;
      powerStatus[0] = '\0';
      drawPowerConfirm();
    } else if (powerSel == 1) {
      restartBoard();
    } else {
      enterHome();
    }
    return;
  }

  // PWR_CONFIRM
  if (ev.back) {
    powerMode = PWR_MENU;
    powerStatus[0] = '\0';
    drawPowerMenu();
    return;
  }
  if (ev.turn != 0) {
    powerConfirmSel = wrapMove(powerConfirmSel, kPowerConfirmCount, ev.turn);
    powerStatus[0] = '\0';
    drawPowerConfirm();
    return;
  }
  if (!ev.click) return;

  if (powerConfirmSel == 1) {
    powerMode = PWR_MENU;
    powerStatus[0] = '\0';
    drawPowerMenu();
    return;
  }
  const int8_t usb = powerUsbPresent();
  if (usb == 1) {
    snprintf(powerStatus, sizeof(powerStatus), "USB is connected. Unplug USB first.");
    drawPowerConfirm();
  } else if (usb < 0) {
    snprintf(powerStatus, sizeof(powerStatus), "BQ25896 charger chip not found.");
    drawPowerConfirm();
  } else {
    powerOffNow();
  }
}

// ===================== Work guide =====================

constexpr int kGuidePageCount = 3;
constexpr int kGuideLineCount = 7;
int guidePage = 0;
const char* const kGuideTitles[kGuidePageCount] = {
    "GARAGE / GATE REMOTE",
    "CAR KEY FOB",
    "NFC DOOR CARD",
};
const char* const kGuideText[kGuidePageCount][kGuideLineCount] = {
    {"1. Home > Find Frequency.",
     "2. Press the remote 2-3 times. Note the band.",
     "3. Home > Sub-GHz Remote, pick that band.",
     "4. Press. Hold remote 10-30 cm from antenna.",
     "5. Press remote. Replay x3. Fit antenna for range.",
     "Fixed-code remotes copy. Rolling-code (for example",
     "Security+ 2.0) will not open. Fit a new remote."},
    {"1. Bands: 315 (US), 433.92 / 868.30 (EU).",
     "2. Capture in Sub-GHz Remote, then Replay x3.",
     "Most car fobs are rolling code: replay will not",
     "unlock the car. Program a new fob to the car.",
     "3. Check the fob battery before you replace it.",
     "4. Key blade cut and transponder: use your usual",
     "vehicle key tools."},
    {"1. Home > NFC Card Check.",
     "2. Hold the card flat on the reader.",
     "3. Read UID, type (Classic, NTAG, DESFire).",
     "Every read is saved to /keybench/nfc_log.txt.",
     "The reader is read only: no write, no clone.",
     "Use it to identify a customer card before you",
     "order the right replacement."},
};

void drawGuide() {
  ui::clearBody();
  char right[8];
  snprintf(right, sizeof(right), "%d/%d", guidePage + 1, kGuidePageCount);
  ui::header("WORK GUIDE", right);
  ui::footer("Turn: page   Press: next   Hold: back");
  ui::text(10, 26, kGuideTitles[guidePage], 2, ui::COL_ACCENT);
  tft.fillRect(10, 46, ui::W - 20, 1, ui::COL_PANEL);
  for (int i = 0; i < kGuideLineCount; ++i) {
    ui::text(10, 52 + i * 13, kGuideText[guidePage][i], 1, ui::COL_TEXT);
  }
}

void enterGuide() {
  screen = SCR_GUIDE;
  guidePage = 0;
  drawGuide();
}

void handleGuide(const InputEvents& ev) {
  if (ev.back) {
    enterHome();
    return;
  }
  if (ev.turn != 0) {
    guidePage = wrapMove(guidePage, kGuidePageCount, ev.turn);
    drawGuide();
    return;
  }
  if (ev.click) {
    guidePage = wrapMove(guidePage, kGuidePageCount, 1);
    drawGuide();
  }
}

// ===================== About =====================

void drawAbout() {
  ui::clearBody();
  ui::header("ABOUT");
  ui::footer("Press / Hold: back");
  ui::text(ui::W / 2, 26, "BACK UP LOCKSMITHS TOOLS", 2, ui::COL_ACCENT, ui::COL_BG, 1);
  ui::text(ui::W - 8, 4, "v1.0", 1, ui::COL_MUTED, ui::COL_PANEL, 2);
  ui::text(ui::W / 2, 46, "Locksmith bench tool for LilyGo T-Embed CC1101", 1, ui::COL_MUTED,
           ui::COL_BG, 1);
  ui::text(10, 64, "- NFC card ID: UID, type, NDEF (read only)", 1, ui::COL_TEXT);
  ui::text(10, 76, "- Sub-GHz remote: capture and replay", 1, ui::COL_TEXT);
  ui::text(10, 88, "- Saved signals and card log on SD card", 1, ui::COL_TEXT);
  ui::text(10, 108, "Use only on equipment you own or are", 1, ui::COL_WARN);
  ui::text(10, 120, "authorised to test. Replay can open", 1, ui::COL_WARN);
  ui::text(10, 132, "garage doors and gates near you.", 1, ui::COL_WARN);
}

void enterAbout() {
  screen = SCR_ABOUT;
  drawAbout();
}

void handleAbout(const InputEvents& ev) {
  if (ev.click || ev.back) enterHome();
}

}  // namespace

void setup() {
  pinMode(BOARD_PWR_EN, OUTPUT);
  digitalWrite(BOARD_PWR_EN, HIGH);

  pinMode(DISPLAY_CS, OUTPUT);
  digitalWrite(DISPLAY_CS, HIGH);
  pinMode(BOARD_SD_CS, OUTPUT);
  digitalWrite(BOARD_SD_CS, HIGH);
  pinMode(BOARD_CC1101_CS, OUTPUT);
  digitalWrite(BOARD_CC1101_CS, HIGH);
  delay(20);

  Serial.begin(115200);
  delay(100);

  ui::begin();
  inputBegin();
  storageBegin();
  nfc.begin();
  powerInit();
  rf.begin();

  Serial.println("Back Up Locksmiths Tools ready");
  enterHome();
}

void loop() {
  const InputEvents ev = inputPoll();
  switch (screen) {
    case SCR_HOME: handleHome(ev); break;
    case SCR_NFC: handleNfc(ev); break;
    case SCR_RF_BAND: handleBandPicker(ev); break;
    case SCR_RF_LIVE: handleRfLive(ev); break;
    case SCR_RF_RESULT: handleRfResult(ev); break;
    case SCR_RF_SAVED: handleSaved(ev); break;
    case SCR_FIND: handleFind(ev); break;
    case SCR_SELFTEST: handleSelfTest(ev); break;
    case SCR_POWER: handlePower(ev); break;
    case SCR_GUIDE: handleGuide(ev); break;
    case SCR_ABOUT: handleAbout(ev); break;
  }
  delay((screen == SCR_RF_LIVE && rfMode == RF_MODE_ARMED) ? 1 : 2);
}
