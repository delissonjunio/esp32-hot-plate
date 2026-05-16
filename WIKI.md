# ESP32 Hot Plate Controller — Project Wiki

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Hardware Architecture](#2-hardware-architecture)
3. [Electrical & Safety Design](#3-electrical--safety-design)
4. [Firmware Architecture](#4-firmware-architecture)
5. [Reflow Profile System](#5-reflow-profile-system)
6. [Temperature Control](#6-temperature-control)
7. [User Interface](#7-user-interface)
8. [Safety Systems](#8-safety-systems)
9. [Configuration & Calibration](#9-configuration--calibration)
10. [Pinout Reference](#10-pinout-reference)
11. [Build & Development Environment](#11-build--development-environment)
12. [Known Constraints & Future Work](#12-known-constraints--future-work)

---

## 1. Project Overview

A standalone SMD reflow hot plate controller built around an ESP32-C3 microcontroller. The device drives three mains-powered PTC ceramic heater cartridges embedded beneath an aluminum plate through a Solid State Relay, following configurable temperature-time profiles for soldering surface-mount components.

### Goals

- Execute industry-standard SMD reflow profiles with four phases: Preheat, Soak, Reflow, Cooling.
- Precise closed-loop temperature control via a PI controller driving an SSR with time-proportioning (duty-cycle) control.
- PI autotune using the relay-feedback method so the controller can characterize the thermal system without manual gain entry.
- Dual redundant thermocouple sensing for accuracy and cross-checking.
- Rich UI on a 240×320 RGB display in landscape orientation, navigated with two rotary encoders.
- Multiple safety interlocks covering thermal runaway, sensor failure, and phase timeouts.
- RF subsystem (Wi-Fi/Bluetooth) fully disabled at the firmware level — this is not a networked device.

### Non-Goals

- Over-the-air updates or any networked operation.
- Convection reflow (this is a conduction hot plate, not a reflow oven).
- Derivative (D) term in the control loop — see [Section 6.2](#62-pi-controller) for the rationale.

---

## 2. Hardware Architecture

### 2.1 ESP32-C3 Microcontroller

The ESP32-C3 is a single-core RISC-V SoC running at 160 MHz with integrated 400 KB SRAM, 4 MB flash, and FreeRTOS. It handles all sensor reading, control loop execution, SSR drive, display rendering, and encoder input.

**Key C3 peripheral constraints to keep in mind:**

- Single core — no task-to-core pinning. All tasks share Core 0. Priority ordering is the sole scheduling tool.
- 22 usable GPIO pins (GPIO 0–21). GPIO 18 and 19 are USB D−/D+ for the built-in USB Serial/JTAG bridge; avoid using them for other functions if USB programming is in use.
- Strapping pins: GPIO 2, 8, 9 are sampled at reset. Keep them out of floating states at boot.
- One SPI2 (FSPI) peripheral; all SPI devices share the same bus with individual CS lines.
- 6-channel LEDC for PWM (display backlight, fan speed control).
- Wi-Fi and Bluetooth RF must be explicitly disabled at build time — see [Section 11.3](#113-disabling-wi-fibluetooth).

### 2.2 Solid State Relay (SSR) — Heater

The SSR switches 220 V AC mains power to all three PTC heater cartridges simultaneously.

- **Type:** Zero-crossing SSR. Mandatory for resistive/PTC loads — reduces inrush stress and EMI.
- **Load:** Three 300 W PTC heaters = 900 W at 220 V ≈ 4.1 A continuous. PTC cold-start inrush can briefly reach 2–3× steady-state current; size the SSR for at least 10 A, preferably 25 A.
- **Control input:** 3–32 VDC; the C3's 3.3 V GPIO can drive most SSRs directly, but add a 330 Ω series resistor to limit GPIO current.
- **Heatsink:** Required. SSRs dissipate ~1 W per ampere of load current.
- **Default state:** SSR must be OFF when the control pin is LOW. Verify before wiring. The ESP32-C3 GPIO defaults to input (high-impedance) on boot, which means the SSR control line must be pulled LOW externally so the heater never energizes during a firmware reset or boot sequence.

### 2.3 PTC Ceramic Heater Cartridges (×3)

Three HTCC PTC ceramic heaters, each 70×70 mm, 300 W, mounted to the underside of the aluminum plate.

**Total power:** 900 W at 220 V.

**Key PTC behavior:**
- PTC (Positive Temperature Coefficient) heaters self-limit: as temperature rises, resistance increases and current draw drops. Above the material's Curie temperature the resistance rises sharply and power delivery falls dramatically.
- This self-limiting behavior is a hardware-level safety net — even if the firmware drives the SSR at 100% indefinitely, the heaters physically cannot exceed their Curie point. This supplements (but does not replace) firmware safety.
- **Curie temperature: 400 °C** — well above the 260 °C SAC305 peak plate surface temperature. The self-limiting behaviour will not interfere with any supported reflow profile.

**Physical arrangement:**
The plate is 100×150 mm; three 70×70 mm heaters represent ~14,700 mm² of heating area against 15,000 mm² of plate area — near-complete coverage. A practical arrangement is two heaters side-by-side on the 150 mm axis (140 mm coverage) and one heater centered on the second row, or all three in a column along the longer axis. Ensure uniform contact with thermal compound between each heater and the plate to minimize hot spots and reduce thermal lag to the thermocouples.

### 2.4 Aluminum Hot Plate

- **Dimensions:** 100×150×5 mm
- **Material:** Aluminum (good thermal conductivity, ~205 W/m·K)
- **Notes:** At 5 mm thick, the plate is relatively thin and will exhibit moderate thermal lag. Thermocouple wells should be positioned near the center of the top surface, not directly above a heater edge, to measure representative work-surface temperature.

### 2.5 Thermocouple Sensors (×2)

Two K-type thermocouples with MAX31855 amplifier modules.

**Why MAX31855:**
- 14-bit resolution, ±2 °C accuracy over the reflow range
- Built-in cold-junction compensation
- Fault flags for open-circuit, short-to-VCC, and short-to-GND — these feed directly into the safety system
- SPI interface; shares the bus with the display using separate CS lines

Both modules share MOSI/MISO/SCLK. Each has a dedicated CS line.

**Roles:**
- **TC1 (Primary):** Used as the control setpoint input for the PI loop.
- **TC2 (Secondary):** Cross-checked against TC1 for divergence detection and displayed for reference.

**Thermocouple placement:** Drill two wells in the center region of the plate top surface, spaced ~20–30 mm apart. Use thermally conductive compound to seat them. Do not place them directly above a heater cartridge edge.

### 2.6 Display — ST7789VW 240×320 RGB TFT

- **Resolution:** 240 (H) × 320 (V) pixels, 16-bit RGB565 color
- **Driver:** ST7789VW
- **Interface:** SPI (up to 80 MHz on the ESP32-C3's SPI2 peripheral)
- **Orientation:** Used in landscape mode (320 px wide × 240 px tall) — wider aspect ratio suits a bench instrument graph layout. Set via the `MADCTL` register in firmware (MX+MV bits).
- **Backlight:** PWM-controlled via LEDC peripheral for brightness adjustment.

Libraries: `TFT_eSPI` (PlatformIO) with `ST7789_DRIVER` defined, configured for 320×240 landscape. `TFT_eSPI` has a sprite/DMA pathway that minimizes CPU block time during frame rendering.

### 2.7 Rotary Encoders (×2)

Two quadrature rotary encoders with integrated push buttons (EC11 or equivalent).

| Encoder | Physical position | Role |
|---------|------------------|------|
| A (Left) | Left side of panel | Context navigation — scroll menus, select profiles, move cursor |
| B (Right) | Right side of panel | Value editing — increment/decrement, confirm, emergency stop |

- Use hardware pull-ups (10 kΩ to 3.3 V) on all encoder and button pins.
- Debounce in firmware using a state-machine approach (or the `AiEsp32RotaryEncoder` library which handles this).
- Use GPIO interrupts for encoder pulses to avoid polling jitter.

### 2.8 Cooling Fan

A 5 V DC fan for active plate cooling during the Cooling phase.

**Drive method: N-channel logic-level MOSFET — not an SSR.**

SSRs are designed for AC loads (and some DC SSRs require higher minimum voltages). For a 5 V DC fan:

- Use a logic-level N-channel MOSFET such as the **2N7002** (200 mA, SOT-23) or **IRLZ44N** (47 A, TO-220 — overkill but on hand for most builders). Gate threshold voltage must be comfortably below 3.3 V for the ESP32-C3 GPIO to drive it fully.
- Wire a flyback diode (1N4148 or Schottky) across the fan terminals to protect the MOSFET from inductive kickback.
- Control via a LEDC PWM channel for variable speed (e.g., 50% speed during gradual cooling, 100% for rapid cooling). On/off control is also valid if a single cooling speed is sufficient.

```
ESP32-C3 GPIO ──[330Ω]──> MOSFET Gate
                           MOSFET Drain ──> Fan (−)
5V ──────────────────────> Fan (+)
GND ─────────────────────> MOSFET Source
                [1N4148 across Fan terminals, cathode to +]
```

### 2.9 Piezo Buzzer

A passive piezo buzzer driven from a GPIO through a 100 Ω series resistor. Use a LEDC channel to generate tones at different frequencies for distinct alerts:

| Event | Tone |
|-------|------|
| Phase transition | Short double-beep |
| Profile complete | Ascending three-note sequence |
| FAULT / emergency stop | Continuous fast beep until acknowledged |
| Autotune complete | Single long beep |
| Button confirm | Short single click (low frequency) |

A passive buzzer (not active buzzer) is required for tone generation. Active buzzers only produce a fixed frequency.

### 2.10 Power Supply

| Rail | Source | Consumers |
|------|--------|-----------|
| 220 V AC | Mains | Heater cartridges (via SSR) |
| 5 V DC | PCB-mount SMPS (e.g., Hi-Link HLK-5M05) | Cooling fan, ESP32-C3 dev board VIN |
| 3.3 V DC | On-board LDO (from 5V) | ESP32-C3 core, TFT, MAX31855 modules, encoders |

The Hi-Link module derives 5 V directly from mains, avoiding an external power brick. Provide at least 3 W headroom above the sum of 3.3 V loads (thermocouple modules ~5 mA each, TFT ~100 mA, ESP32-C3 ~300 mA peak).

---

## 3. Electrical & Safety Design

### 3.1 Mains Isolation

- All mains-voltage traces and wiring must maintain a minimum 6 mm creepage and 4 mm clearance from low-voltage circuitry (IEC 60950 / IEC 62368 guidance; adjust for your local standard).
- Place a fuse on the mains Live line before the SSR, rated for ~150% of the heater's continuous current: with 900 W at 220 V = 4.1 A, use a **6.3 A slow-blow fuse**.
- Connect an earth/ground wire to the aluminum plate, heater chassis, and the enclosure if it is metal.
- Use mains-rated wire (1.5 mm² or AWG 14 minimum) for all high-voltage runs.
- Use a double-pole switch or IEC inlet with built-in fuse holder for the mains entry point.

### 3.2 SSR Snubber

Wire an RC snubber across the SSR's AC output terminals (100 Ω + 47 nF, rated for 400 V AC) to suppress voltage spikes from line transients. Even for purely resistive loads, transients from other equipment on the same circuit can spike the SSR.

### 3.3 SSR Boot-Safe Default

The SSR control line must be LOW (SSR off) at all times when firmware is not actively commanding it. Achieve this with:

1. A 10 kΩ pull-down resistor from the SSR control GPIO to GND — this ensures the SSR is off even during the boot ROM phase before firmware runs.
2. The firmware explicitly sets the SSR GPIO to OUTPUT LOW as the very first action in `app_main()` before initializing any other peripheral.

### 3.4 Low-Voltage Protection

- 330 Ω series resistors between ESP32-C3 GPIOs and SSR control input.
- TVS diodes (e.g., SMBJ5.0A) on thermocouple lines at the board entry point against ESD from handling thermocouples.
- 100 nF + 10 µF decoupling capacitors on VCC of each MAX31855 module.
- Flyback diode across the fan motor terminals.

---

## 4. Firmware Architecture

### 4.1 Framework

- **Build system:** PlatformIO
- **Framework:** Arduino on ESP-IDF (simplifies library access while retaining FreeRTOS and ESP-IDF APIs)
- **Language:** C++17
- **Key SDK features used:** `esp_timer` for precise periodic callbacks, `esp_task_wdt` for watchdog, `nvs_flash` + LittleFS for storage, `ledc` for PWM

### 4.2 Task Model (Single Core)

All tasks run on Core 0 (ESP32-C3 has one core). Priority is the primary scheduling tool. Higher-priority tasks preempt lower-priority ones when they become runnable.

| Priority | Task | Stack | Period | Responsibility |
|----------|------|-------|--------|----------------|
| 5 | `task_safety` | 2 KB | 100 ms | Runaway checks, sensor fault detection, emergency shutoff |
| 4 | `task_control` | 2 KB | 100 ms | PI loop calculation, SSR duty output |
| 3 | `task_sensor` | 2 KB | 100 ms | Read MAX31855 ×2, parse fault flags, publish readings |
| 2 | `task_profile` | 3 KB | 100 ms | Phase state machine, setpoint generation, phase timers |
| 1 | `task_ui` | 6 KB | 33 ms | Display rendering (dirty regions only), encoder polling, buzzer |
| 0 | `task_storage` | 3 KB | on-demand | NVS reads/writes for profiles and config |

**Critical notes for single-core design:**

- Use `vTaskDelayUntil()` (not `vTaskDelay()`) for all periodic tasks so accumulated scheduling jitter does not corrupt the PI integral.
- The UI task has a large stack because the TFT_eSPI sprite buffer lives on the stack (or heap — prefer heap to avoid overflow).
- Display SPI transfers should use DMA (`TFT_eSPI` supports this) so the CPU is free during pixel transfer, giving lower-priority tasks a chance to run.
- Only redraw changed screen regions (dirty rectangles), not the full 320×240 frame per tick.

### 4.3 Inter-Task Communication

| Mechanism | Used For |
|-----------|----------|
| `QueueHandle_t sensor_queue` | `task_sensor` → `task_control`, `task_safety`: sensor readings struct |
| `QueueHandle_t setpoint_queue` | `task_profile` → `task_control`: current setpoint + ramp parameters |
| `SemaphoreHandle_t config_mutex` | Protects shared config struct during UI edits |
| `EventGroupHandle_t system_events` | Broadcast: `EVT_FAULT`, `EVT_PHASE_COMPLETE`, `EVT_PROFILE_DONE`, `EVT_ESTOP` |
| `QueueHandle_t display_queue` | `task_profile`, `task_control` → `task_ui`: telemetry for graph/numbers |

All queue operations from high-priority tasks use `xQueueSendToBack()` with a 0-tick timeout (non-blocking) to avoid priority inversion.

### 4.4 Top-Level State Machine

```
                     ┌──────────────────────────────────────────┐
                     ▼                                          │
IDLE ──[start]──► PREHEAT ──► SOAK ──► REFLOW ──► COOLING ──► COMPLETE
  ▲                  │          │         │           │
  │                  └──────────┴─────────┴───────────┴──[fault/estop]──► FAULT
  │                                                                          │
  └──────────────────────────────────[acknowledge]──────────────────────────┘
  │
  └──[encoder]──► CONFIG_MENU ──[back]──► IDLE
```

| State | Heater | Fan | Description |
|-------|--------|-----|-------------|
| `IDLE` | Off | Off | Awaiting user action |
| `PREHEAT` | PI-controlled | Off | Ramping to soak temperature |
| `SOAK` | PI-controlled | Off | Holding at soak temperature |
| `REFLOW` | PI-controlled | Off | Ramping to and holding at peak |
| `COOLING` | Off | On (PWM) | Monitoring descent; fan running |
| `COMPLETE` | Off | Off (if below exit temp) | Profile finished |
| `FAULT` | **Off (immediate)** | Off | Interlock triggered; requires acknowledgment |
| `CONFIG_MENU` | Off | Off | User editing profiles or parameters |

### 4.5 Non-Volatile Storage

**LittleFS** is used for all persistent data:

```
/littlefs/
├── config.json          # PI params, safety limits, display settings
├── profiles/
│   ├── sac305.json      # Read-only factory profiles (flagged in metadata)
│   ├── leaded.json
│   ├── lowtemp.json
│   └── user_1.json      # User-defined profiles
└── lastrun.bin          # Binary circular buffer of last run's telemetry
```

NVS (ESP-IDF's key-value store) holds only the boot-time flag indicating whether a run was in progress (for power-loss detection).

---

## 5. Reflow Profile System

### 5.1 Phase Definitions

#### Phase 1 — Preheat

Ramp from ambient to soak entry temperature. Controls rate to avoid thermal shock to components.

| Parameter | Type | Description | Typical |
|-----------|------|-------------|---------|
| `target_temp_c` | float | Temperature to reach by end of phase | 150 °C |
| `ramp_rate_c_per_s` | float | Maximum allowed temperature rise rate | 1.5 °C/s |
| `timeout_s` | uint16 | FAULT if not reached within this time | 120 s |

Phase exits when `measured_temp >= target_temp_c`. Exits to FAULT on timeout.

#### Phase 2 — Soak

Stabilize temperature across board and activate flux. Long hold at moderate temperature.

| Parameter | Type | Description | Typical |
|-----------|------|-------------|---------|
| `target_temp_c` | float | Soak hold temperature | 160 °C |
| `tolerance_c` | float | Acceptable band around target | ±5 °C |
| `duration_s` | uint16 | Time to hold within tolerance | 90 s |
| `timeout_s` | uint16 | FAULT if total phase time exceeds this | 180 s |

Phase exits after `duration_s` of continuous time within `target ± tolerance`. The in-tolerance timer resets if temperature exits the band.

#### Phase 3 — Reflow

Rapid ramp to peak temperature; hold above liquidus long enough to fully melt solder.

| Parameter | Type | Description | Typical (SAC305) |
|-----------|------|-------------|------------------|
| `target_temp_c` | float | Peak reflow temperature | 250 °C |
| `ramp_rate_c_per_s` | float | Ramp rate from soak to peak | 2.0 °C/s |
| `liquidus_temp_c` | float | Temperature above which hold timer starts | 217 °C |
| `hold_above_liquidus_s` | uint16 | Time to hold above liquidus | 30 s |
| `max_peak_temp_c` | float | Hard ceiling — FAULT if exceeded | 265 °C |
| `timeout_s` | uint16 | FAULT if phase takes too long | 120 s |

Phase exits after `hold_above_liquidus_s` seconds above liquidus. Exits to FAULT if `max_peak_temp_c` is breached.

#### Phase 4 — Cooling

Heater off; fan on. Monitor descent. Some pastes are sensitive to rapid cooling.

| Parameter | Type | Description | Typical |
|-----------|------|-------------|---------|
| `exit_temp_c` | float | Profile complete when plate reaches this | 50 °C |
| `max_cool_rate_c_per_s` | float | Alarm if cooling faster than this | 6 °C/s |
| `fan_speed_pct` | uint8 | Fan PWM duty (0–100%) | 100% |
| `timeout_s` | uint16 | FAULT if plate has not cooled by this time | 600 s |

Phase exits when `measured_temp <= exit_temp_c`. Slow cooling on a 5 mm aluminum plate with a 5 V fan is expected; set timeout generously.

### 5.2 Profile Data Structure

```cpp
struct ReflowPhase {
    // Preheat
    float    preheat_target_c;
    float    preheat_ramp_c_per_s;
    uint16_t preheat_timeout_s;

    // Soak
    float    soak_target_c;
    float    soak_tolerance_c;
    uint16_t soak_duration_s;
    uint16_t soak_timeout_s;

    // Reflow
    float    reflow_target_c;
    float    reflow_ramp_c_per_s;
    float    reflow_liquidus_c;
    uint16_t reflow_hold_s;
    float    reflow_max_c;
    uint16_t reflow_timeout_s;

    // Cooling
    float    cooling_exit_c;
    float    cooling_max_rate_c_per_s;
    uint8_t  cooling_fan_pct;
    uint16_t cooling_timeout_s;
};

struct ReflowProfile {
    char         name[24];
    uint8_t      version;
    bool         read_only;        // true for factory profiles
    ReflowPhase  phase;
};
```

### 5.3 Built-in Factory Profiles

| Profile | Paste type | Soak | Peak | Liquidus |
|---------|-----------|------|------|---------|
| `SAC305` | Sn96.5/Ag3/Cu0.5 (lead-free) | 160 °C / 90 s | 250 °C | 217 °C |
| `SnPb` | Sn63/Pb37 (leaded eutectic) | 150 °C / 60 s | 210 °C | 183 °C |
| `LowTemp` | BiSn or similar | 130 °C / 60 s | 165 °C | 138 °C |

Factory profiles are stored in flash and marked `read_only = true`. The UI does not allow editing them directly — the user clones a factory profile to create a user profile.

### 5.4 Moving Setpoint (Ramp Control)

During Preheat and the Reflow ramp, the PI controller does not receive the final target as its setpoint all at once. Instead, a **moving setpoint** advances at the configured ramp rate each control tick:

```cpp
float new_setpoint = prev_setpoint + ramp_rate_c_per_s * dt_s;
setpoint = min(new_setpoint, phase_target_c);
```

This gives the PI loop a reachable, continuously-advancing target. Without it, a step input to target would cause the integrator to wind up at maximum power and produce significant overshoot before settling.

---

## 6. Temperature Control

### 6.1 Sensor Fusion

Before each PI cycle, both thermocouple readings are processed:

1. Read both MAX31855 modules via SPI; check fault flags from each.
2. If a module reports any fault (open, short-VCC, short-GND), flag that sensor as **invalid** and log the fault type.
3. If both sensors are valid: use TC1 as the control input. Display both.
4. If only TC1 is valid: continue with a `SENSOR_WARN` flag visible on screen; buzzer double-beep.
5. If only TC2 is valid: continue with TC2 as control input (demoted to primary); warn.
6. If neither is valid: trigger **FAULT** immediately.
7. If both are valid but differ by more than `sensor_diverge_warn_c`: display warning.
8. If both are valid but differ by more than `sensor_diverge_fault_c`: trigger **FAULT**.

### 6.2 PI Controller

A PI (proportional-integral) controller without a derivative term.

**Why no D term:**

The aluminum plate and PTC heater assembly has a large thermal time constant (seconds to tens of seconds). Systems with slow dynamics gain almost nothing from derivative action — the D term would be multiplying a nearly-zero rate-of-change and contributing negligible output. Conversely, it would amplify any high-frequency noise present in thermocouple readings (quantization noise, electrical interference), creating unnecessary output chatter on the SSR. The moving-setpoint ramp scheme (Section 5.4) already prevents the overshoot scenario that D is most commonly cited to solve. A clean PI implementation is easier to autotune and explain to users, and the code structure makes adding D trivial if the decision is revisited.

**Discrete-time PI equations:**

```
error(k)       = setpoint(k) - temp(k)
integral(k)    = integral(k-1) + error(k) * dt
output(k)      = Kp * error(k) + Ki * integral(k)
output(k)      = clamp(output(k), 0.0f, 1.0f)
```

**Anti-windup:** Conditional integration — the integral only accumulates when the output is not saturated, or when the accumulated integral is driving output away from saturation:

```cpp
bool at_max = (output >= 1.0f && error > 0.0f);
bool at_min = (output <= 0.0f && error < 0.0f);
if (!at_max && !at_min) {
    integral += error * dt;
}
```

**Loop timing:** The PI loop runs at exactly 100 ms using `vTaskDelayUntil()`. The `dt` constant is 0.1 s. Consistent timing is essential for the integral term to have physical meaning.

### 6.3 SSR Time-Proportioning

The SSR is not switched at audio frequencies. Instead, a fixed time window is divided into ON and OFF periods proportional to the PI output:

```
window_ms = 2000        // 2-second window (configurable)
on_ms     = output * window_ms
off_ms    = window_ms - on_ms
```

At the start of each window: assert SSR ON for `on_ms`, then de-assert for `off_ms`. Use `esp_timer` for sub-millisecond precision on SSR transitions.

The 2-second default gives 0.5 Hz switching frequency — well within the capability of any SSR and appropriate for the plate's thermal time constant.

At very low output (< 5%), on_ms may fall below the SSR's minimum reliable on-time. Clamp minimum on_ms to the SSR's specification (typically 8–20 ms for zero-crossing SSRs), or treat output < 3% as 0%.

### 6.4 Autotune — Relay Feedback Method

The relay-feedback (Åström-Hägglund) method forces the system to oscillate at its natural frequency, then derives PI gains from the oscillation characteristics.

**Procedure:**

1. User initiates autotune from the Config menu. Plate must be at a stable ambient temperature, unloaded.
2. Firmware sets the plate to a target autotune temperature (default 120 °C, configurable). Wait for temperature to stabilize within ±2 °C for 30 s.
3. Switch control to relay mode: if `temp < setpoint`, output = relay_amplitude (default 80%); if `temp > setpoint`, output = 0%.
4. The plate will oscillate. Record peaks and troughs of the temperature waveform.
5. After at least 3 complete oscillation cycles, compute:
   - `Tu` = average oscillation period (seconds)
   - `Au` = average peak-to-trough amplitude (°C)
   - `d` = relay amplitude (0.8 in this case)
   - `Ku` = (4 × d) / (π × Au) — ultimate gain
6. Apply Ziegler-Nichols PI rules: `Kp = 0.45 × Ku`, `Ki = Kp / (0.85 × Tu)`
7. Display computed Kp and Ki with a confirmation screen. User can accept (saves to config) or discard.

**Important autotune caveats:**

- Run autotune with the plate empty (no PCB) and at steady state.
- The plate's thermal behavior at 120 °C may differ from behavior at 250 °C (heater efficiency, PTC resistance). Autotune at multiple setpoints and store a lookup table if single-point tuning proves insufficient.
- Ziegler-Nichols tends to produce aggressive gains; if post-tune response has excessive oscillation, multiply Kp by 0.7 as a starting de-rating.

---

## 7. User Interface

### 7.1 Display Orientation & Coordinate System

The ST7789VW is configured in landscape mode via the `MADCTL` register:
- **Width:** 320 px
- **Height:** 240 px
- Origin (0,0) at top-left in landscape.

Set `TFT_ROTATION 1` in `TFT_eSPI` User_Setup.h for 90° rotation.

### 7.2 Run Screen Layout (320×240)

```
┌──────────────────────────────────────────────────────────────────────┐
│ ●REFLOW  [PREHEAT]──●[REFLOW]──[COOLING]            02:14           │  ← 20px header bar
├──────────────────────────────────────────────────────────────────────┤
│ Setpt  235.0°C    T1  231.4°C    T2  232.1°C    ▮▮▮▮▮▯▯  78%       │  ← 24px data row
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│ °C  260─────────────────────────────── ·· ·· ·· ·· ·· ·· (setpt)  │
│     240─────────────────────── ╭───────                            │
│     220──────────────── ╭─────╯                                    │  ← 160px graph area
│     180──────── ╭───────╯                                          │
│     100─────────────────────────────────────────────────────────── │
│          └──────────────────────────────────────────── time →      │
│            :00        :30       1:00       1:30       2:00         │
├──────────────────────────────────────────────────────────────────────┤
│ [L: — ]  [R: Hold to E-STOP]                                        │  ← 16px hint bar
└──────────────────────────────────────────────────────────────────────┘
```

- Phase progress indicator in the header uses filled/hollow circles connected by lines.
- Active phase name displayed in bold.
- Power bar: 8-segment indicator left of percentage.
- Graph: solid line for T1, dashed for setpoint, thin line for T2. Phase transition marked with vertical tick.
- Hint bar at the bottom shows current encoder actions for discoverable navigation.

### 7.3 Idle Screen Layout

```
┌──────────────────────────────────────────────────────────────────────┐
│                      ESP32 HOT PLATE                                 │
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│    Profile:  ◄ SAC305 ►         T1:  24.3°C    T2:  24.1°C         │
│                                                                      │
│    ╔════════════════╗   ╔═════════════════╗                         │
│    ║   ▶  START     ║   ║   ⚙  CONFIG     ║                         │
│    ╚════════════════╝   ╚═════════════════╝                         │
│                                                                      │
│    Last run:  SAC305  — 2 runs ago  — Status: COMPLETE              │
│                                                                      │
├──────────────────────────────────────────────────────────────────────┤
│ [L: Change profile]  [R: Select]                                     │
└──────────────────────────────────────────────────────────────────────┘
```

### 7.4 Fault Screen Layout

```
┌──────────────────────────────────────────────────────────────────────┐
│▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓  !! FAULT !!  ▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓│
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│         THERMAL RUNAWAY DETECTED                                     │
│         Temperature exceeded setpoint by > 15°C                     │
│                                                                      │
│         T1:  289°C           T2:  291°C                             │
│         Heater:  ■ OFF       Fan:  ■ OFF                            │
│                                                                      │
│         ─────────────────────────────────────                       │
│         Press RIGHT encoder to acknowledge                           │
│         and return to IDLE.                                          │
│                                                                      │
├──────────────────────────────────────────────────────────────────────┤
│                          [R: Acknowledge]                            │
└──────────────────────────────────────────────────────────────────────┘
```

Fault screen renders with a red/orange header bar. Buzzer runs continuous fast beep until acknowledged.

### 7.5 Encoder Navigation Model

| Encoder | Rotate | Short press | Long press (>800 ms) |
|---------|--------|-------------|----------------------|
| Left (A) | Scroll / change profile / move cursor | Enter submenu / confirm selection | Back / cancel / exit edit |
| Right (B) | Adjust highlighted value | Enter edit mode / advance field | Emergency stop (run) / Factory reset (config, 2× confirm) |

**Both encoders held simultaneously for 2 seconds:** Hard emergency stop from any screen. SSR off, fan off, FAULT state entered.

### 7.6 Number Editing

When a numeric parameter is highlighted for editing:
- Rotating **Left encoder** moves the edit cursor left/right across digits.
- Rotating **Right encoder** increments/decrements the digit under the cursor with wrap-around (9 → 0 → 1).
- Short-pressing **Left encoder** confirms the value and advances to the next parameter.
- Long-pressing **Left encoder** cancels all edits and restores the previous values.

Edited digits are shown with an underline cursor. Values are validated on confirm (e.g., soak temp must be less than reflow peak temp); invalid values are rejected with a brief warning indicator.

### 7.7 Menu Structure

```
IDLE
├── ▶ Start Run ──► [confirm → PREHEAT]
├── ◄► Select Profile
│       └── [scroll list: factory + user profiles]
├── ⚙ Configure
│   ├── Edit Profile
│   │   ├── [select user profile]
│   │   └── [edit each phase parameter, one screen per phase]
│   ├── New Profile
│   │   └── [clone from selected profile → rename → edit]
│   ├── Delete Profile
│   │   └── [select user profile → confirm]
│   ├── PI Parameters
│   │   ├── Kp
│   │   ├── Ki
│   │   └── Window Period (ms)
│   ├── Autotune
│   │   └── [guided wizard: stabilize → oscillate → compute → confirm]
│   ├── Sensor Settings
│   │   ├── T1 Offset (°C, calibration trim)
│   │   ├── T2 Offset (°C, calibration trim)
│   │   ├── Diverge Warning (°C)
│   │   └── Diverge Fault (°C)
│   ├── Safety Limits
│   │   ├── Max Plate Temp (°C)
│   │   ├── Runaway Rate (°C/s)
│   │   └── Overshoot Fault Margin (°C)
│   ├── Display
│   │   ├── Brightness (%)
│   │   └── Graph Window (s)
│   └── Factory Reset ──► [double-confirm]
└── 📈 Last Run Review
        └── [scrollable graph of last run; both sensors + setpoint]
```

### 7.8 Post-Run Review

After `COMPLETE` or acknowledgment of `FAULT`, the user can enter the Last Run Review screen:

- Displays the full temperature graph from the run, with phase markers.
- Left encoder scrolls through the time axis.
- Right encoder toggles between showing T1 only, T2 only, or both overlaid.
- Summary statistics: peak temperature, actual peak overshoot vs. profile, total run time, fault code if applicable.
- Data persists until the next run starts (stored in `lastrun.bin`).

---

## 8. Safety Systems

Safety is a first-class concern. All safety checks run in the highest-priority task (`task_safety`, priority 5) and can preempt any other task, including the control loop.

When any FAULT condition is triggered:
1. SSR GPIO set LOW immediately (heater off).
2. Fan GPIO set LOW (off) — unless the FAULT was a runaway; in that case, keep fan on briefly to help dissipate heat.
3. `EVT_FAULT` posted to the system event group.
4. All tasks transition to safe idle on receipt of `EVT_FAULT`.
5. Buzzer begins continuous fast-beep pattern.
6. Display switches to Fault Screen.
7. System waits for user acknowledgment (right encoder press) before clearing fault and returning to IDLE.

### 8.1 Absolute Temperature Ceiling

If `measured_temp > max_plate_temp_c` (default 280 °C), trigger FAULT: `OVER_TEMP`.

This limit must be set above any profile's `reflow_max_c` (so normal operation never trips it), but below the SSR's and heater wiring's temperature ratings.

### 8.2 Rate-of-Rise Runaway

Every PI cycle, compute the temperature derivative:

```cpp
float rate = (temp_now - temp_prev) / dt;
```

If `rate > runaway_rate_threshold` (default 10 °C/s) AND heater output is at or below 50%, trigger FAULT: `THERMAL_RUNAWAY`. A high rise rate with low heater power indicates an uncontrolled energy source (SSR stuck on, insulation failure).

If `rate > runaway_rate_threshold` with heater at high power (expected during ramp phases), do not fault — this is normal preheat behavior. The safety check qualifies on heater power level.

### 8.3 Setpoint Overshoot Fault

If `measured_temp > setpoint + overshoot_fault_margin_c` (default 15 °C) for more than `overshoot_fault_timeout_s` (default 5 s), trigger FAULT: `OVERSHOOT`. This catches stuck-on SSR or incorrect PI gains.

### 8.4 Phase Timeout

Each phase has a `timeout_s` parameter. If the phase duration exceeds the timeout without completing its exit condition, trigger FAULT: `PHASE_TIMEOUT`. This catches undersized heaters, poor thermal contact, or PI gains too conservative to reach temperature.

### 8.5 Sensor Faults

- MAX31855 fault flags (open, short-VCC, short-GND) are checked every sensor cycle.
- Single-sensor fault: `SENSOR_WARN` (logged, displayed, audible beep; continue with one sensor).
- Dual-sensor fault: FAULT: `SENSOR_FAIL` (cannot control without measurement).
- Sensor divergence exceeding `sensor_diverge_fault_c` (default 20 °C): FAULT: `SENSOR_DIVERGE`.
- SPI communication failure (all-0xFF / all-0x00 response): treat as sensor fault.

### 8.6 Emergency Stop Inputs

| Trigger | Response |
|---------|----------|
| Right encoder long-press during run | Graceful stop: heater off, transition to COOLING phase |
| Both encoders held 2 s | Hard E-STOP: SSR off, fan off, FAULT state |
| Watchdog timer expiry | MCU reset; SSR off via pull-down resistor before firmware restarts |

### 8.7 Watchdog Timer

`esp_task_wdt` is configured with a 500 ms timeout. `task_safety` calls `esp_task_wdt_reset()` each cycle (100 ms period). If `task_safety` fails to execute within 500 ms (runaway loop, deadlock, stack overflow), the watchdog resets the MCU. The SSR defaults LOW on reset via the pull-down resistor.

### 8.8 Power-Loss Recovery

NVS holds a single flag: `run_in_progress` (bool). It is set when a run starts and cleared when it ends (COMPLETE or acknowledged FAULT). On boot, if `run_in_progress` is true, the firmware:

1. Immediately asserts SSR GPIO LOW (belt-and-suspenders with the pull-down).
2. Clears the `run_in_progress` flag.
3. Boots to IDLE state.
4. Displays a non-blocking banner: `POWER LOSS DURING PREVIOUS RUN`.

It does not attempt to resume the run.

### 8.9 PTC Hardware Safety (Intrinsic)

As noted in Section 2.3, the PTC heaters self-limit at their Curie temperature. Even if the SSR is driven at 100% indefinitely, the heaters cannot deliver unlimited power above their Curie point. This is a physical, firmware-independent safety layer. It does not replace firmware interlocks — a firmware bug could still result in prolonged high-but-not-maximum power application — but it provides a meaningful backstop against catastrophic overtemperature.

---

## 9. Configuration & Calibration

### 9.1 PI Parameters

| Parameter | Type | Description | Default |
|-----------|------|-------------|---------|
| `kp` | float | Proportional gain | Set by autotune |
| `ki` | float | Integral gain | Set by autotune |
| `window_ms` | uint16 | SSR time-proportioning window | 2000 ms |

If autotune has not been run, the firmware ships with conservative defaults (e.g., Kp=2.0, Ki=0.05). These will be slow but stable and should be replaced by autotune before regular use.

### 9.2 Sensor Calibration Offsets

Each thermocouple can have a fixed DC offset applied:

```cpp
float calibrated = raw_temp_c + offset_c;
```

Determine offset by placing a calibrated reference sensor (e.g., accurate thermometer or second calibrated thermocouple) on the plate surface and adjusting until they agree. Offsets are stored in config.json and survive firmware updates.

### 9.3 Safety Limits

| Parameter | Default | Notes |
|-----------|---------|-------|
| `max_plate_temp_c` | 280 °C | Must exceed all profile peaks by at least 20 °C |
| `runaway_rate_c_per_s` | 10 °C/s | Rate threshold for runaway detection |
| `overshoot_fault_margin_c` | 15 °C | Overshoot above setpoint before FAULT |
| `overshoot_fault_timeout_s` | 5 s | Duration of overshoot before FAULT |
| `sensor_diverge_warn_c` | 10 °C | Sensor disagreement warning threshold |
| `sensor_diverge_fault_c` | 20 °C | Sensor disagreement FAULT threshold |

### 9.4 Display Settings

| Parameter | Default |
|-----------|---------|
| `brightness_pct` | 80% |
| `graph_window_s` | 300 s (5 min) |
| `temp_unit` | °C |

---

## 10. Pinout Reference

All SPI devices share one SPI2 bus. Dedicated CS lines per device.

| Signal | GPIO | Direction | Device | Notes |
|--------|------|-----------|--------|-------|
| SPI MOSI | 6 | Out | All SPI | |
| SPI MISO | 5 | In | All SPI | |
| SPI SCLK | 4 | Out | All SPI | |
| TC1 CS | 7 | Out | MAX31855 #1 | Active LOW |
| TC2 CS | 10 | Out | MAX31855 #2 | Active LOW |
| Display CS | 20 | Out | ST7789VW | Active LOW |
| Display DC | 21 | Out | ST7789VW | Data=HIGH, Cmd=LOW |
| Display RST | 1 | Out | ST7789VW | Active LOW |
| Display BL | 0 | Out (PWM) | ST7789VW | LEDC channel 0 |
| SSR Control | 3 | Out | Heater SSR | 10kΩ pull-down to GND |
| Fan Control | 11 | Out (PWM) | MOSFET gate | LEDC channel 1 |
| Piezo | 12 | Out (PWM) | Piezo buzzer | LEDC channel 2; 100Ω series |
| ENC_A CLK | 13 | In | Left encoder | 10kΩ pull-up; interrupt |
| ENC_A DT | 14 | In | Left encoder | 10kΩ pull-up; interrupt |
| ENC_A SW | 15 | In | Left encoder btn | 10kΩ pull-up |
| ENC_B CLK | 16 | In | Right encoder | 10kΩ pull-up; interrupt |
| ENC_B DT | 17 | In | Right encoder | 10kΩ pull-up; interrupt |
| ENC_B SW | 18 | In | Right encoder btn | 10kΩ pull-up; also USB D− if USB used |

**GPIO notes:**
- GPIO 18 doubles as USB D− on the C3. If you use the native USB Serial/JTAG for programming, do not assign GPIO 18 to ENC_B SW — shift it to GPIO 19 (USB D+) or reconsider if you need both USB and the encoder. If programming via an external UART adapter, GPIO 18 and 19 are free.
- GPIO 2, 8, 9 are strapping pins. They have been avoided in this pinout.
- GPIO 0: has a weak pull-up at boot (affects LEDC channel 0). This is fine for the display backlight (backlight starts at max briefly on boot).
- All 22 GPIO are accounted for in this pinout with no conflicts (assuming external UART programmer).

---

## 11. Build & Development Environment

### 11.1 Toolchain

- **IDE:** VS Code with PlatformIO extension
- **Platform:** `espressif32` (ESP32-C3)
- **Framework:** Arduino (on ESP-IDF 5.x)
- **Language:** C++17

`platformio.ini`:
```ini
[env:esp32-c3]
platform = espressif32
board = esp32-c3-devkitm-1
framework = arduino
board_build.partitions = partitions_custom.csv
monitor_speed = 115200
lib_deps =
    bodmer/TFT_eSPI
    madhephaestus/ESP32Encoder
    adafruit/Adafruit MAX31855 library
    bblanchon/ArduinoJson
```

A custom partition table (`partitions_custom.csv`) is needed to allocate space for LittleFS alongside the app. A typical split: 1 MB app OTA_0, 1 MB app OTA_1, 2 MB LittleFS.

### 11.2 Proposed Project Structure

```
esp32-hot-plate/
├── src/
│   ├── main.cpp
│   ├── control/
│   │   ├── pi_controller.hpp / .cpp
│   │   ├── autotune.hpp / .cpp
│   │   └── ssr_driver.hpp / .cpp
│   ├── sensors/
│   │   ├── max31855.hpp / .cpp
│   │   └── sensor_manager.hpp / .cpp
│   ├── profile/
│   │   ├── reflow_profile.hpp / .cpp
│   │   └── profile_runner.hpp / .cpp
│   ├── safety/
│   │   └── safety_monitor.hpp / .cpp
│   ├── ui/
│   │   ├── display.hpp / .cpp
│   │   ├── encoder.hpp / .cpp
│   │   ├── buzzer.hpp / .cpp
│   │   └── screens/
│   │       ├── run_screen.hpp / .cpp
│   │       ├── idle_screen.hpp / .cpp
│   │       ├── config_menu.hpp / .cpp
│   │       ├── fault_screen.hpp / .cpp
│   │       └── review_screen.hpp / .cpp
│   └── storage/
│       └── nvs_store.hpp / .cpp
├── include/
│   ├── shared_types.hpp        # SensorData_t, ControlOutput_t, SystemEvent_t, etc.
│   └── config_defaults.hpp     # Compile-time defaults
├── data/                       # LittleFS filesystem image (factory profiles as JSON)
├── test/
│   ├── test_pi/               # PI math unit tests (native env)
│   └── test_profile/          # Phase transition logic tests
├── partitions_custom.csv
├── platformio.ini
└── WIKI.md
```

### 11.3 Disabling Wi-Fi/Bluetooth

The ESP32-C3 RF subsystem must be fully disabled — not just unused. Two layers:

**Layer 1 — sdkconfig / menuconfig (ESP-IDF build-time):**
In `sdkconfig.defaults` or via menuconfig:
```
CONFIG_ESP_WIFI_ENABLED=n
CONFIG_BT_ENABLED=n
CONFIG_ESP_COEX_ENABLED=n
```

In PlatformIO, add to `platformio.ini`:
```ini
board_build.cmake_extra_args = -DCONFIG_ESP_WIFI_ENABLED=0 -DCONFIG_BT_ENABLED=0
```

**Layer 2 — runtime (belt-and-suspenders):**
In `app_main()` / `setup()`, explicitly call:
```cpp
esp_wifi_stop();
esp_wifi_deinit();
// BT is not initialized if CONFIG_BT_ENABLED=n, so no bt_deinit needed
```

With both layers, the RF subsystem consumes no power and emits no RF. The build will also be smaller.

### 11.4 TFT_eSPI Configuration

Create `User_Setup.h` (or use the PlatformIO build flags method):
```cpp
#define ST7789_DRIVER
#define TFT_WIDTH  240
#define TFT_HEIGHT 320
#define TFT_ROTATION 1          // Landscape: 320×240
#define TFT_MOSI 6
#define TFT_SCLK 4
#define TFT_CS   20
#define TFT_DC   21
#define TFT_RST  1
#define TFT_BL   0
#define TFT_BACKLIGHT_ON HIGH
#define SPI_FREQUENCY  40000000  // 40 MHz — conservative; test up to 80 MHz
#define SPI_READ_FREQUENCY  6000000
#define SUPPORT_TRANSACTIONS    // Required for shared SPI bus
```

`SUPPORT_TRANSACTIONS` is critical because the SPI bus is shared with the MAX31855 modules. Without it, TFT_eSPI will not properly de-assert CS between operations.

### 11.5 Testing Strategy

| Test type | Environment | What it covers |
|-----------|-------------|----------------|
| Unit tests | PlatformIO native | PI math, anti-windup, phase exit conditions, sensor fusion logic, safety thresholds |
| Hardware-in-loop | ESP32-C3 + logic analyzer | SSR timing accuracy, SPI bus sharing, encoder debounce |
| Bench test (no mains) | Low-voltage dummy load | Full firmware integration without mains risk — use a 12V/5W resistor driven through a low-voltage relay |
| Thermal test | Full hardware, mains | Run built-in profiles with an IR thermometer and data logger for ground-truth comparison; validate PI response |
| Fault injection | Full hardware | Disconnect TC1/TC2 mid-run; verify correct FAULT state transitions |

---

## 12. Known Constraints & Future Work

### 12.1 ESP32-C3 Single-Core Constraints

All tasks share one 160 MHz RISC-V core. The most time-sensitive operations are:

- SPI display transfers: mitigate with DMA + dirty-region rendering.
- Encoder interrupts: service with ISRs; push events to a queue for the UI task to process.
- SSR edge timing: use `esp_timer` (hardware timer, not FreeRTOS tick) for sub-millisecond SSR on/off edges.

If performance is marginal in testing, reduce the UI frame rate (from 30 fps to 15 fps) before attempting architectural changes.

### 12.2 Plate Heater Coverage and Hot Spots

Three 70×70 mm heaters on a 100×150 mm plate nearly cover the full area, but the specific arrangement matters for temperature uniformity. Uneven contact or gaps will create hot spots above heaters and cold spots between them. Recommend:

- Use thermally conductive paste between each heater and the plate underside.
- During initial commissioning, map the plate surface temperature with an IR thermometer or thermal camera to identify hot spots.
- The 5 mm aluminum plate thickness helps spread heat but is thin; a thicker plate (8–10 mm) would improve uniformity at the cost of thermal lag.

### 12.4 GPIO 18 / USB Conflict

If using the ESP32-C3's native USB Serial/JTAG for programming, GPIO 18 (ENC_B SW in this pinout) conflicts with USB D−. Options:

1. Use an external USB-to-UART adapter for programming (frees GPIO 18/19 entirely).
2. Move ENC_B SW to an available GPIO (e.g., GPIO 9, a strapping pin — acceptable after boot).
3. Accept that USB programming is unavailable in the final hardware and use UART only.

### 12.5 Future Feature Candidates

- **Gain scheduling:** Different Kp/Ki values at different temperature ranges to compensate for the PTC's nonlinear power curve as it approaches Curie temperature.
- **Fan speed curve:** Variable fan PWM during cooling based on current plate temperature (faster at high temp, slower near exit temp to avoid overshoot below exit threshold).
- **Additional profile phases:** Some profiles specify a secondary ramp-and-hold; making the phase count configurable (2–6 phases) would support these.
- **Board temperature monitoring:** Use the ESP32-C3's internal temperature sensor to warn if the electronics are overheating from plate radiated heat.
- **Run log history:** Store the last N run summaries (not full telemetry — just peak temp, profile name, duration, result) for a quick history view.
- **Thermocouple type selection:** Switching to MAX31856 modules would allow J, T, E, or N type thermocouples without hardware changes.

---

*Last updated: 2026-05-15*
