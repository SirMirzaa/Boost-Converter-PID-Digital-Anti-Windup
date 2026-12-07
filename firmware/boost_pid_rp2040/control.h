// control.h — loop kendali di CORE 1: ADC, PID + anti-windup, PWM, proteksi cepat.
// Core 1 tidak mengurus UART, I2C, atau USB, jadi waktunya tetap 100 µs per langkah.
// Komunikasi dengan core 0 hanya lewat antrean (queue) yang aman antar-core.
#pragma once
#include <hardware/pwm.h>
#include <hardware/adc.h>
#include <hardware/clocks.h>
#include <pico/util/queue.h>
#include "config.h"

// ---------- Pesan antar-core ----------
enum CmdType : uint8_t { C_STOP, C_START, C_SET, C_DUTY, C_PID, C_CAL, C_CLR, C_GET, C_FAULT };
struct Cmd { CmdType type; float a, b, c; };

enum ReplyType : uint8_t {
  R_OK_STOP, R_OK_START, R_OK_SET, R_OK_DUTY, R_OK_PID, R_OK_CAL, R_OK_CLR,
  R_PARAMS, R_ERR_FAULT, R_ERR_CAL, R_FAULT_EVENT
};
struct Reply { ReplyType type; float v[4]; };

// Ringkasan 100 ms untuk telemetri (dirata-rata di core 1)
struct Report { float vref, vout, duty, cal, raw; uint8_t state, fault, sat; };   // raw = rata-rata hitungan ADC 0..4095

queue_t qCmd, qReply, qReport;
volatile uint32_t ctrlHeartbeat = 0;   // naik tiap langkah; dipantau core 0 untuk watchdog
volatile bool core0Ready = false;      // core 1 menunggu sampai core 0 selesai setup
float initCal = 1.0f;                  // faktor kalibrasi dari flash, diisi core 0 sebelum core 1 mulai

// ---------- Status kendali (hanya disentuh core 1) ----------
static uint16_t pwmTop;
static uint pwmSlice, pwmChan;

static State state = ST_IDLE;
static Fault fault = F_NONE;
static float vref = VREF_DEFAULT;   // setpoint
static float rRamp = 0;             // referensi yang sedang dipakai (naik pelan saat soft-start)
static bool softStart = false;
static float kp = KP_DEFAULT, ki = KI_DEFAULT, kd = KD_DEFAULT;
static float integ = 0, dFilt = 0, yPrev = 0;
static float duty = 0, manualDuty = 0;
static float cal = 1.0f;
static bool satNow = false;
static uint16_t ovpCnt = 0, fbCnt = 0;

// akumulator telemetri
static float sumV = 0, sumD = 0;
static uint32_t sumRaw = 0;   // jumlah hitungan ADC mentah (untuk perintah ADC)
static uint32_t lastRawSum = 0;
static uint16_t nAcc = 0, nSat = 0;
static const uint16_t STEPS_PER_REPORT = (uint32_t)CTRL_FREQ_HZ * TEL_PERIOD_MS / 1000;

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

static inline void pwmWrite(float d) {
  pwm_set_chan_level(pwmSlice, pwmChan, (uint16_t)(d * (pwmTop + 1) + 0.5f));
}

static inline float readVout() {
  uint32_t s = 0;
  for (int i = 0; i < ADC_OVERSAMPLE; i++) s += adc_read();
  lastRawSum = s;
  const float k = ADC_VREF / 4095.0f / ADC_OVERSAMPLE * (R_TOP + R_BOT) / R_BOT;
  return s * k * cal;
}

static void reply(ReplyType t, float a = 0, float b = 0, float c = 0, float d = 0) {
  Reply r = { t, { a, b, c, d } };
  queue_try_add(&qReply, &r);   // kalau penuh, balasan dibuang; kendali tidak boleh menunggu
}

static void trip(Fault f, float y) {
  duty = 0;
  pwmWrite(0);                  // matikan PWM SEKARANG, sebelum yang lain
  integ = 0;
  softStart = false;
  state = ST_FAULT;
  fault = f;
  reply(R_FAULT_EVENT, f, y);
}

static void handle(const Cmd& c, float y) {
  switch (c.type) {
    case C_STOP:
      duty = 0; pwmWrite(0); integ = 0; softStart = false;
      if (state != ST_FAULT) state = ST_IDLE;
      reply(R_OK_STOP);
      break;

    case C_START:
      if (state == ST_FAULT) { reply(R_ERR_FAULT); break; }
      if (state != ST_CLOSED) {
        integ = (state == ST_OPEN) ? duty : 0;   // pindah dari manual tanpa lonjakan
        rRamp = y;                               // referensi mulai dari Vout sekarang (≈ Vin)
        softStart = true;
        yPrev = y; dFilt = 0;
        state = ST_CLOSED;
      }
      reply(R_OK_START);
      break;

    case C_SET:
      vref = clampf(c.a, 0, VREF_MAX);
      reply(R_OK_SET, vref);
      break;

    case C_DUTY:
      if (state == ST_FAULT) { reply(R_ERR_FAULT); break; }
      manualDuty = clampf(c.a, 0, DUTY_MAX_MANUAL);
      state = ST_OPEN; softStart = false; integ = 0;
      reply(R_OK_DUTY, manualDuty);
      break;

    case C_PID:
      kp = clampf(c.a, 0, 1); ki = clampf(c.b, 0, 10000); kd = clampf(c.c, 0, 0.01f);
      reply(R_OK_PID, kp, ki, kd);
      break;

    case C_CAL: {
      // Hanya saat IDLE: Vout ≈ Vin − Vf, cukup stabil untuk dibandingkan dengan multimeter.
      // Penyimpanan ke flash juga menghentikan core 1 sebentar, jadi PWM harus mati.
      float nc = (y > 2.0f) ? cal * c.a / y : 0;
      if (state != ST_IDLE || y <= 2.0f || nc < 0.7f || nc > 1.3f) { reply(R_ERR_CAL, y, nc); break; }
      cal = nc;
      reply(R_OK_CAL, cal);
      break;
    }

    case C_CLR:
      if (state == ST_FAULT) { state = ST_IDLE; fault = F_NONE; ovpCnt = fbCnt = 0; }
      reply(R_OK_CLR);
      break;

    case C_GET:
      reply(R_PARAMS, kp, ki, kd, vref);
      break;

    case C_FAULT:   // dari core 0 (UVLO / OCP lewat INA226)
      if (state == ST_OPEN || state == ST_CLOSED) trip((Fault)(int)c.a, y);
      break;
  }
}

