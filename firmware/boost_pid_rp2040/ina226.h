// ina226.h — driver kecil INA226 tanpa library luar.
// Modul J3: IN+ = VIN_FUSED, IN− = VBUS = VIN_SENSE (tegangan input setelah shunt).
#pragma once
#include <Wire.h>
#include "config.h"

static bool inaWrite(uint8_t reg, uint16_t v) {
  Wire.beginTransmission(INA226_ADDR);
  Wire.write(reg);
  Wire.write(v >> 8);
  Wire.write(v & 0xFF);
  return Wire.endTransmission() == 0;
}

static bool inaRead(uint8_t reg, uint16_t& v) {
  Wire.beginTransmission(INA226_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)INA226_ADDR, (uint8_t)2) != 2) return false;
  v = ((uint16_t)Wire.read() << 8) | Wire.read();
  return true;
}

// true kalau INA226 terdeteksi (ID pabrik 0x5449 "TI")
bool ina226Begin() {
  uint16_t id;
  if (!inaRead(0xFE, id) || id != 0x5449) return false;
  // Rata-rata 16 sampel, konversi 1,1 ms untuk bus & shunt, mode kontinu → data baru ±35 ms
  return inaWrite(0x00, 0x4527);
}

// vbus dalam volt, arus dalam ampere (positif = mengalir masuk ke converter)
bool ina226Read(float& vbus, float& amps) {
  uint16_t rs, rb;
  if (!inaRead(0x01, rs) || !inaRead(0x02, rb)) return false;
  amps = (int16_t)rs * 2.5e-6f / SHUNT_OHM;   // LSB shunt 2,5 µV
  vbus = rb * 1.25e-3f;                       // LSB bus 1,25 mV
  return true;
}
