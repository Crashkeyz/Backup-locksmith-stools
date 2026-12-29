#include "nfc.h"
#include "board_pins.h"
#include <Wire.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint8_t kPn532Addr = 0x24;
constexpr uint8_t kMaxData = 60;

const char* const kUriPrefix[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:",
    "ftp://anonymous:anonymous@", "ftp://ftp.", "ftps://", "sftp://", "smb://",
    "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:", "rtsp://",
    "urn:", "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://",
    "btgoep://", "tcpobex://", "irdaobex://", "file://", "urn:epc:id:",
    "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:"};

void appendStr(char* out, size_t outSize, const char* s) {
  const size_t used = strlen(out);
  if (used + 1 >= outSize) {
    return;
  }
  strncat(out, s, outSize - used - 1);
}

void appendChars(char* out, size_t outSize, const char* s, size_t n) {
  size_t used = strlen(out);
  for (size_t i = 0; i < n && used + 1 < outSize; ++i) {
    const char c = s[i];
    if (c >= 0x20 && c < 0x7F) {
      out[used++] = c;
    }
  }
  out[used] = '\0';
}

const char* classifySak(uint8_t sak) {
  switch (sak) {
    case 0x08: return "MIFARE Classic 1K";
    case 0x18: return "MIFARE Classic 4K";
    case 0x09: return "MIFARE Mini";
    case 0x00: return "Ultralight / NTAG";
    case 0x20: return "DESFire / ISO14443-4";
    case 0x28: return "SmartMX / ISO14443-4";
    default: return "ISO14443A card";
  }
}

// Decodes the first records of an NDEF message (URI and Text are the common cases).
bool decodeNdefMessage(const uint8_t* m, size_t len, char* out, size_t outSize) {
  out[0] = '\0';
  size_t pos = 0;
  int records = 0;

  while (pos + 2 <= len && records < 3) {
    const uint8_t hdr = m[pos++];
    const bool shortRecord = (hdr & 0x10) != 0;
    const bool hasId = (hdr & 0x08) != 0;
    const uint8_t tnf = hdr & 0x07;
    const uint8_t typeLen = m[pos++];

    uint32_t payloadLen = 0;
    if (shortRecord) {
      if (pos >= len) break;
      payloadLen = m[pos++];
    } else {
      if (pos + 4 > len) break;
      payloadLen = ((uint32_t)m[pos] << 24) | ((uint32_t)m[pos + 1] << 16) |
                   ((uint32_t)m[pos + 2] << 8) | m[pos + 3];
      pos += 4;
    }
    uint8_t idLen = 0;
    if (hasId) {
      if (pos >= len) break;
      idLen = m[pos++];
    }
    if (pos + typeLen + idLen > len) break;
    const uint8_t* type = m + pos;
    pos += typeLen + idLen;
    if (payloadLen > len - pos) payloadLen = len - pos;
    const uint8_t* payload = m + pos;
    pos += payloadLen;

    if (records > 0) appendStr(out, outSize, " | ");
    ++records;

    if (tnf == 0x01 && typeLen == 1 && type[0] == 'U' && payloadLen >= 1) {
      appendStr(out, outSize, "URL: ");
      const uint8_t code = payload[0];
      if (code < (sizeof(kUriPrefix) / sizeof(kUriPrefix[0]))) {
        appendStr(out, outSize, kUriPrefix[code]);
      }
      appendChars(out, outSize, (const char*)(payload + 1), payloadLen - 1);
    } else if (tnf == 0x01 && typeLen == 1 && type[0] == 'T' && payloadLen >= 1) {
      const uint8_t langLen = payload[0] & 0x3F;
      appendStr(out, outSize, "Text: ");
      if ((size_t)1 + langLen <= payloadLen) {
        appendChars(out, outSize, (const char*)(payload + 1 + langLen),
                    payloadLen - 1 - langLen);
      }
    } else {
      char tmp[40];
      snprintf(tmp, sizeof(tmp), "NDEF record (TNF %u)", (unsigned)tnf);
      appendStr(out, outSize, tmp);
    }

    if (hdr & 0x40) break;  // message end flag
  }
  return records > 0;
}

}  // namespace

bool NfcReader::isReady() {
  uint8_t rdy = 0;
  const size_t got = Wire.requestFrom((uint8_t)kPn532Addr, (size_t)1);
  if (got == 1 && Wire.available()) {
    rdy = (uint8_t)Wire.read();
  }
  while (Wire.available()) Wire.read();
  return rdy == 0x01;
}

bool NfcReader::waitReady(uint32_t timeoutMs) {
  const uint32_t start = millis();
  while ((uint32_t)(millis() - start) <= timeoutMs) {
    if (isReady()) {
      return true;
    }
    delay(1);
  }
  return false;
}

