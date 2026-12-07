// boost_pid_rp2040.ino — Boost converter 12 V → 24 V, PID digital + anti-windup
// Board  : Waveshare RP2040-Zero (board daya BOOST_CONV)
// Core   : arduino-pico (Earle Philhower), Board "Waveshare RP2040 Zero"
//
// Pembagian kerja:
//   CORE 1 (control.h) : ADC Vout, PID 10 kHz + anti-windup, PWM 300 kHz, OVP & feedback putus
//   CORE 0 (file ini)  : perintah UART dari ESP32-C3 / USB, INA226, telemetri 10 Hz, UVLO, OCP, watchdog
//
// Protokol (lihat DASHBOARD_IOT.md bagian 3):
//   keluar : T,vref,vout,vin,iin,pin,duty,state,fault,sat   (10 Hz)
//            P,kp,ki,kd,vref   (balasan GET)    OK ... / ERR ... / FAULT ... / BOOT ...
//   masuk  : STOP | START | SET v | DUTY d | PID kp ki kd | CAL v | CLR | GET | INFO | ADC
//
// URUTAN UJI PERTAMA (jangan dilompati):
//   1. Tanpa MOSFET terpasang / tanpa Vin: cek BOOT dan telemetri di Serial Monitor USB.
//   2. Vin 12 V, BEBAN TERPASANG, multimeter di output. Kirim CAL <angka multimeter> saat IDLE.
//   3. DUTY 0.10 → cek Vout naik sedikit dan gelombang gate di osiloskop. STOP.
//   4. SET 15 lalu START. Kalau stabil, naikkan ke 24 V.

#include <Wire.h>
#include <EEPROM.h>
#include <hardware/watchdog.h>
#include "config.h"
#include "ina226.h"
#include "control.h"

#define FW_VERSION "1.1"
#define USB_TEL_DIV 10   // telemetri ke USB tiap 10 laporan = 1 Hz (ke ESP32 tetap 10 Hz)

// ---------- Kalibrasi di flash ----------
struct Saved { uint32_t magic; float cal; };
static const uint32_t SAVE_MAGIC = 0xB0057C01;
static float savedCal = 1.0f;

// ---------- Status core 0 ----------
static bool inaOk = false;
static uint8_t inaErrors = 0;
static float vin = 0, iin = 0;
static Report last = { VREF_DEFAULT, 0, 0, 1.0f, 0, ST_IDLE, F_NONE, 0 };
static uint8_t uvloCnt = 0, ocpCnt = 0;

static const char* FAULT_NAMES[] = { "-", "OVP", "FEEDBACK", "UVLO", "OCP" };

// Kirim satu baris ke ESP32 dan (kalau tersambung) ke USB
static void out(const char* s) {
  Serial1.println(s);
  if (Serial) Serial.println(s);
}

static void outf(const char* fmt, ...) {
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  out(buf);
}

static void post(CmdType t, float a = 0, float b = 0, float c = 0) {
  Cmd cmd = { t, a, b, c };
  if (!queue_try_add(&qCmd, &cmd)) out("ERR antrean perintah penuh");
}

static bool bootWdt = false;

// Info board; dicetak saat boot dan saat perintah INFO
static void printInfo() {
  outf("BOOT boost_pid fw=%s ina226=%s clk=%luMHz pwm=%dkHz top=%u cal=%.4f reset=%s",
       FW_VERSION, inaOk ? "OK" : "FAIL", clock_get_hz(clk_sys) / 1000000UL, PWM_FREQ_HZ / 1000,
       pwmTopValue(), savedCal, bootWdt ? "watchdog" : "normal");
  if (!inaOk) out("WARN INA226 tidak terdeteksi: Vin/Iin = 0, UVLO dan OCP nonaktif");
}

static bool running() { return last.state == ST_OPEN || last.state == ST_CLOSED; }

// ---------- Perintah ----------
static bool parseNum(const char* s, float& v) {
  if (!s) return false;
  char* end;
  v = strtof(s, &end);
  return end != s && *end == '\0' && isfinite(v) && v >= 0;
}

static bool uvloBlocks() {
  if (inaOk && vin < UVLO_V) {
    outf("ERR Vin %.2f V di bawah %.1f V, converter tidak dinyalakan", vin, UVLO_V);
    return true;
  }
  return false;
}

