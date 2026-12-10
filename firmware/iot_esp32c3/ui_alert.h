// ui_alert.h — pola buzzer dan LED, semuanya non-blocking.
#pragma once
#include <Arduino.h>

class Alert {
public:
  void begin();         // panggil PALING AWAL di setup() supaya buzzer langsung diam
  void update();
  void keyBeep()     { play(30, 50, 1); }
  void commandSent() { play(60, 80, 2); }
  void mute();          // bungkam alarm fault sampai ada fault baru

private:
  void buzzer(bool on);
  void play(uint16_t onMs, uint16_t offMs, uint8_t count);
  void stop();
  void updateLed(bool fault, bool connected);

  bool sounding = false, alarm = false, wasFault = false, wasConnected = false;
  uint8_t left = 0;                 // sisa bip
  uint16_t onMs = 0, offMs = 0;
  uint32_t stepAt = 0, stepLen = 0; // langkah pola sekarang: mulai dan lamanya
  uint32_t seenTel = 0, beatAt = 0;
};

extern Alert alert;