bool NfcReader::writeCommand(const uint8_t* cmd, uint8_t len) {
  uint8_t pkt[8 + 48];
  if (len > 48) {
    return false;
  }
  const uint8_t flen = len + 1;  // TFI + command bytes
  pkt[0] = 0x00;                 // preamble
  pkt[1] = 0x00;                 // start code 1
  pkt[2] = 0xFF;                 // start code 2
  pkt[3] = flen;
  pkt[4] = (uint8_t)(~flen + 1);
  pkt[5] = 0xD4;  // host to PN532
  uint8_t sum = 0xD4;
  for (uint8_t i = 0; i < len; ++i) {
    pkt[6 + i] = cmd[i];
    sum += cmd[i];
  }
  pkt[6 + len] = (uint8_t)(~sum + 1);
  pkt[7 + len] = 0x00;  // postamble

  Wire.beginTransmission(kPn532Addr);
  Wire.write(pkt, (size_t)(8 + len));
  return Wire.endTransmission() == 0;
}

bool NfcReader::readAck() {
  uint8_t buf[7];
  const size_t got = Wire.requestFrom((uint8_t)kPn532Addr, (size_t)sizeof(buf));
  size_t n = 0;
  while (Wire.available() && n < sizeof(buf)) {
    buf[n++] = (uint8_t)Wire.read();
  }
  if (got != sizeof(buf) || n != sizeof(buf) || buf[0] != 0x01) {
    return false;
  }
  static const uint8_t kAck[6] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
  return memcmp(buf + 1, kAck, sizeof(kAck)) == 0;
}

bool NfcReader::command(const uint8_t* cmd, uint8_t len, uint8_t* data, uint8_t* dataLen,
                        uint16_t timeoutMs) {
  if (dataLen != nullptr) {
    *dataLen = 0;
  }
  if (!_ready) {
    return false;
  }
  if (!writeCommand(cmd, len)) {
    return false;
  }
  delay(1);
  if (!waitReady(timeoutMs)) {
    return false;
  }
  if (!readAck()) {
    return false;
  }
  delay(1);
  if (!waitReady(timeoutMs)) {
    return false;
  }

  // Read the response header first: status byte, 00 00 FF, LEN, LCS, TFI, response code.
  uint8_t head[8];
  size_t got = Wire.requestFrom((uint8_t)kPn532Addr, (size_t)sizeof(head));
  size_t n = 0;
  while (Wire.available() && n < sizeof(head)) {
    head[n++] = (uint8_t)Wire.read();
  }
  while (Wire.available()) Wire.read();
  if (got != sizeof(head) || n != sizeof(head) || head[0] != 0x01) {
    return false;
  }
  if (head[1] != 0x00 || head[2] != 0x00 || head[3] != 0xFF) {
    return false;
  }
  const uint8_t flen = head[4];
  if (((flen + head[5]) & 0xFF) != 0 || flen < 3) {
    return false;
  }
  const uint8_t dlen = flen - 2;
  if (dlen > kMaxData || head[6] != 0xD5 || head[7] != (uint8_t)(cmd[0] + 1)) {
    return false;
  }

  // Read the whole frame: status + 00 00 FF LEN LCS TFI CODE DATA... DCS 00.
  const size_t want = (size_t)10 + dlen;
  uint8_t buf[10 + kMaxData];
  got = Wire.requestFrom((uint8_t)kPn532Addr, (uint16_t)want);
  n = 0;
  while (Wire.available() && n < want) {
    buf[n++] = (uint8_t)Wire.read();
  }
  while (Wire.available()) Wire.read();
  if (got != want || n != want || buf[0] != 0x01) {
    return false;
  }
  uint8_t sum = 0;
  for (size_t i = 6; i < 8 + dlen; ++i) {
    sum += buf[i];
  }
  sum += buf[8 + dlen];  // data checksum
  if (sum != 0) {
    return false;
  }
  if (data != nullptr && dataLen != nullptr) {
    memcpy(data, buf + 8, dlen);
    *dataLen = dlen;
  }
  return true;
}

bool NfcReader::begin() {
  _ready = false;
  _fw = 0;

  pinMode(BOARD_PN532_RST, OUTPUT);
  digitalWrite(BOARD_PN532_RST, HIGH);
  pinMode(BOARD_PN532_IRQ, INPUT_PULLUP);

  Wire.begin(BOARD_I2C_SDA, BOARD_I2C_SCL);
  Wire.setClock(100000);
  Wire.setTimeOut(50);

  // Hardware reset (datasheet Figure 48).
  digitalWrite(BOARD_PN532_RST, LOW);
  delay(2);
  digitalWrite(BOARD_PN532_RST, HIGH);
  delay(20);

  // A first dummy write lets the PN532 wake up on I2C.
  _ready = true;

  // SAMConfiguration: normal mode, 1 s timeout, IRQ enabled. Retry for wakeup.
  const uint8_t sam[] = {0x14, 0x01, 0x14, 0x01};
  uint8_t data[32];
  uint8_t dlen = 0;
  bool samOk = false;
  for (int attempt = 0; attempt < 3 && !samOk; ++attempt) {
    samOk = command(sam, sizeof(sam), data, &dlen, 400);
    if (!samOk) {
      delay(30);
    }
  }
  if (!samOk) {
    _ready = false;
    return false;
  }

  const uint8_t getFw[] = {0x02};
  dlen = 0;
  if (!command(getFw, sizeof(getFw), data, &dlen, 300) || dlen < 4) {
    _ready = false;
    return false;
  }
  _fw = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];

  // Two passive activation retries keep InListPassiveTarget short when no card is present.
  const uint8_t rfConfig[] = {0x32, 0x05, 0xFF, 0x01, 0x02};
  dlen = 0;
  command(rfConfig, sizeof(rfConfig), data, &dlen, 250);
  return true;
}

