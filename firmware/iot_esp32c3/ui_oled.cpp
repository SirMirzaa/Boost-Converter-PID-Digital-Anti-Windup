// ui_oled.cpp — lihat ui_oled.h. Font 6x8 = 21 kolom, ukuran 2 = 10 kolom.
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "ui_oled.h"
#include "config.h"
#include "uart_link.h"

OledUi oled;
UiState ui = { PG_MAIN, false, 24.0f, false };
NetInfo net = {};

static Adafruit_SSD1306 d(128, 64, &Wire, -1, 400000UL, 400000UL);

static bool probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

// Teks rata kanan di baris y
static void textRight(int16_t y, const char* s) {
  d.setCursor(128 - 6 * (int)strlen(s), y);
  d.print(s);
}

bool OledUi::begin() {
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  Wire.setClock(400000);
  uint8_t addr = probe(0x3C) ? 0x3C : probe(0x3D) ? 0x3D : 0;
  if (!addr || !d.begin(SSD1306_SWITCHCAPVCC, addr, true, false)) return false;
  d.setTextWrap(false);
  ok = true;
  d.clearDisplay();
  drawBoot();
  d.display();
  return true;
}

// Simpan data grafik dan nilai saat fault setiap ada baris T baru
void OledUi::collect() {
  if (uartLink.connected()) everConnected = true;
  if (uartLink.telCount() == seenTel) return;
  seenTel = uartLink.telCount();

  if (!ui.graphPaused) {
    hist[head] = tel.vout;
    head = (head + 1) % 128;
    if (count < 128) count++;
  }
  const bool fault = tel.fault != F_NONE;
  if (fault && !wasFault) { faultVout = tel.vout; faultVin = tel.vin; }
  wasFault = fault;
}

void OledUi::header(const char* title) {
  d.setCursor(0, 0);
  d.print(title);
#if SIMULATE
  d.setCursor(80, 0);
  d.print("SIM");
#endif
  char s[8];
  snprintf(s, sizeof(s), "%d/%d", ui.page + 1, PG_COUNT);
  textRight(0, s);
  d.drawFastHLine(0, 9, 128, SSD1306_WHITE);
}

void OledUi::drawMain() {
  d.setCursor(0, 0);
  d.print(stateName(tel.state));
#if SIMULATE
  d.setCursor(80, 0);
  d.print("SIM");
#endif
  for (int i = 0; i < 4; i++) d.fillRect(112 + i * 4, 6 - i * 2, 3, 2 + i * 2, SSD1306_WHITE);   // ikon WiFi
  if (!net.up) {
    d.drawLine(112, 0, 126, 7, SSD1306_INVERSE);
    d.drawLine(112, 7, 126, 0, SSD1306_INVERSE);
  }
  d.setTextSize(2);
  d.setCursor(22, 15);
  d.printf("%5.2f V", tel.vout);
  d.setTextSize(1);
  d.setCursor(0, 38);
  d.printf("Vref %.2fV", tel.vref);
  char s[12];
  snprintf(s, sizeof(s), "D %.1f%%", tel.duty * 100);
  textRight(38, s);
  d.drawRect(0, 52, 128, 12, SSD1306_WHITE);
  d.fillRect(2, 54, (int)(constrain(tel.duty, 0.0f, 1.0f) * 124), 8, SSD1306_WHITE);
}

void OledUi::drawPower() {
  header("DAYA INPUT");
  d.setTextSize(2);
  d.setCursor(0, 14); d.printf("Vin %5.2fV", tel.vin);
  d.setCursor(0, 31); d.printf("Iin %5.3fA", tel.iin);
  d.setCursor(0, 48); d.printf("Pin %5.2fW", tel.pin);
  d.setTextSize(1);
}

void OledUi::drawGraph() {
  header(ui.graphPaused ? "GRAFIK JEDA" : "GRAFIK VOUT");
  if (!count) return;

  float lo = tel.vref, hi = tel.vref;
  for (int i = 0; i < count; i++) { lo = min(lo, hist[i]); hi = max(hi, hist[i]); }
  if (hi - lo < 1.0f) { float mid = (hi + lo) / 2; lo = mid - 0.5f; hi = mid + 0.5f; }

  d.setCursor(0, 11);
  d.printf("%.2fV", tel.vout);
  char s[20];
  snprintf(s, sizeof(s), "%.1f..%.1f", lo, hi);
  textRight(11, s);

  const int top = 21, bottom = 63;
  auto yOf = [&](float v) { return bottom - (int)lroundf((v - lo) / (hi - lo) * (bottom - top)); };
  for (int x = 0; x < 128; x += 6) d.drawFastHLine(x, yOf(tel.vref), 3, SSD1306_WHITE);

  const int start = (head + 128 - count) % 128, x0 = 128 - count;   // data terbaru di kanan
  int py = yOf(hist[start]);
  for (int i = 0; i < count; i++) {
    int y = yOf(hist[(start + i) % 128]);
    d.drawLine(x0 + (i ? i - 1 : 0), py, x0 + i, y, SSD1306_WHITE);
    py = y;
  }
}

