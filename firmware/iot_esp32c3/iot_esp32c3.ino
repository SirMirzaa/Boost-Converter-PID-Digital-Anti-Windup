// iot_esp32c3.ino — firmware board IoT (ESP32-C3 Super Mini), pasangan boost_pid_rp2040.
// TAHAP 3: jembatan UART, OLED, tombol, buzzer, LED. Belum ada WiFi.
//
// Board   : "ESP32C3 Dev Module", USB CDC On Boot: Enabled
// Core    : esp32 by Espressif 3.3.10
// Library : Adafruit SSD1306 2.5.17, Adafruit GFX 1.12.6, Adafruit BusIO 1.17.4
//
// Serial Monitor: 115200, akhiran baris "New Line".
//   >> perintah ke RP2040    << balasan dari RP2040    -- status link    T: hasil parse
//
// Perintah lokal untuk uji tampilan (tidak dikirim ke RP2040):
//   #1 .. #6   pilih halaman OLED      #beep      bip tombol
//   #edit      tampilan edit Vref      #jeda      jeda/lanjut grafik
//   #mute      bungkam alarm fault
// Hanya saat SIMULATE 1:
//   #fault n   paksa fault 1..4 (0 = hapus)       #link 0/1  link putus/sambung

#include "config.h"
#include "state.h"
#include "uart_link.h"
#include "ui_alert.h"
#include "ui_oled.h"
#include "ui_input.h"

#if !ARDUINO_USB_CDC_ON_BOOT
#error "Pilih Tools > USB CDC On Boot > Enabled"
#endif

static void localCommand(const char* s) {
  if (s[0] >= '1' && s[0] < '1' + PG_COUNT && !s[1]) ui.page = s[0] - '1';
  else if (!strcasecmp(s, "beep")) alert.keyBeep();
  else if (!strcasecmp(s, "mute")) alert.mute();
  else if (!strcasecmp(s, "jeda")) ui.graphPaused = !ui.graphPaused;
  else if (!strcasecmp(s, "edit")) { ui.page = PG_SETPOINT; ui.editing = !ui.editing; ui.editVref = tel.vref; }
#if SIMULATE
  else if (!strncasecmp(s, "fault ", 6)) uartLink.simFault(constrain(atoi(s + 6), 0, 4));
  else if (!strncasecmp(s, "link ", 5)) uartLink.simLink(atoi(s + 5) != 0);
#endif
  else Serial.println("!! perintah lokal tidak dikenal");
}

// Ketikan dikumpulkan dulu per baris. RP2040 menganggap jeda 100 ms sebagai akhir perintah,
// jadi kalau diteruskan per karakter, "SET 24" yang diketik pelan bisa terbaca "SET 2".
// Kalau Serial Monitor diset "No Line Ending", baris dianggap selesai setelah USB_IDLE_MS.
static void bridgeUpdate() {
  static char buf[CMD_MAX + 1];
  static size_t n = 0;
  static bool tooLong = false;
  static uint32_t lastAt = 0;

  bool done = n && millis() - lastAt >= USB_IDLE_MS && !Serial.available();
  while (!done && Serial.available()) {
    char c = (char)Serial.read();
    lastAt = millis();
    if (c == 13 || c == 10) done = true;   // CR atau LF
    else if (n < CMD_MAX) buf[n++] = c;
    else tooLong = true;
  }
  if (!done) return;

  buf[n] = 0;
  if (tooLong) Serial.println("!! perintah terlalu panjang, tidak dikirim");
  else if (buf[0] == '#') localCommand(buf + 1);
  else if (n) uartLink.sendCommand(buf);
  n = 0;
  tooLong = false;
}

static bool faultShown() { return uartLink.connected() && tel.fault != F_NONE; }

