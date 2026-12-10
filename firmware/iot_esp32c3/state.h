// state.h — data bersama antar modul. Kode state dan fault sama dengan config.h milik RP2040.
#pragma once
#include <Arduino.h>

enum BoostState : uint8_t { ST_IDLE = 0, ST_OPEN = 1, ST_CLOSED = 2, ST_FAULT = 3 };
enum BoostFault : uint8_t { F_NONE = 0, F_OVP = 1, F_FB_LOST = 2, F_UVLO = 3, F_OCP = 4 };

struct Telemetry {
  float vref;      // V. Saat soft-start isinya referensi yang sedang naik, bukan setpoint akhir
  float vout;      // V
  float vin;       // V
  float iin;       // A
  float pin;       // W
  float duty;      // 0..1
  uint8_t state;   // BoostState
  uint8_t fault;   // BoostFault
  bool sat;        // output PID jenuh
};

struct Params {
  bool valid;      // false sampai baris P pertama diterima
  float kp, ki, kd;
  float vref;      // setpoint sebenarnya
  float cal;       // NAN kalau RP2040 tidak mengirimnya (firmware 1.1 belum mengirim)
};

extern Telemetry tel;
extern Params params;

// Setpoint sebenarnya. Dari baris P, karena vref telemetri ikut naik saat soft-start.
inline float setpoint() { return params.valid ? params.vref : tel.vref; }
inline bool isRunning() { return tel.state == ST_OPEN || tel.state == ST_CLOSED; }

const char* stateName(uint8_t s);
const char* faultName(uint8_t f);

// ---------- Status tampilan ----------
enum Page : uint8_t { PG_MAIN, PG_POWER, PG_GRAPH, PG_SETPOINT, PG_PID, PG_NET, PG_COUNT };

struct UiState {
  uint8_t page;       // Page
  bool editing;       // mode edit Vref
  float editVref;     // V, dipakai saat editing
  bool graphPaused;
};

struct NetInfo {      // diisi di tahap 4
  bool up;
  char ssid[33];
  char ip[16];
  uint8_t clients;
};

extern UiState ui;
extern NetInfo net;
