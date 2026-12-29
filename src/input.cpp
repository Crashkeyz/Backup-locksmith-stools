#include "input.h"
#include "board_pins.h"
#include <RotaryEncoder.h>

namespace {

RotaryEncoder encoder(ENCODER_INA, ENCODER_INB, RotaryEncoder::LatchMode::TWO03);
int lastPosition = 0;

constexpr uint32_t DEBOUNCE_MS = 25;
constexpr uint32_t LONG_PRESS_MS = 650;

struct ButtonState {
  uint8_t pin = 0;
  bool stable = false;
  bool rawLast = false;
  uint32_t rawChangeMs = 0;
  uint32_t pressMs = 0;
  bool longFired = false;
};

ButtonState encButton;
ButtonState backButton;

// Returns 0 for no event, 1 for a short click (on release), 2 for one long press.
uint8_t pollButton(ButtonState& b, uint32_t now) {
  const bool raw = (digitalRead(b.pin) == LOW);
  if (raw != b.rawLast) {
    b.rawLast = raw;
    b.rawChangeMs = now;
  }
  if ((now - b.rawChangeMs) >= DEBOUNCE_MS && raw != b.stable) {
    b.stable = raw;
    if (b.stable) {
      b.pressMs = now;
      b.longFired = false;
    } else if (!b.longFired) {
      return 1;
    }
  }
  if (b.stable && !b.longFired && (now - b.pressMs) >= LONG_PRESS_MS) {
    b.longFired = true;
    return 2;
  }
  return 0;
}

void IRAM_ATTR encoderISR() {
  encoder.tick();
}

}  // namespace

void inputBegin() {
  pinMode(ENCODER_INA, INPUT_PULLUP);
  pinMode(ENCODER_INB, INPUT_PULLUP);
  pinMode(ENCODER_KEY, INPUT_PULLUP);
  pinMode(BOARD_USER_KEY, INPUT_PULLUP);

  encoder.setPosition(0);
  lastPosition = 0;
  attachInterrupt(digitalPinToInterrupt(ENCODER_INA), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENCODER_INB), encoderISR, CHANGE);

  const uint32_t now = millis();
  encButton.pin = ENCODER_KEY;
  encButton.rawLast = false;
  encButton.rawChangeMs = now;
  backButton.pin = BOARD_USER_KEY;
  backButton.rawLast = false;
  backButton.rawChangeMs = now;
}

InputEvents inputPoll() {
  InputEvents ev;

  const int pos = encoder.getPosition();
  int delta = pos - lastPosition;
  lastPosition = pos;
  if (delta > 4) delta = 4;
  if (delta < -4) delta = -4;
  ev.turn = static_cast<int8_t>(delta);

  const uint32_t now = millis();
  const uint8_t enc = pollButton(encButton, now);
  if (enc == 1) {
    ev.click = true;
  } else if (enc == 2) {
    ev.back = true;
  }

  const uint8_t side = pollButton(backButton, now);
  if (side == 1) {
    ev.back = true;
  }
  return ev;
}