static void selectShort() {
  switch (ui.page) {
    case PG_GRAPH:
      ui.graphPaused = !ui.graphPaused;
      break;
    case PG_SETPOINT:
      if (ui.editing) {
        char cmd[16];
        snprintf(cmd, sizeof(cmd), "SET %.1f", ui.editVref);
        uartLink.sendCommand(cmd);
        ui.editing = false;
      } else {
        ui.editVref = constrain(roundf(setpoint() / VREF_EDIT_STEP) * VREF_EDIT_STEP, VREF_EDIT_MIN, VREF_EDIT_MAX);
        ui.editing = true;
      }
      break;
  }
}

static void upDown(int dir) {   // +1 = UP, -1 = DOWN
  if (ui.editing) ui.editVref = constrain(ui.editVref + dir * VREF_EDIT_STEP, VREF_EDIT_MIN, VREF_EDIT_MAX);
  else ui.page = (ui.page + PG_COUNT - dir) % PG_COUNT;   // DOWN = halaman berikutnya
}

static void handleEvents() {
  // Keadaan saat SELECT mulai ditekan. Kalau berubah selagi ditahan (mis. converter baru saja
  // berhenti, atau fault baru muncul), tekanan itu tidak boleh menjadi START atau CLR.
  static bool startAllowed = false, faultAtPress = false;

  const bool blocked = !uartLink.connected() || faultShown();   // layar khusus sedang tampil
  if (blocked) ui.editing = false;

  for (InputEvent e; (e = input.next()) != EV_NONE;) {
    switch (e) {
      case EV_UP:
      case EV_DOWN:
        alert.keyBeep();
        if (!blocked) upDown(e == EV_UP ? 1 : -1);
        break;

      case EV_SELECT_PRESS:
        faultAtPress = faultShown();
        startAllowed = !blocked && tel.state == ST_IDLE && ui.page == PG_MAIN;
        alert.mute();
        alert.keyBeep();
        break;

      case EV_SELECT_SHORT:
        if (faultShown()) { if (faultAtPress) uartLink.sendCommand("CLR"); }
        else if (!blocked && !faultAtPress) selectShort();
        break;

      case EV_SELECT_LONG:
        // STOP paling utama: dari halaman mana pun, juga saat telemetri terputus
        if (isRunning()) { uartLink.sendCommand("STOP"); ui.editing = false; }
        else if (ui.editing) { ui.editing = false; alert.keyBeep(); }
        else if (startAllowed && !blocked && tel.state == ST_IDLE) uartLink.sendCommand("START");
        break;

      default: break;
    }
  }
}

static void printTelemetry() {
  static uint32_t lastMs = 0, lastCount = 0;
  if (millis() - lastMs < TEL_PRINT_MS) return;
  lastMs = millis();
  if (uartLink.telCount() == lastCount) return;   // tidak ada data baru
  lastCount = uartLink.telCount();

  Serial.printf("T: %s fault=%s Vref=%.2fV Vout=%.2fV Vin=%.2fV Iin=%.3fA Pin=%.2fW D=%.1f%% sat=%d err=%lu\n",
                stateName(tel.state), faultName(tel.fault), tel.vref, tel.vout, tel.vin, tel.iin,
                tel.pin, tel.duty * 100.0f, tel.sat, (unsigned long)uartLink.parseErrors());
}

void setup() {
  alert.begin();              // paling awal: buzzer langsung dimatikan
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);   // USB tidak dibaca PC: buang teks debug, jangan menahan loop()
  input.begin();
  uartLink.begin();
  const bool oledOk = oled.begin();

  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);
  Serial.println("iot_esp32c3 tahap 3: UART, OLED, tombol, buzzer. Menunggu RP2040...");
  if (!oledOk) Serial.println("!! OLED tidak terdeteksi di 0x3C maupun 0x3D");
#if SIMULATE
  Serial.println("!! MODE SIMULASI: data palsu, perintah tidak sampai ke RP2040");
#endif
}

void loop() {
  uartLink.update();
  bridgeUpdate();
  input.update();
  handleEvents();
  alert.update();
  oled.update();
  printTelemetry();
}
