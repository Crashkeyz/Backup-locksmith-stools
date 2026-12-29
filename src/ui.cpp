#include "ui.h"
#include "board_pins.h"

TFT_eSPI tft;

namespace ui {

void begin() {
  pinMode(DISPLAY_BL, OUTPUT);
  digitalWrite(DISPLAY_BL, LOW);
  tft.init();
  tft.setRotation(3);
  tft.fillScreen(COL_BG);
  digitalWrite(DISPLAY_BL, HIGH);
}

void fillScreen(uint16_t color) {
  tft.fillScreen(color);
}

void header(const char* title, const char* right) {
  tft.fillRect(0, 0, W, HEADER_H, COL_PANEL);
  tft.fillRect(0, HEADER_H - 2, W, 2, COL_ACCENT);
  tft.setTextFont(2);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(COL_ACCENT, COL_PANEL);
  tft.drawString(title, 8, 3);
  if (right != nullptr) {
    tft.setTextFont(1);
    tft.setTextDatum(TR_DATUM);
    tft.setTextColor(COL_MUTED, COL_PANEL);
    tft.drawString(right, W - 8, 8);
  }
}

void footer(const char* text) {
  tft.fillRect(0, H - FOOTER_H, W, FOOTER_H, COL_PANEL);
  tft.setTextFont(1);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(COL_MUTED, COL_PANEL);
  tft.drawString(text, W / 2, H - FOOTER_H / 2);
}

void clearBody() {
  tft.fillRect(0, HEADER_H, W, H - HEADER_H - FOOTER_H, COL_BG);
}

void text(int16_t x, int16_t y, const char* str, uint8_t font, uint16_t fg,
          uint16_t bg, uint8_t align) {
  tft.setTextFont(font);
  tft.setTextDatum(align == 1 ? TC_DATUM : (align == 2 ? TR_DATUM : TL_DATUM));
  tft.setTextColor(fg, bg);
  tft.drawString(str, x, y);
}

void menu(const char* title, const char* const* items, int count, int selected,
          int top, const char* foot, const char* right) {
  clearBody();
  header(title, right);
  footer(foot);

  constexpr int ROWS = 5;
  constexpr int16_t X = 8;
  constexpr int16_t WIDTH = W - 16;
  constexpr int16_t ROW_H = 24;
  constexpr int16_t Y0 = HEADER_H + 4;

  for (int i = 0; i < ROWS && (top + i) < count; ++i) {
    const int idx = top + i;
    const int16_t y = Y0 + i * ROW_H;
    const bool sel = (idx == selected);
    const uint16_t bg = sel ? COL_ACCENT : COL_BG;
    const uint16_t fg = sel ? COL_SEL_FG : COL_TEXT;
    if (sel) {
      tft.fillRoundRect(X, y, WIDTH, ROW_H - 2, 4, bg);
    }
    text(X + 10, y + 2, items[idx], 2, fg, bg);
  }
}

}  // namespace ui