static void handleLine(char* line) {
  char* cmd = strtok(line, " \t");
  if (!cmd) return;
  char* a1 = strtok(nullptr, " \t");
  char* a2 = strtok(nullptr, " \t");
  char* a3 = strtok(nullptr, " \t");
  float a, b, c;

  if      (!strcasecmp(cmd, "STOP"))  post(C_STOP);      // STOP selalu diterima, tanpa syarat
  else if (!strcasecmp(cmd, "START")) { if (!uvloBlocks()) post(C_START); }
  else if (!strcasecmp(cmd, "CLR"))   post(C_CLR);
  else if (!strcasecmp(cmd, "GET"))   post(C_GET);
  else if (!strcasecmp(cmd, "INFO"))  printInfo();
  else if (!strcasecmp(cmd, "ADC")) {   // diagnosis: apa yang benar-benar dilihat pin GP26
    float pin = last.raw * ADC_VREF / 4095.0f;
    outf("ADC GP26 raw=%.0f/4095 pin=%.3f V -> vout=%.2f V (pembagi x%.1f, cal %.4f)",
         last.raw, pin, last.vout, (R_TOP + R_BOT) / R_BOT, last.cal);
    if (last.raw > 4000) out("WARN ADC mentok di atas: pin GP26 menerima >= 3.3 V. Cek R4 10k ke GND!");
  }
  else if (!strcasecmp(cmd, "SET")  && parseNum(a1, a)) post(C_SET, a);
  else if (!strcasecmp(cmd, "DUTY") && parseNum(a1, a)) { if (!uvloBlocks()) post(C_DUTY, a); }
  else if (!strcasecmp(cmd, "CAL")  && parseNum(a1, a)) post(C_CAL, a);
  else if (!strcasecmp(cmd, "PID")  && parseNum(a1, a) && parseNum(a2, b) && parseNum(a3, c)) post(C_PID, a, b, c);
  else outf("ERR perintah tidak dikenal atau angkanya salah: %s", cmd);
}

// Satu baris diakhiri Enter (\n atau \r). Kalau Serial Monitor diset "No Line Ending",
// perintah tetap diproses setelah 100 ms tanpa karakter baru.
static void pollLine(Stream& s, char* buf, size_t& n, size_t cap, uint32_t& lastAt) {
  while (s.available()) {
    char ch = (char)s.read();
    lastAt = millis();
    if (ch == '\n' || ch == '\r') {
      buf[n] = '\0';
      if (n) handleLine(buf);
      n = 0;
    } else if (n < cap - 1) {
      buf[n++] = ch;
    }
  }
  if (n && millis() - lastAt > 100) {
    buf[n] = '\0';
    handleLine(buf);
    n = 0;
  }
}

// ---------- Balasan dari core 1 ----------
static void printReply(const Reply& r) {
  switch (r.type) {
    case R_OK_STOP:   out("OK STOP"); break;
    case R_OK_START:  out("OK START"); break;
    case R_OK_SET:    outf("OK SET %.2f", r.v[0]); break;
    case R_OK_DUTY:   outf("OK DUTY %.3f", r.v[0]); break;
    case R_OK_PID:    outf("OK PID %.6f %.3f %.6f", r.v[0], r.v[1], r.v[2]); break;
    case R_OK_CAL:    outf("OK CAL faktor %.4f", r.v[0]); break;
    case R_OK_CLR:    out("OK CLR"); break;
    case R_PARAMS:    outf("P,%.6f,%.3f,%.6f,%.2f", r.v[0], r.v[1], r.v[2], r.v[3]); break;
    case R_ERR_FAULT: out("ERR fault aktif, kirim CLR dulu"); break;
    case R_ERR_CAL:
      outf("ERR CAL hanya saat IDLE, Vout > 2 V, dan koreksi maks 30%% (Vout terbaca %.2f V)", r.v[0]);
      break;
    case R_FAULT_EVENT: {
      int f = (int)r.v[0];
      outf("FAULT %s vout=%.2f vin=%.2f iin=%.3f", (f >= 1 && f <= 4) ? FAULT_NAMES[f] : "?", r.v[1], vin, iin);
      break;
    }
  }
}

