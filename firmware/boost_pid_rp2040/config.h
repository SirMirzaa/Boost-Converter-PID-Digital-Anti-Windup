// config.h — semua angka yang bergantung pada hardware ada di sini.
// Sumber: PCB BOOST_CONV (routingan, 30 Nov 2026) dan data/PLANNING.md (spek MT3608, 12 V → 24 V).
#pragma once
#include <Arduino.h>

// ---------- Pin RP2040-Zero ----------
#define PIN_PWM       14    // → R8 680 Ω → IR2113 LIN (pull-down R9 47 k). HIGH = MOSFET ON
#define PIN_VFB       26    // ADC0, pembagi R3 100 k / R4 10 k + C11 1 nF
#define ADC_CH_VFB    0
#define PIN_SDA       4     // I2C0 ke modul INA226 (J3)
#define PIN_SCL       5
#define PIN_UART_TX   12    // UART0 TX → RX ESP32-C3 (J5 pin 3, net RP_TX_C3_RX)
#define PIN_UART_RX   13    // UART0 RX ← TX ESP32-C3 (J5 pin 4, net RP_RX_C3_TX)

// ---------- Frekuensi ----------
#define PWM_FREQ_HZ   300000   // 300 kHz (induktor CD54 22 µH)
#define CTRL_FREQ_HZ  10000    // loop PID 10 kHz, Ts = 100 µs
#define TEL_PERIOD_MS 100      // telemetri 10 Hz
#define CTRL_TS       (1.0f / CTRL_FREQ_HZ)

// ---------- Pengukuran Vout ----------
#define R_TOP         100000.0f
#define R_BOT         10000.0f
#define ADC_VREF      3.3f     // referensi ADC = 3V3 board. Selisihnya dikoreksi dengan perintah CAL
#define ADC_OVERSAMPLE 4

// ---------- Modul INA226 (arus & tegangan input) ----------
#define INA226_ADDR   0x40     // A0 = A1 = GND (bawaan modul)
#define SHUNT_OHM     0.100f   // shunt R100 bawaan modul → batas baca ±0,82 A

// ---------- Setpoint & batas (dicek di sini, apa pun yang dikirim dashboard) ----------
#define VREF_DEFAULT     24.0f
#define VREF_MAX         28.0f
#define DUTY_MAX_PID     0.65f   // data/PLANNING.md bagian 3
#define DUTY_MAX_MANUAL  0.50f   // mode open-loop lebih ketat
#define SOFTSTART_VPS    10.0f   // kecepatan naik referensi saat START (V/detik)

// ---------- Proteksi ----------
#define OVP_V         30.0f    // Vout > 30 V → fault, PWM dikunci mati
#define OVP_SAMPLES   3        //   harus terlihat 3 sampel berturut-turut (0,3 ms) agar tidak terpicu derau
#define FB_LOST_V     1.0f     // Vout < 1 V saat jalan → pembagi feedback putus
#define FB_LOST_SAMPLES 20     //   2 ms berturut-turut
#define UVLO_V        10.5f    // IR2113 butuh VCC ≥ 10 V; VCC diambil dari Vin
#define OCP_A         0.80f    // batas arus input (shunt R100 jenuh di 0,82 A)
#define INA_PERIOD_MS 20
#define INA_TRIP_READS 3       // UVLO / OCP harus terbaca 3 kali berturut-turut
#define WDT_MS        500      // watchdog: reset kalau macet > 0,5 s

// ---------- PID awal (bisa diubah lewat perintah PID) ----------
#define KP_DEFAULT    0.002f   // duty per volt
#define KI_DEFAULT    3.0f     // duty per volt·detik
#define KD_DEFAULT    0.0f     // duty·detik per volt
#define D_FILTER_N    10000.0f // filter derivatif (rad/s)

// ---------- State & kode fault (sama dengan dashboard) ----------
enum State : uint8_t { ST_IDLE = 0, ST_OPEN = 1, ST_CLOSED = 2, ST_FAULT = 3 };
enum Fault : uint8_t { F_NONE = 0, F_OVP = 1, F_FB_LOST = 2, F_UVLO = 3, F_OCP = 4 };
