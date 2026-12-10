// uart_link.cpp — lihat uart_link.h
#include <math.h>
#include "uart_link.h"
#include "ui_alert.h"

UartLink uartLink;
Telemetry tel = {};
Params params = { false, 0, 0, 0, 0, NAN };

const char* stateName(uint8_t s) {
  static const char* const N[] = { "IDLE", "OPEN", "CLOSED", "FAULT" };
  return s < 4 ? N[s] : "?";
}

const char* faultName(uint8_t f) {
  static const char* const N[] = { "-", "OVP", "FEEDBACK", "UVLO", "OCP" };
  return f < 5 ? N[f] : "?";
}

// Pecah "a,b,c" menjadi angka. Mengembalikan jumlah angka, atau -1 kalau ada field
// kosong / bukan angka / jumlahnya lebih dari maxN.
static int parseFloats(const char* s, float* v, int maxN) {
  int n = 0;
  while (true) {
    if (n >= maxN) return -1;
    char* end;
    v[n] = strtof(s, &end);
    if (end == s || !isfinite(v[n])) return -1;
    n++;
    if (*end == '\0') return n;
    if (*end != ',') return -1;
    s = end + 1;
  }
}

static bool isIntInRange(float x, int hi) {
  return x >= 0 && x <= hi && x == floorf(x);
}

static bool parseTelemetry(const char* s, Telemetry& t) {
  float v[9];
  if (parseFloats(s, v, 9) != 9) return false;
  if (!isIntInRange(v[6], ST_FAULT) || !isIntInRange(v[7], 255) || !isIntInRange(v[8], 1)) return false;
  t = { v[0], v[1], v[2], v[3], v[4], v[5], (uint8_t)v[6], (uint8_t)v[7], v[8] != 0 };
  return true;
}

// RP2040 fw 1.1 mengirim 4 angka (kp,ki,kd,vref). Angka ke-5 (cal) bersifat opsional.
static bool parseParams(const char* s, Params& p) {
  float v[5];
  int n = parseFloats(s, v, 5);
  if (n != 4 && n != 5) return false;
  p = { true, v[0], v[1], v[2], v[3], n == 5 ? v[4] : NAN };
  return true;
}

void UartLink::begin() {
#if !SIMULATE
  Serial1.setRxBufferSize(1024);
  Serial1.begin(UART_BAUD, SERIAL_8N1, PIN_UART_RX, PIN_UART_TX);
#endif
}

bool UartLink::sendCommand(const char* cmd) {
  size_t n = strlen(cmd);
  if (n == 0 || n > CMD_MAX || strpbrk(cmd, "\r\n")) {
    Serial.println("!! perintah kosong atau terlalu panjang, tidak dikirim");
    return false;
  }
  Serial.printf(">> %s\n", cmd);
#if SIMULATE
  simCommand(cmd);
#else
  Serial1.write((const uint8_t*)cmd, n);
  Serial1.write('\n');
#endif
  if (!strcasecmp(cmd, "START") || !strcasecmp(cmd, "STOP")) alert.commandSent();
  return true;
}

void UartLink::handleLine(char* line) {
  if (!strncmp(line, "T,", 2)) {
#if DEBUG_ECHO
    Serial.printf("<< %s\n", line);
#endif
    Telemetry t;
    if (!parseTelemetry(line + 2, t)) { nErr++; return; }
    tel = t;
    nTel++;
    lastTelMs = millis();
    if (!linkUp) {
      linkUp = true;
      Serial.println("-- RP2040 terhubung");
      sendCommand("GET");   // hanya meminta parameter; jangan pernah START/DUTY/SET di sini
    }
    return;
  }

  Serial.printf("<< %s\n", line);   // P, OK, ERR, FAULT, BOOT, WARN, ...
  if (!strncmp(line, "P,", 2)) {
    Params p;
    if (parseParams(line + 2, p)) params = p;
    else nErr++;
  }
  // Minta nilai yang sekarang aktif, supaya OLED tidak menampilkan setpoint/gain lama
  if (!strncmp(line, "OK SET", 6) || !strncmp(line, "OK PID", 6)) sendCommand("GET");
}