// ---------- INA226: UVLO & OCP ----------
static void pollIna() {
  static uint32_t lastMs = 0;
  if (millis() - lastMs < INA_PERIOD_MS) return;
  lastMs = millis();
  if (!inaOk) return;

  float v, i;
  if (!ina226Read(v, i)) {
    if (++inaErrors >= 5) {
      inaOk = false;
      out("WARN INA226 tidak terbaca, UVLO dan OCP nonaktif");
    }
    return;
  }
  inaErrors = 0;
  vin = v;
  iin = i;

  if (running()) {
    uvloCnt = (vin < UVLO_V) ? uvloCnt + 1 : 0;
    ocpCnt = (iin > OCP_A) ? ocpCnt + 1 : 0;
    if (uvloCnt >= INA_TRIP_READS) { post(C_FAULT, F_UVLO); uvloCnt = 0; }
    else if (ocpCnt >= INA_TRIP_READS) { post(C_FAULT, F_OCP); ocpCnt = 0; }
  } else {
    uvloCnt = ocpCnt = 0;
  }
}

static void saveCalIfChanged() {
  if (last.state != ST_IDLE || fabsf(last.cal - savedCal) < 1e-6f) return;
  Saved s = { SAVE_MAGIC, last.cal };
  EEPROM.put(0, s);
  rp2040.wdt_reset();       // hapus sektor flash bisa sampai ±400 ms
  EEPROM.commit();          // menghentikan core 1 sementara; aman karena PWM mati (IDLE)
  rp2040.wdt_reset();
  savedCal = last.cal;
  out("OK CAL tersimpan di flash");
}

// ---------- Setup & loop core 0 ----------
void setup() {
  Serial.begin(115200);   // USB, untuk debug
  bootWdt = watchdog_caused_reboot();
  // Tunggu Serial Monitor maks 1,5 s supaya baris BOOT terlihat. PWM belum aktif di sini.
  while (!Serial && millis() < 1500) delay(10);
  Serial1.setTX(PIN_UART_TX);
  Serial1.setRX(PIN_UART_RX);
  Serial1.begin(115200);

  queue_init(&qCmd, sizeof(Cmd), 16);
  queue_init(&qReply, sizeof(Reply), 16);
  queue_init(&qReport, sizeof(Report), 4);

  EEPROM.begin(64);
  Saved s;
  EEPROM.get(0, s);
  if (s.magic == SAVE_MAGIC && isfinite(s.cal) && s.cal > 0.7f && s.cal < 1.3f) savedCal = s.cal;
  initCal = savedCal;

  Wire.setSDA(PIN_SDA);
  Wire.setSCL(PIN_SCL);
  Wire.begin();
  Wire.setClock(400000);
  inaOk = ina226Begin();

  core0Ready = true;                         // core 1 mulai di sini
  uint32_t t0 = millis();
  while (ctrlHeartbeat == 0 && millis() - t0 < 100) delay(1);

  printInfo();

  rp2040.wdt_begin(WDT_MS);
}

void loop() {
  static char buf1[64], buf0[64];
  static size_t n1 = 0, n0 = 0;
  static uint32_t at1 = 0, at0 = 0;
  pollLine(Serial1, buf1, n1, sizeof(buf1), at1);   // dari ESP32-C3
  pollLine(Serial, buf0, n0, sizeof(buf0), at0);    // dari Serial Monitor USB

  pollIna();

  Reply r;
  while (queue_try_remove(&qReply, &r)) printReply(r);

  Report rep;
  while (queue_try_remove(&qReport, &rep)) {
    last = rep;
    // ESP32 dapat 10 Hz; Serial Monitor USB cukup 1 Hz supaya balasan perintah mudah dibaca
    static uint8_t usbDiv = 0;
    char t[96];
    snprintf(t, sizeof(t), "T,%.2f,%.2f,%.2f,%.3f,%.2f,%.3f,%u,%u,%u",
             rep.vref, rep.vout, vin, iin, vin * iin, rep.duty, rep.state, rep.fault, rep.sat);
    Serial1.println(t);
    if (Serial && ++usbDiv >= USB_TEL_DIV) { usbDiv = 0; Serial.println(t); }
    saveCalIfChanged();
  }

  // Watchdog hanya diberi makan kalau core 1 masih berjalan (heartbeat naik)
  static uint32_t hbSeen = 0, hbAt = 0;
  if (ctrlHeartbeat != hbSeen) { hbSeen = ctrlHeartbeat; hbAt = millis(); }
  if (millis() - hbAt < 100) rp2040.wdt_reset();
}

// ---------- Core 1 ----------
void setup1() {
  while (!core0Ready) tight_loop_contents();
  controlBegin();
}

void loop1() {
  controlLoop();
}