void OledUi::drawSetpoint() {
  header("SETPOINT");
  d.setTextSize(2);
  d.setCursor(22, 22);
  d.printf("%5.2f V", ui.editing ? ui.editVref : setpoint());
  d.setTextSize(1);
  if (ui.editing) {
    if ((millis() / 400) % 2) { d.setCursor(52, 43); d.print("EDIT"); }
    d.setCursor(0, 56); d.print(isRunning() ? "SEL=kirim  lama=STOP" : "SEL=kirim  lama=batal");
  } else {
    d.setCursor(0, 56); d.print("SEL = ubah Vref");
  }
}

void OledUi::drawPid() {
  header("PID");
  if (params.valid) {
    d.setCursor(0, 16); d.printf("Kp  %.6f", params.kp);
    d.setCursor(0, 28); d.printf("Ki  %.3f", params.ki);
    d.setCursor(0, 40); d.printf("Kd  %.6f", params.kd);
  } else {
    d.setCursor(0, 28); d.print("menunggu parameter...");
  }
  d.setCursor(0, 54);
  d.printf("Output  %s", tel.sat ? "JENUH" : "normal");
}

void OledUi::drawNet() {
  header("JARINGAN");
  d.setCursor(0, 13); d.printf("SSID %s", net.up ? net.ssid : "-");
  d.setCursor(0, 23); d.printf("IP   %s", net.up ? net.ip : "WiFi mati");
  d.setCursor(0, 33); d.printf("Klien    %u", net.clients);
  d.setCursor(0, 43); d.printf("RP2040   %s", uartLink.connected() ? "OK" : "PUTUS");
  d.setCursor(0, 53); d.printf("Error    %lu", (unsigned long)uartLink.parseErrors());
}

void OledUi::drawFault() {
  d.fillRect(0, 0, 128, 64, SSD1306_WHITE);
  d.setTextColor(SSD1306_BLACK);
  char s[24];
  snprintf(s, sizeof(s), "!! FAULT: %s !!", faultName(tel.fault));
  d.setCursor((128 - 6 * (int)strlen(s)) / 2, 4);
  d.print(s);
  d.setTextSize(2);
  d.setCursor(2, 18); d.printf("Vo %5.2fV", faultVout);
  d.setCursor(2, 35); d.printf("Vi %5.2fV", faultVin);
  d.setTextSize(1);
  d.setCursor(2, 55); d.print("SELECT = hapus fault");
  d.setTextColor(SSD1306_WHITE);
}

void OledUi::drawLost() {
  d.setTextSize(2);
  d.setCursor(28, 2); d.print("RP2040");
  d.setTextSize(1);
  d.setCursor(19, 24); d.print("TIDAK TERHUBUNG");
  d.setCursor(0, 44);
  d.printf("Putus sejak %lu detik", (unsigned long)((millis() - uartLink.lastRxMs()) / 1000));
}

void OledUi::drawBoot() {
  d.setTextColor(SSD1306_WHITE);
  d.setTextSize(2);
  d.setCursor(10, 12); d.print("BOOST PID");
  d.setTextSize(1);
  d.setCursor(7, 44); d.print("menunggu RP2040...");
}

void OledUi::update() {
  collect();
  if (!ok || millis() - lastDraw < OLED_REFRESH_MS) return;
  lastDraw = millis();

  d.clearDisplay();
  d.setTextColor(SSD1306_WHITE);
  d.setTextSize(1);
  if (!uartLink.connected()) {
    if (everConnected) drawLost(); else drawBoot();
  } else if (tel.fault != F_NONE) {
    drawFault();
  } else {
    switch (ui.page) {
      case PG_POWER:    drawPower(); break;
      case PG_GRAPH:    drawGraph(); break;
      case PG_SETPOINT: drawSetpoint(); break;
      case PG_PID:      drawPid(); break;
      case PG_NET:      drawNet(); break;
      default:          drawMain(); break;
    }
  }
  d.display();
}
