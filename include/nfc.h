#pragma once
#include <Arduino.h>

struct NfcCard {
  uint8_t uid[10];
  uint8_t uidLen;
  uint16_t atqa;
  uint8_t sak;
  char type[32];
  char note[120];
  bool ndef;
};

// Read-only ISO14443A card identification through the onboard PN532 (I2C, 0x24).
// The driver implements the PN532 I2C frame protocol directly so that the
// ATQA and SAK bytes from InListPassiveTarget are available for identification.
class NfcReader {
 public:
  bool begin();
  bool ready() const { return _ready; }
  uint32_t firmwareVersion() const { return _fw; }

  // Polls for one card. Returns true and fills `card` when a card answers.
  // Returns false when no card is present (bounded by the internal timeout).
  bool pollCard(NfcCard& card);

 private:
  bool _ready = false;
  uint32_t _fw = 0;

  bool isReady();
  bool waitReady(uint32_t timeoutMs);
  bool writeCommand(const uint8_t* cmd, uint8_t len);
  bool readAck();
  bool command(const uint8_t* cmd, uint8_t len, uint8_t* data, uint8_t* dataLen,
               uint16_t timeoutMs);
  bool exchange(const uint8_t* send, uint8_t len, uint8_t* resp, uint8_t* respLen);
  bool readNdef(char* out, size_t outSize);
};
