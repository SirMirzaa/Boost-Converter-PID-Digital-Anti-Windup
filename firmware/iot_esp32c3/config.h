// config.h — pin dan konstanta board IoT (ESP32-C3 Super Mini).
#pragma once

// ---------- Pin UART ke RP2040 (J5) ----------
#define PIN_UART_RX   6      // J5 pin 3, dari TX RP2040 (GP12)
#define PIN_UART_TX   7      // J5 pin 4, ke RX RP2040 (GP13)
#define UART_BAUD     115200

// ---------- Link ----------
#define LINE_MAX_RX       128    // panjang maksimal baris dari RP2040
#define CMD_MAX           63     // buffer perintah RP2040 64 byte termasuk '\0'
#define LINK_TIMEOUT_MS   1000   // tanpa baris T selama ini = link putus

#define WAIT_PRINT_MS     3000   // jarak laporan "menunggu" saat link putus

// ---------- Debug di Serial Monitor USB ----------
#define DEBUG_ECHO        0      // 1 = tampilkan juga baris T mentah (10 baris per detik)
#define USB_IDLE_MS       500    // ketikan tanpa Enter dikirim setelah jeda ini
#define TEL_PRINT_MS      500    // jarak cetak hasil parse telemetri

// ---------- Simulasi ----------
// 1 = telemetri palsu, UART ke RP2040 TIDAK dipakai (perintah STOP pun tidak sampai ke board daya).
// WAJIB 0 sebelum dipakai dengan board daya.
#define SIMULATE          0

// ---------- OLED SSD1306 128x64 ----------
#define PIN_OLED_SDA      8
#define PIN_OLED_SCL      9
#define OLED_REFRESH_MS   200

// ---------- Tombol (ke GND, INPUT_PULLUP) ----------
#define PIN_BTN_UP        0
#define PIN_BTN_DOWN      1
#define PIN_BTN_SELECT    3
#define BTN_DEBOUNCE_MS   30
#define BTN_SHORT_MS      600    // dilepas sebelum ini = tekan singkat
#define BTN_LONG_MS       800    // ditahan selama ini = tekan lama

// ---------- Edit Vref lewat tombol ----------
#define VREF_EDIT_MIN     12.0f
#define VREF_EDIT_MAX     28.0f
#define VREF_EDIT_STEP    0.5f

// ---------- Buzzer & LED ----------
#define PIN_BUZZER        4
#define PIN_LED           10
#define BUZZER_ENABLED    1      // 0 = buzzer dimatikan (GPIO4 tetap di level diam), LED tetap jalan
#define BUZZER_ACTIVE_LOW 0      // 0 = HIGH bunyi, LOW diam (NPN Q1 sesuai skematik). 1 = kebalikannya
#define BUZZER_PASSIVE    0      // 0 = buzzer aktif, 1 = pasif (PWM)
#define BUZZER_FREQ_HZ    2700   // hanya untuk buzzer pasif
