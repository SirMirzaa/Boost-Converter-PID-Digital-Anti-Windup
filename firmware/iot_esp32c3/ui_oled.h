// ui_oled.h — tampilan OLED SSD1306 128x64. Isi halaman ditentukan ui.page (state.h).
#pragma once
#include <Arduino.h>
#include "state.h"

class OledUi {
public:
  bool begin();      // false kalau OLED tidak terdeteksi; program lain tetap berjalan
  void update();

private:
  bool ok = false, everConnected = false, wasFault = false;
  uint32_t lastDraw = 0, seenTel = 0;
  float faultVout = 0, faultVin = 0;   // nilai saat fault pertama terlihat
  float hist[128];
  uint8_t head = 0, count = 0;

  void collect();
  void header(const char* title);
  void drawMain();
  void drawPower();
  void drawGraph();
  void drawSetpoint();
  void drawPid();
  void drawNet();
  void drawFault();
  void drawLost();
  void drawBoot();
};

extern OledUi oled;