static void controlStep() {
  const float y = readVout();

  Cmd c;
  while (queue_try_remove(&qCmd, &c)) handle(c, y);

  // ---- proteksi cepat ----
  if (state == ST_OPEN || state == ST_CLOSED) {
    ovpCnt = (y > OVP_V) ? ovpCnt + 1 : 0;
    fbCnt  = (y < FB_LOST_V) ? fbCnt + 1 : 0;
    if (ovpCnt >= OVP_SAMPLES) trip(F_OVP, y);
    else if (fbCnt >= FB_LOST_SAMPLES) trip(F_FB_LOST, y);
  }

  // ---- kendali ----
  satNow = false;
  if (state == ST_CLOSED) {
    float r = vref;
    if (softStart) {
      rRamp += SOFTSTART_VPS * CTRL_TS;
      if (rRamp >= vref) softStart = false; else r = rRamp;
    }
    rRamp = r;

    const float e = r - y;
    // Derivatif dari pengukuran (bukan error) supaya perubahan setpoint tidak menimbulkan lonjakan
    const float alpha = D_FILTER_N * CTRL_TS / (1.0f + D_FILTER_N * CTRL_TS);
    dFilt += alpha * (-(y - yPrev) / CTRL_TS - dFilt);
    yPrev = y;

    const float u = kp * e + integ + kd * dFilt;
    const float uc = clampf(u, 0, DUTY_MAX_PID);
    satNow = (u != uc);
    // Anti-windup (conditional integration): integrator berhenti saat output jenuh,
    // kecuali error justru membawa output keluar dari batas.
    if (!satNow || (u > uc && e < 0) || (u < uc && e > 0)) integ += ki * CTRL_TS * e;
    integ = clampf(integ, 0, DUTY_MAX_PID);
    duty = uc;
  } else if (state == ST_OPEN) {
    duty = manualDuty;
  } else {
    duty = 0;
  }
  pwmWrite(duty);

  // ---- telemetri: rata-rata 100 ms ----
  sumV += y; sumD += duty; sumRaw += lastRawSum; nAcc++;
  if (satNow) nSat++;
  if (nAcc >= STEPS_PER_REPORT) {
    Report rep;
    rep.vref = (state == ST_CLOSED) ? rRamp : vref;
    rep.vout = sumV / nAcc;
    rep.raw = (float)sumRaw / nAcc / ADC_OVERSAMPLE;
    rep.duty = sumD / nAcc;
    rep.cal = cal;
    rep.state = state;
    rep.fault = fault;
    rep.sat = (nSat * 2 > nAcc) ? 1 : 0;   // jenuh lebih dari separuh waktu
    queue_try_add(&qReport, &rep);
    sumV = sumD = 0; sumRaw = 0; nAcc = nSat = 0;
  }
  ctrlHeartbeat++;
}

// ---------- dipanggil dari setup1() / loop1() ----------
void controlBegin() {
  // PWM: pastikan level 0 sebelum pin diserahkan ke blok PWM
  pwmSlice = pwm_gpio_to_slice_num(PIN_PWM);
  pwmChan = pwm_gpio_to_channel(PIN_PWM);
  pwmTop = (uint16_t)(clock_get_hz(clk_sys) / PWM_FREQ_HZ - 1);
  pwm_set_clkdiv_int_frac(pwmSlice, 1, 0);
  pwm_set_wrap(pwmSlice, pwmTop);
  pwm_set_chan_level(pwmSlice, pwmChan, 0);
  pwm_set_enabled(pwmSlice, true);
  gpio_set_function(PIN_PWM, GPIO_FUNC_PWM);

  adc_init();
  adc_gpio_init(PIN_VFB);
  adc_select_input(ADC_CH_VFB);

  cal = initCal;
  yPrev = readVout();
}

void controlLoop() {
  static uint32_t next = time_us_32();
  while ((int32_t)(time_us_32() - next) < 0) tight_loop_contents();
  next += 1000000UL / CTRL_FREQ_HZ;
  // Kalau tertinggal jauh (mis. core 1 dihentikan sebentar saat tulis flash), jangan mengejar
  if ((int32_t)(time_us_32() - next) > 1000) next = time_us_32();
  controlStep();
}

uint16_t pwmTopValue() { return pwmTop; }
