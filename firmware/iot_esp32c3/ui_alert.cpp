// ui_alert.cpp — lihat ui_alert.h
#include "ui_alert.h"
#include "config.h"
#include "state.h"
#include "uart_link.h"

Alert alert;

void Alert::buzzer(bool on) {
  sounding = on;
#if !BUZZER_ENABLED
  on = false;
#endif
#if BUZZER_PASSIVE
  ledcWrite(PIN_BUZZER, on ? 512 : (BUZZER_ACTIVE_LOW ? 1023 : 0));
#else
  digitalWrite(PIN_BUZZER, on != (bool)BUZZER_ACTIVE_LOW ? HIGH : LOW);
#endif
}

void Alert::begin() {
#if BUZZER_PASSIVE
  ledcAttach(PIN_BUZZER, BUZZER_FREQ_HZ, 10);
#else
  pinMode(PIN_BUZZER, OUTPUT);
#endif
  buzzer(false);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
}

void Alert::stop() {
  buzzer(false);
  left = 0;
  stepLen = 0;
}

void Alert::play(uint16_t on, uint16_t off, uint8_t count) {
  if (alarm) return;   // alarm fault lebih penting
  stop();
  onMs = on; offMs = off; left = count;
}

void Alert::mute() {
  if (alarm) { alarm = false; stop(); }
}

void Alert::updateLed(bool fault, bool connected) {
  const uint32_t now = millis();
  bool on;
  if (fault)           on = (now / 100) % 2;   // 5 Hz
  else if (!connected) on = (now / 500) % 2;   // 1 Hz
  else {
    if (uartLink.telCount() != seenTel) { seenTel = uartLink.telCount(); beatAt = now; }
    const bool beat = now - beatAt < 30;
    on = net.up ? !beat : beat;
  }
  digitalWrite(PIN_LED, on ? HIGH : LOW);
}

void Alert::update() {
  const bool connected = uartLink.connected();
  const bool fault = connected && tel.fault != F_NONE;   // saat link putus, data fault sudah basi

  if (fault && !wasFault) { stop(); alarm = true; }
  if (!fault && alarm)    { alarm = false; stop(); }
  if (!connected && wasConnected) play(500, 0, 1);
  wasFault = fault;
  wasConnected = connected;

  if (millis() - stepAt >= stepLen) {
    if (sounding) {
      buzzer(false);
      stepAt = millis(); stepLen = offMs;
    } else if (left || alarm) {
      if (left) left--;
      else onMs = offMs = 200;   // alarm berulang
      buzzer(true);
      stepAt = millis(); stepLen = onMs;
    }
  }
  updateLed(fault, connected);
}
