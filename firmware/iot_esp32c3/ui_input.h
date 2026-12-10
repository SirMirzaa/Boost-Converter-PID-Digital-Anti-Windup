// ui_input.h — tombol UP/DOWN/SELECT: debounce, tekan singkat dan tekan lama.
#pragma once
#include <Arduino.h>

enum InputEvent : uint8_t {
  EV_NONE,
  EV_UP, EV_DOWN,       // saat ditekan
  EV_SELECT_PRESS,      // saat SELECT mulai ditekan (belum tahu singkat atau lama)
  EV_SELECT_SHORT,      // dilepas sebelum BTN_SHORT_MS
  EV_SELECT_LONG        // sudah ditahan BTN_LONG_MS, tidak menunggu dilepas
};

class Input {
public:
  void begin();
  void update();
  InputEvent next();    // ambil satu event, EV_NONE kalau kosong

private:
  struct Button {
    uint8_t pin;
    InputEvent onPress;
    bool raw, pressed, longSent;
    uint32_t rawAt, pressedAt;
  };
  Button btn[3];
  InputEvent queue[8];
  uint8_t qHead = 0, qCount = 0;

  void push(InputEvent e);
};

extern Input input;