bool NfcReader::exchange(const uint8_t* send, uint8_t len, uint8_t* resp, uint8_t* respLen) {
  uint8_t cmd[2 + 16];
  if (len > 16) {
    return false;
  }
  cmd[0] = 0x40;  // InDataExchange
  cmd[1] = 0x01;  // target 1
  memcpy(cmd + 2, send, len);
  return command(cmd, (uint8_t)(len + 2), resp, respLen, 250);
}

bool NfcReader::readNdef(char* out, size_t outSize) {
  uint8_t mem[144];
  size_t got = 0;

  // User memory starts at page 4. READ returns 16 bytes (4 pages) per call.
  for (uint8_t page = 4; page < 40 && got + 16 <= sizeof(mem); page += 4) {
    uint8_t readCmd[2] = {0x30, page};
    uint8_t r[24];
    uint8_t rl = 0;
    if (!exchange(readCmd, sizeof(readCmd), r, &rl) || rl < 17 || r[0] != 0x00) {
      break;
    }
    memcpy(mem + got, r + 1, 16);
    got += 16;
  }

  out[0] = '\0';
  if (got == 0) {
    snprintf(out, outSize, "No NDEF data");
    return false;
  }

  // Walk the TLV blocks and decode the NDEF TLV (type 0x03).
  size_t pos = 0;
  while (pos < got) {
    const uint8_t type = mem[pos++];
    if (type == 0x00) continue;
    if (type == 0xFE) break;
    if (pos >= got) break;
    size_t len = mem[pos++];
    if (len == 0xFF) {
      if (pos + 2 > got) break;
      len = ((size_t)mem[pos] << 8) | mem[pos + 1];
      pos += 2;
    }
    if (type == 0x03) {
      if (len > got - pos) len = got - pos;
      if (decodeNdefMessage(mem + pos, len, out, outSize)) {
        return true;
      }
      break;
    }
    if (len > got - pos) break;
    pos += len;
  }

  snprintf(out, outSize, "No NDEF data");
  return false;
}

bool NfcReader::pollCard(NfcCard& card) {
  memset(&card, 0, sizeof(card));
  if (!_ready) {
    return false;
  }

  const uint8_t cmd[] = {0x4A, 0x01, 0x00};  // InListPassiveTarget, 1 target, 106 kbps type A
  uint8_t data[kMaxData];
  uint8_t dlen = 0;
  if (!command(cmd, sizeof(cmd), data, &dlen, 150) || dlen < 6) {
    return false;
  }
  if (data[0] == 0) {
    return false;  // no target found
  }
  const uint8_t uidLen = data[5];
  if (uidLen == 0 || uidLen > sizeof(card.uid) || (size_t)(6 + uidLen) > dlen) {
    return false;
  }

  card.atqa = ((uint16_t)data[2] << 8) | data[3];
  card.sak = data[4];
  card.uidLen = uidLen;
  memcpy(card.uid, data + 6, uidLen);
  snprintf(card.type, sizeof(card.type), "%s", classifySak(card.sak));

  if (card.sak == 0x00) {
    // Ultralight / NTAG family: refine the name with GET_VERSION, then read NDEF.
    uint8_t gv[] = {0x60};
    uint8_t r[32];
    uint8_t rl = 0;
    if (exchange(gv, sizeof(gv), r, &rl) && rl >= 9 && r[0] == 0x00) {
      const uint8_t product = r[3];
      const uint8_t storage = r[7];
      if (product == 0x04) {
        const char* name = "NTAG21x";
        if (storage == 0x0F) name = "NTAG213";
        else if (storage == 0x11) name = "NTAG215";
        else if (storage == 0x13) name = "NTAG216";
        snprintf(card.type, sizeof(card.type), "%s", name);
      } else if (product == 0x03 && storage == 0x0B) {
        snprintf(card.type, sizeof(card.type), "Ultralight EV1");
      }
    }
    card.ndef = readNdef(card.note, sizeof(card.note));
  } else {
    snprintf(card.note, sizeof(card.note), "Read-only ID (data not read)");
  }
  return true;
}
