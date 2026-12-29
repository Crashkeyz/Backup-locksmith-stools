#pragma once
#include <Arduino.h>

constexpr int SAVED_NAME_LEN = 24;

// Mounts the SD card and creates /keybench and /keybench/captures.
bool storageBegin();
bool storageReady();

// Free space on the mounted SD card in bytes; 0 when no card is mounted.
// The value is cached for 3 s so screen redraws stay smooth.
uint64_t storageFreeBytes();
// True when free space is below 50 MB (warning) or below 2 MB (stop new writes).
bool storageLow();
bool storageFull();

// Appends one line to /keybench/nfc_log.txt. Returns false when no card is mounted.
bool storageAppendNfc(const char* line);

// Fills `names` with the .sig files in /keybench/captures. Returns the number found.
int storageListCaptures(char names[][SAVED_NAME_LEN], int maxCount);
