#pragma once
#include <Arduino.h>

struct InputEvents {
  int8_t turn = 0;  // encoder detents since the last poll (+ clockwise, - counter-clockwise)
  bool click = false;
  bool back = false;  // encoder long press or the side user key
};

void inputBegin();
InputEvents inputPoll();
