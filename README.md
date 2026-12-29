# Back Up Locksmiths Tools

Locksmith bench tool for the **LilyGo T-Embed CC1101** (ESP32-S3, 1.9" 320x170
ST7789, rotary encoder, onboard CC1101, onboard PN532, microSD).

The SD folder is still `/keybench`, so captures and card logs saved by earlier
builds keep working.

This is an original, self-contained firmware. It is not HaleHound and shares no
code with it.

## What it does

Home menu order (work tools first): Sub-GHz Remote, Find Frequency, Saved Signals,
NFC Card Check, Work Guide, Self-Test, Power, About.

| Menu | Function |
| --- | --- |
| Sub-GHz Remote | Opens the **band picker** first (10 presets with name + typical use, remembers the last band). Press a band to open the live RSSI screen. Press to arm, then press a remote near the antenna: raw OOK edge timings are captured (up to 1024 edges). From the result screen you can replay the burst 3 times, save to SD, or discard it. In the live screen, turn still cycles bands. |
| Find Frequency | Sweeps the 10 presets (about 3 s per pass). Press the customer's remote a few times; the screen shows the best band. Press to stop and see the top 3 candidates with peak and noise level. |
| Saved Signals | Browse `/keybench/captures/sig_NNN.sig`, replay (x3) or delete them. |
| NFC Card Check | Read-only ISO14443A identification with the onboard PN532: UID, ATQA, SAK, card type (MIFARE Classic 1K/4K, Mini, NTAG213/215/216, Ultralight, DESFire/ISO14443-4) and NDEF URL/Text payloads on NTAG/Ultralight cards. Each result is appended to `/keybench/nfc_log.txt`. |
| Work Guide | Three on-device pages with field steps: Garage / Gate remote, Car key fob, NFC door card. Turning or pressing flips pages. |
| Self-Test | Display, SD card (free space, yellow below 50 MB), ESP32 flash (free space in the 6.4 MB app partition), CC1101 (chip revision), PN532 (firmware version), encoder turn counter. |
| Power | Power off (with confirmation), Restart, and the battery voltage from the BQ25896 ADC (the charger chip samples it about once per second; the screen shows the latest value when it opens or redraws). The header shows `USB` or `battery`. |
| About | Version and usage notice. |

It contains **no** WiFi/BLE attacks, no credential capture, no card writing or
cloning, no rolling-code cracking and no jamming. The card reader never writes
to a card and never authenticates to MIFARE Classic sectors.

Use the RF capture/replay only on equipment you own or are authorised to test.

### Sub-GHz presets

| Band | Typical use |
| --- | --- |
| 315.00 MHz | Car / garage remotes (US) |
| 390.00 MHz | Garage doors (US) |
| 433.92 MHz | Gates, doors, fobs (EU/AU) |
| 868.30 MHz | Gates and fobs (EU) |
| 310.00 MHz | Garage doors and gates (US) |
| 303.875 MHz | Garage doors and gates (US) |
| 418.00 MHz | Older gates and alarms (UK) |
| 434.42 MHz | Somfy gates and blinds (EU) |
| 868.95 MHz | Gates and fobs (EU) |
| 915.00 MHz | ISM band (US/AU) |

- **Find Frequency** is a passive sweep. It keeps the lowest seen RSSI (noise
  floor) and the highest seen RSSI (peak) for each band. A band is reported when
  the peak is at least 12 dB above its noise floor and above -85 dBm. If the
  remote is pressed in every sweep of its band, its noise floor is raised too;
  pause between presses.
- **Replay** sends the saved edge list up to 3 times with a 20 ms gap. The total
  transmit time is capped at 2.5 s.
- **Rolling codes:** most car key fobs made after the 1990s and modern garage
  door openers (for example Security+ 2.0) use a different code for every press.
  A replayed capture from those remotes will not open the door. Programme a new
  remote or fob to the receiver instead. Replay works for fixed-code remotes
  (older garage doors, simple gates, some house and car alarms).

## Controls

- **Turn** the encoder: move the cursor / change band / change value.
- **Press** the encoder: select / open / confirm. In the live RF screen it arms
  a capture.
- **Hold** the encoder (0.65 s) or **press the side key**: back.

## Build

```sh
pio run -e tembed-cc1101                 # build
pio run -e tembed-cc1101 -t upload       # flash over USB-C
pio device monitor -b 115200             # serial log
```

PlatformIO `espressif32@6.13.0`, Arduino framework, board `T_Embed_PN532`
(board JSON in `boards/`). Libraries: TFT_eSPI, RadioLib, RotaryEncoder.

