#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>

extern TFT_eSPI tft;

namespace ui {

constexpr int16_t W = 320;
constexpr int16_t H = 170;
constexpr int16_t HEADER_H = 22;
constexpr int16_t FOOTER_H = 18;

constexpr uint16_t COL_BG = 0x0841;
constexpr uint16_t COL_PANEL = 0x18E3;
constexpr uint16_t COL_ACCENT = 0xFD60;
constexpr uint16_t COL_TEXT = 0xFFFF;
constexpr uint16_t COL_MUTED = 0x8C71;
constexpr uint16_t COL_OK = 0x4FE9;
constexpr uint16_t COL_WARN = 0xFD20;
constexpr uint16_t COL_ERR = 0xF8A6;
constexpr uint16_t COL_SEL_BG = 0xFD60;
constexpr uint16_t COL_SEL_FG = 0x0000;

void begin();
void fillScreen(uint16_t color);
void header(const char* title, const char* right = nullptr);
void footer(const char* text);
void clearBody();

// align: 0 = left, 1 = centre, 2 = right. x is the anchor, y is the top of the text.
void text(int16_t x, int16_t y, const char* str, uint8_t font, uint16_t fg,
          uint16_t bg = COL_BG, uint8_t align = 0);

// Scrollable 5-row list. Caller keeps selected in range and computes `top`.
void menu(const char* title, const char* const* items, int count, int selected,
          int top, const char* foot, const char* right = nullptr);

}  // namespace ui