void UartLink::update() {
#if SIMULATE
  simUpdate();
#else
  while (Serial1.available()) {
    char c = (char)Serial1.read();
    waitBytes++;
    if (c == '\r') continue;
    if (c == '\n') {
      buf[len] = '\0';
      if (len && !discarding) handleLine(buf);
      len = 0;
      discarding = false;
    } else if (len < LINE_MAX_RX) {
      buf[len++] = c;
    } else {
      discarding = true;
    }
  }
#endif

  if (linkUp && millis() - lastTelMs > LINK_TIMEOUT_MS) {
    linkUp = false;
    Serial.println("-- RP2040 TIDAK TERHUBUNG (tidak ada telemetri)");
  }

  // Selama belum tersambung, laporkan apakah ada byte yang masuk ke GPIO6
  if (millis() - waitPrintMs >= WAIT_PRINT_MS) {
    if (!linkUp) Serial.printf("-- menunggu RP2040, %lu byte masuk dalam %d detik terakhir\n",
                               (unsigned long)waitBytes, WAIT_PRINT_MS / 1000);
    waitPrintMs = millis();
    waitBytes = 0;
  }
}

#if SIMULATE
// ---------- RP2040 palsu ----------
// Menghasilkan baris teks yang sama formatnya, lalu diproses handleLine() seperti data asli.
static struct {
  uint8_t state = ST_IDLE, fault = F_NONE;
  float vref = 24, ramp = 0, vout = 11.6f, duty = 0;
  float kp = 0.002f, ki = 3, kd = 0;
} sim;

void UartLink::simOut(const char* fmt, ...) {
  char s[LINE_MAX_RX + 1];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s, sizeof(s), fmt, ap);
  va_end(ap);
  handleLine(s);
}

void UartLink::simFault(uint8_t f) {
  sim.fault = f;
  sim.state = f ? ST_FAULT : ST_IDLE;
}

void UartLink::simCommand(const char* cmd) {
  float a, b, c;
  if (!strcasecmp(cmd, "STOP")) {
    if (sim.state != ST_FAULT) sim.state = ST_IDLE;
    simOut("OK STOP");
  } else if (!strcasecmp(cmd, "START")) {
    if (sim.state == ST_FAULT) { simOut("ERR fault aktif, kirim CLR dulu"); return; }
    if (sim.state != ST_CLOSED) sim.ramp = sim.vout;
    sim.state = ST_CLOSED;
    simOut("OK START");
  } else if (!strcasecmp(cmd, "CLR")) {
    if (sim.state == ST_FAULT) simFault(F_NONE);
    simOut("OK CLR");
  } else if (!strcasecmp(cmd, "GET")) {
    simOut("P,%.6f,%.3f,%.6f,%.2f", sim.kp, sim.ki, sim.kd, sim.vref);
  } else if (!strncasecmp(cmd, "SET ", 4) && sscanf(cmd + 4, "%f", &a) == 1) {
    sim.vref = fminf(fmaxf(a, 0), 28);
    simOut("OK SET %.2f", sim.vref);
  } else if (!strncasecmp(cmd, "DUTY ", 5) && sscanf(cmd + 5, "%f", &a) == 1) {
    if (sim.state == ST_FAULT) { simOut("ERR fault aktif, kirim CLR dulu"); return; }
    sim.duty = fminf(fmaxf(a, 0), 0.5f);
    sim.state = ST_OPEN;
    simOut("OK DUTY %.3f", sim.duty);
  } else if (!strncasecmp(cmd, "PID ", 4) && sscanf(cmd + 4, "%f %f %f", &a, &b, &c) == 3) {
    sim.kp = a; sim.ki = b; sim.kd = c;
    simOut("OK PID %.6f %.3f %.6f", a, b, c);
  } else {
    simOut("ERR perintah tidak dikenal di simulasi: %s", cmd);
  }
}

void UartLink::simUpdate() {
  static uint32_t lastMs = 0;
  if (!simOn || millis() - lastMs < 100) return;
  lastMs = millis();

  const float vin = 12.0f;
  float target = vin - 0.4f;
  if (sim.state == ST_CLOSED) {
    sim.ramp = fminf(sim.ramp + 1.0f, sim.vref);   // soft-start 10 V/detik
    target = sim.ramp;
    sim.duty = fminf(fmaxf(1 - vin / fmaxf(target, vin), 0), 0.65f);
  } else if (sim.state == ST_OPEN) {
    target = vin / (1 - sim.duty);
  } else {
    sim.duty = 0;
  }
  sim.vout += (target - sim.vout) * 0.6f;

  const float v = sim.vout + (float)((int)(rand() % 101) - 50) / 1000.0f;   // derau +-50 mV
  const float i = (sim.state == ST_OPEN || sim.state == ST_CLOSED) ? v * v / 220.0f / 0.9f / vin : 0.053f;
  simOut("T,%.2f,%.2f,%.2f,%.3f,%.2f,%.3f,%u,%u,0", sim.state == ST_CLOSED ? sim.ramp : sim.vref,
         v, vin, i, vin * i, sim.duty, (unsigned)sim.state, (unsigned)sim.fault);
}
#endif