On first boot, or after the build, `scripts/copy_firmware.py` copies the flash
images to `flasher/`.

## Web flasher

`flasher/index.html` is a browser flasher page (Chrome or Edge on desktop). It
uses `manifest.json` and the four images in `flasher/`:

| Image | Offset |
| --- | --- |
| bootloader.bin | 0x0 |
| partitions.bin | 0x8000 |
| boot_app0.bin | 0xe000 |
| firmware.bin | 0x10000 |

Serve the `flasher/` folder over HTTPS or localhost, for example:

```sh
cd flasher && python3 -m http.server 8000
```

Then open `http://localhost:8000`, click **Connect & Flash**, and pick the
board's USB serial port.

## Power menu

- **Power off** asks for confirmation. It sets the battery-cut bit (BATFET_DIS,
  register 0x09 bit 5) on the BQ25896 charger (I2C 0x6B), then turns off the
  backlight and the switched 3.3 V rail. The BQ25896 cannot cut power while USB
  is connected, so the screen shows `USB is connected. Unplug USB first.` in
  that case.
- **Power on again**: press the PWR key (QON button on the board) or connect
  USB. There is no menu when the board is off.
- **Restart** power-cycles the ESP32 (and re-initialises all radios) without
  cutting battery power. It works on USB too.
- If the charger chip does not answer on I2C, Power off reports
  `BQ25896 charger chip not found.` and stays on.

## SD card layout (FAT32, optional)

```text
/keybench/
├── nfc_log.txt          Card identification log (one line per card)
└── captures/
    └── sig_001.sig      Saved RF captures (text: freq, idle level, edge timings)
```

The SD card is optional. All tools run without one; only saving is disabled.

### Storage space watch

- The home screen header and the NFC screen header show the free SD space, for
  example `SD 14.2G`. They show `SD LOW` below 50 MB, `SD FULL` below 2 MB, or
  `no SD`.
- Below 50 MB (yellow `LOW` on Self-Test): saving still works. Delete old
  signals in Saved Signals.
- Below 2 MB (red): new captures and NFC log lines are refused with
  `SD full. Delete old signals.` so a full card cannot corrupt a job.
- Self-Test shows the free ESP32 flash: `Flash PASS 5.8M`. This is the 6.4 MB
  app partition minus the running firmware (about 435 KB, under 7 %), so flash
  space is not the limit. The SD card holds the captures and logs.
- The SD free-space value is cached for 3 seconds, so turning the encoder does
  not wait on the SD card for each screen redraw.

## Hardware notes

- Pin map: `include/board_pins.h` (from LilyGo's T-Embed CC1101 examples).
- Display, SD card and CC1101 share one HSPI bus. TFT_eSPI uses SPI transactions
  (`SUPPORT_TRANSACTIONS`) so the three drivers can share the bus safely.
- The antenna switch is set from the frequency in software: below 350 MHz uses
  SW1/SW0 = 1/0, 350-500 MHz uses 1/1, above 500 MHz uses 0/1.
- The antennas on the board are removable. Without the Sub-GHz antenna, stay
  within 10-30 cm of the remote for capture and replay. Fit it for long
  driveways: replay transmits at +10 dBm (the CC1101 maximum) for the best
  range.
- CC1101 raw RX: 9.6 kbps, 270 kHz RX bandwidth, OOK, asynchronous serial mode
  on GDO0 (GPIO3). Capture starts on RSSI above the measured noise floor,
  records edge timestamps in an ISR, and trims the noise tail.
- CC1101 raw TX (replay): asynchronous serial mode, 100 kbps modulator
  oversampling (800 kHz), edge list driven on GDO0.
- PN532 on I2C (SDA 8, SCL 18, address 0x24, reset 45, IRQ 17). The driver in
  `src/nfc.cpp` speaks the PN532 I2C frame protocol directly.

## Project layout

```text
platformio.ini          build config, TFT_eSPI flags, web-flasher post script
boards/                 LilyGo T_Embed_PN532 board definition
include/                board_pins.h, ui.h, input.h, storage.h, nfc.h, rf.h, power.h
src/main.cpp            screens and app state machine
src/nfc.cpp             PN532 I2C driver, card identification, NDEF decode
src/rf.cpp              CC1101 driver, RSSI monitor, capture, replay, .sig files
src/storage.cpp         SD mount, NFC log, capture listing
src/power.cpp           BQ25896 charger status (USB/battery) and power-off command
src/ui.cpp              TFT_eSPI drawing helpers
src/input.cpp           encoder and button handling
scripts/                post-build copy of firmware images to flasher/
flasher/                index.html (ESP Web Tools) + manifest.json + images
```
