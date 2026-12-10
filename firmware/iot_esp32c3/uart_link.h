// uart_link.h — komunikasi UART dengan RP2040: baca baris, parse T dan P, kirim perintah.
#pragma once
#include <Arduino.h>
#include "config.h"
#include "state.h"

class UartLink {
public:
  void begin();
  void update();                       // panggil di tiap loop()
  bool sendCommand(const char* cmd);   // '\n' ditambahkan di sini. false kalau perintah ditolak

  bool connected() const { return linkUp; }
  uint32_t lastRxMs() const { return lastTelMs; }
  uint32_t telCount() const { return nTel; }       // jumlah baris T valid
  uint32_t parseErrors() const { return nErr; }    // jumlah baris T/P rusak

private:
  char buf[LINE_MAX_RX + 1];
  size_t len = 0;
  bool discarding = false;   // baris kepanjangan: buang sampai '\n' berikutnya
  bool linkUp = false;
  uint32_t lastTelMs = 0, nTel = 0, nErr = 0;
  uint32_t waitBytes = 0, waitPrintMs = 0;   // diagnosis saat belum tersambung

  void handleLine(char* line);

#if SIMULATE
public:
  void simFault(uint8_t f);            // paksa fault
  void simLink(bool on) { simOn = on; }
private:
  bool simOn = true;
  void simUpdate();
  void simCommand(const char* cmd);
  void simOut(const char* fmt, ...);
#endif
};

extern UartLink uartLink;
