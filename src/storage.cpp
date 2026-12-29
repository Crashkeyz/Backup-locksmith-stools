#include "storage.h"
#include "board_pins.h"
#include "ui.h"
#include <FS.h>
#include <SD.h>

namespace {

constexpr const char* kNfcLogPath = "/keybench/nfc_log.txt";
constexpr const char* kCaptureDir = "/keybench/captures";
constexpr uint32_t kFreeCacheMs = 3000;
bool mounted = false;
uint64_t cachedFreeBytes = 0;
uint32_t freeCacheMs = 0;
bool freeCacheValid = false;

// totalBytes()/usedBytes() read the card's file table; cache the result briefly
// so turning the encoder does not wait on the SD card for every redraw.
void refreshFreeCache() {
  const uint32_t now = millis();
  if (freeCacheValid && (uint32_t)(now - freeCacheMs) < kFreeCacheMs) {
    return;
  }
  const uint64_t total = SD.totalBytes();
  const uint64_t used = SD.usedBytes();
  cachedFreeBytes = total > used ? total - used : 0;
  freeCacheMs = now;
  freeCacheValid = true;
}

void deselectSharedSpi() {
  pinMode(DISPLAY_CS, OUTPUT);
  digitalWrite(DISPLAY_CS, HIGH);
  pinMode(BOARD_CC1101_CS, OUTPUT);
  digitalWrite(BOARD_CC1101_CS, HIGH);
  pinMode(BOARD_SD_CS, OUTPUT);
  digitalWrite(BOARD_SD_CS, HIGH);
}

}  // namespace

bool storageBegin() {
  if (mounted) {
    return true;
  }
  deselectSharedSpi();
  delay(30);

  const uint32_t frequencies[] = {10000000UL, 4000000UL, 1000000UL};
  for (uint32_t freq : frequencies) {
    if (SD.begin(BOARD_SD_CS, tft.getSPIinstance(), freq)) {
      mounted = true;
      break;
    }
    SD.end();
    delay(60);
  }
  if (!mounted) {
    return false;
  }

  if (!SD.exists("/keybench")) {
    SD.mkdir("/keybench");
  }
  if (!SD.exists(kCaptureDir)) {
    SD.mkdir(kCaptureDir);
  }
  return true;
}

bool storageReady() {
  return mounted;
}

uint64_t storageFreeBytes() {
  if (!mounted) {
    return 0;
  }
  refreshFreeCache();
  return cachedFreeBytes;
}

bool storageLow() {
  return mounted && storageFreeBytes() < (50ULL * 1024ULL * 1024ULL);
}

bool storageFull() {
  return mounted && storageFreeBytes() < (2ULL * 1024ULL * 1024ULL);
}

bool storageAppendNfc(const char* line) {
  if (!mounted || storageFull()) {
    return false;
  }
  const bool isNew = !SD.exists(kNfcLogPath);
  File f = SD.open(kNfcLogPath, FILE_APPEND);
  if (!f) {
    return false;
  }
  if (isNew) {
    f.println("# keybench nfc log: t=uptime_s uid type atqa sak info");
  }
  f.println(line);
  f.close();
  return true;
}

int storageListCaptures(char names[][SAVED_NAME_LEN], int maxCount) {
  if (!mounted) {
    return 0;
  }
  int count = 0;
  File dir = SD.open(kCaptureDir);
  if (!dir) {
    return 0;
  }
  while (count < maxCount) {
    File entry = dir.openNextFile();
    if (!entry) {
      break;
    }
    if (!entry.isDirectory()) {
      const char* rawName = entry.name();
      const char* slash = strrchr(rawName, '/');
      const char* base = slash ? slash + 1 : rawName;
      const size_t len = strlen(base);
      if (len > 4 && len < SAVED_NAME_LEN && strcasecmp(base + len - 4, ".sig") == 0) {
        strncpy(names[count], base, SAVED_NAME_LEN - 1);
        names[count][SAVED_NAME_LEN - 1] = '\0';
        ++count;
      }
    }
    entry.close();
  }
  dir.close();
  return count;
}
