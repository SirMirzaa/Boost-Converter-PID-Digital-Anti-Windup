// ui_input.cpp — lihat ui_input.h
#include "ui_input.h"
#include "config.h"

Input input;

void Input::begin() {
  static const uint8_t PINS[3] = { PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_SELECT };
  static const InputEvent EVENTS[3] = { EV_UP, EV_DOWN, EV_SELECT_PRESS };
  for (int i = 0; i < 3; i++) {
    pinMode(PINS[i], INPUT_PULLUP);
    delayMicroseconds(50);   // beri waktu pull-up menaikkan pin sebelum dibaca
    const bool down = digitalRead(PINS[i]) == LOW;
    // Tombol yang sudah tertahan saat boot diabaikan sampai dilepas
    btn[i] = { PINS[i], EVENTS[i], down, down, true, millis(), millis() - BTN_LONG_MS };
  }
}

void Input::push(InputEvent e) {
  if (qCount < 8) queue[(qHead + qCount++) % 8] = e;
}

InputEvent Input::next() {
  if (!qCount) return EV_NONE;
  InputEvent e = queue[qHead];
  qHead = (qHead + 1) % 8;
  qCount--;
  return e;
}

void Input::update() {
  const uint32_t now = millis();
  for (Button& b : btn) {
    const bool down = digitalRead(b.pin) == LOW;
    if (down != b.raw) { b.raw = down; b.rawAt = now; }
    if (b.raw != b.pressed && now - b.rawAt >= BTN_DEBOUNCE_MS) {
      b.pressed = b.raw;
      if (b.pressed) {
        b.pressedAt = b.rawAt;
        b.longSent = false;
        push(b.onPress);
      } else if (b.pin == PIN_BTN_SELECT && !b.longSent && b.rawAt - b.pressedAt < BTN_SHORT_MS) {
        push(EV_SELECT_SHORT);
      }
    }
    if (b.pin == PIN_BTN_SELECT && b.pressed && b.raw && !b.longSent && now - b.pressedAt >= BTN_LONG_MS) {
      b.longSent = true;
      push(EV_SELECT_LONG);
    }
  }
}
