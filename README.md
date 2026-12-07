<div align="center">

# Boost Converter with Digital PID + Anti-Windup

**12 V → 24 V · 300 kHz · RP2040 closed-loop control · ESP32-C3 IoT dashboard**

![KiCad](https://img.shields.io/badge/KiCad-9%20%2F%2010-314CB0?logo=kicad&logoColor=white)
![RP2040](https://img.shields.io/badge/MCU-RP2040-C51A4A?logo=raspberrypi&logoColor=white)
![ESP32-C3](https://img.shields.io/badge/IoT-ESP32--C3-E7352C?logo=espressif&logoColor=white)
![Arduino](https://img.shields.io/badge/Arduino-arduino--pico-00878F?logo=arduino&logoColor=white)
![MATLAB](https://img.shields.io/badge/Simulink-PID%20tuning-0076A8?logo=mathworks&logoColor=white)

Power Electronics PBL + IoT Lab project.
Instrumentation and Control Engineering Technology (TRIK), Vocational College, Universitas Gadjah Mada.

<img src="docs/img/board_daya_bottom.png" width="49%" alt="Power board, copper side">
<img src="docs/img/board_iot_top.png" width="40%" alt="IoT board, component side">

</div>

---

## Overview

The project runs in two stages with different specifications.

1. **Simulation (midterm): PBL-B package from the lecturer**, 24 V → 48 V. Finished in Simulink (`simulink/`).
2. **Hardware (final): reverse engineering of the MT3608 module**, 12 V → 24 V. The board uses a discrete MOSFET and gate driver, controlled by an RP2040 running a digital PID with anti-windup. Telemetry goes to an ESP32-C3 IoT board over UART.

```mermaid
flowchart LR
    VIN["12 V adapter"] --> FUSE["Fuse 4 A"] --> L["L 22 µH<br/>CD54"] --> SW(("SW"))
    SW --> Q["MOSFET<br/>STP65NF06"] --> GND["GND"]
    SW --> D["Schottky<br/>MBR2045CT"] --> VOUT["Vout 24 V<br/>load 220 / 110 Ω"]
    VOUT -- "100k / 10k divider" --> RP["RP2040-Zero<br/>PID 10 kHz"]
    INA["INA226<br/>Vin / Iin"] -- I2C --> RP
    RP -- "PWM 300 kHz" --> DRV["IR2113S<br/>gate driver"] --> Q
    RP <-- "UART 115200" --> C3["ESP32-C3<br/>OLED, buttons, buzzer"]
    C3 -. WiFi .-> DASH["Web dashboard"]
```

## Hardware

### Power board (`kicad/BOOST_CONV/`)

| Component side | Copper side (B.Cu) |
|:---:|:---:|
| <img src="docs/img/board_daya_top.png" width="420"> | <img src="docs/img/board_daya_bottom.png" width="420"> |

| Part | Value |
|---|---|
| Controller | Waveshare RP2040-Zero |
| Gate driver | IR2113S (low side only) |
| Switch | STP65NF06 N-channel MOSFET |
| Diode | MBR2045CT dual Schottky |
| Inductor | 22 µH CD54, salvaged from an MT3608 module |
| Current sense | INA226 module, 0.1 Ω shunt |
| Logic supply | Mini560 5 V buck |
| Protection | 4 A fuse |

Single-sided board (B.Cu), etched in-house with ferric chloride. Schematic: [`BOOST_CONV.pdf`](kicad/BOOST_CONV/BOOST_CONV.pdf).

### IoT board (`kicad/BOARD_IOT/`)

| Component side | Copper side (B.Cu) |
|:---:|:---:|
| <img src="docs/img/board_iot_top.png" width="420"> | <img src="docs/img/board_iot_bottom.png" width="420"> |

| Function | ESP32-C3 Super Mini pin |
|---|---|
| UART from RP2040 | RX GPIO6, TX GPIO7 |
| OLED SSD1306 | SDA GPIO8, SCL GPIO9 |
| Buttons | UP GPIO0, DOWN GPIO1, SELECT GPIO3 |
| Buzzer (via transistor) | GPIO4 |
| Status LED | GPIO10 |

Gerber files are in [`gerber/`](kicad/BOARD_IOT/gerber). Layer plots and a 4-up B.Cu print for etching are in [`pdf/`](kicad/BOARD_IOT/pdf).

## Specifications

### Hardware (MT3608 reverse engineering)

| Parameter | Value |
|---|---|
| Vin | 12 V (12 V 2 A adapter) |
| Vout (Vref) | 24 V (adjustable, max 28 V) |
| fsw | 300 kHz |
| Inductor | 22 µH, CD54 (taken from an MT3608 module) |
| Load | 220 Ω and 110 Ω (2 × 220 Ω in parallel) |
| Nominal Iout | ±0.22 A (110 Ω) |
| Disturbance | 220 Ω → 110 Ω |
| Vout ripple | ≤ 0.48 Vpp (2 %) |

Current is limited by the CD54 inductor (saturation around 1–1.5 A). The converter runs at the CCM/DCM boundary, just like the MT3608 at light load.

### Simulation (PBL-B, finished)

| Parameter | Value |
|---|---|
| Vin | 24 V (tested at 20 / 24 / 28 V) |
| Vref | 48 V |
| fsw | 20 kHz |
| Load | 32 Ω nominal, tested 16–64 Ω |
| Vout ripple | ≤ 0.96 Vpp |
| Disturbance | 32 Ω → 16 Ω at t = 0.05 s |

<p align="center">
  <img src="docs/img/tuning_perbandingan_vout_pid.png" width="80%" alt="PID tuning comparison">
</p>

## Firmware (`firmware/boost_pid_rp2040/`)

Built with the [arduino-pico](https://github.com/earlephilhower/arduino-pico) core by Earle Philhower (board: Waveshare RP2040 Zero), not Arduino Mbed OS RP2040.

The work is split across both RP2040 cores.

| Core | Job |
|---|---|
| Core 1 (`control.h`) | Vout ADC, PID at 10 kHz with anti-windup, 300 kHz PWM, fast OVP and lost-feedback trips |
| Core 0 (`boost_pid_rp2040.ino`) | UART commands from the ESP32-C3 or USB, INA226, 10 Hz telemetry, UVLO, OCP, watchdog |

Anti-windup uses conditional integration. The integrator stops while the duty cycle is saturated (max 0.65 in closed loop). The reference ramps at 10 V/s on start for a soft start.

### Protections

| Fault | Trip condition | Action |
|---|---|---|
| OVP | Vout > 30 V for 3 samples (0.3 ms) | PWM latched off |
| Lost feedback | Vout < 1 V for 2 ms while running | PWM latched off |
| UVLO | Vin < 10.5 V (IR2113 needs VCC ≥ 10 V) | PWM off |
| OCP | Iin > 0.8 A | PWM off |
| Watchdog | Loop stuck > 0.5 s | MCU reset |

### UART protocol

```
out  T,vref,vout,vin,iin,pin,duty,state,fault,sat    telemetry, 10 Hz
     P,kp,ki,kd,vref                                  reply to GET
     OK ... / ERR ... / FAULT ... / BOOT ...
in   STOP | START | SET v | DUTY d | PID kp ki kd | CAL v | CLR | GET | INFO | ADC
```

All pin assignments, limits, and default PID gains live in [`config.h`](firmware/boost_pid_rp2040/config.h). Follow the first-test sequence at the top of the `.ino` before connecting a load.

## Progress

- [x] Hand calculations and Simulink model for PBL-B (open loop, closed loop)
- [x] PID tuning, 8 gain combinations (`simulink/tuning_pid.m`)
- [x] Test scenario script (`simulink/uji_skenario.m`)
- [x] KiCad schematic revised to the MT3608 spec (clean ERC)
- [x] CD54 footprint and 3D model
- [x] PCB layout and routing for the power board
- [x] IoT board (ESP32-C3) schematic, PCB, and Gerber
- [x] RP2040 firmware (300 kHz PWM, PID, protections, UART telemetry)
- [ ] Simulink model for the hardware spec (12 V → 24 V, 300 kHz, 22 µH)
- [ ] Proteus verification (gate driver)
- [ ] Hardware testing (power board soldered, testing in progress)
- [ ] ESP32-C3 firmware and IoT dashboard
- [ ] Comparison against the original MT3608 module

## Repository layout

```
docs/                 work plan, Simulink guide, images
simulink/             .slx models and .m scripts (PBL-B)
kicad/
  BOOST_CONV/         power board: schematic, PCB
  BOARD_IOT/          IoT board: schematic, PCB, gerber/, pdf/
  Library/            custom footprints, symbols, 3D models
hardware/BOM.csv      bill of materials
firmware/
  boost_pid_rp2040/   RP2040 PID control, protections, telemetry
data/                 measurement results and telemetry logs (.csv)
```

KiCad library tables use `${KIPRJMOD}/../Library/...`, so both projects open on any machine without extra library setup.

## Documentation

- Work plan: [docs/PLANNING.md](docs/PLANNING.md)
- Bill of materials: [hardware/BOM.csv](hardware/BOM.csv)
- Simulink guide: [docs/SIMULINK_GUIDE.md](docs/SIMULINK_GUIDE.md)
