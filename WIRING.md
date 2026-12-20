# ECOnova Wiring & Hardware Guide

Exact wiring, power layout, and quick troubleshooting matching [`ECOnova/ECOnova.ino`](ECOnova/ECOnova.ino) and [`ECOnova_Cam/ECOnova_Cam.ino`](ECOnova_Cam/ECOnova_Cam.ino).

---

## 1. Power Architecture

```text
12 V Battery (+) ──┬──► L298N #1 (12V / VMS)   [Rear paddle motors]
                   ├──► L298N #2 (12V / VMS)   [Front ramp motors]
                   └──► 5 V Buck Converter (≥ 3 A)
                              ├──► ESP32 DevKit   (5V / VIN)
                              ├──► ESP32-CAM      (5V)
                              └──► HC-SR04        (VCC)

12 V Battery (-) ──┴──► COMMON GROUND (tie ALL GNDs together:
                         battery -, both L298Ns, buck -, DevKit GND,
                         ESP32-CAM GND, HC-SR04 GND, MPU6050 GND)
```

> **Important:** Remove all **4 jumpers** on `ENA`/`ENB` across both L298N boards so the ESP32 can control motor speed with PWM. If you use the external 5 V buck converter, keep the L298N `5V` jumpers removed too (or leave L298N `5V` outputs disconnected from the ESP32).

---

## 2. Main ESP32 DevKit (`WROOM-32`) Pinout

### L298N #1 — Rear Paddle Wheels
| L298N Pin | ESP32 GPIO | Motor Output |
| --- | --- | --- |
| `ENA` | `GPIO 13` | Left paddle PWM (remove jumper) |
| `IN1` | `GPIO 27` | Left paddle direction (`OUT1/OUT2`) |
| `IN2` | `GPIO 26` | Left paddle direction (`OUT1/OUT2`) |
| `IN3` | `GPIO 25` | Right paddle direction (`OUT3/OUT4`) |
| `IN4` | `GPIO 33` | Right paddle direction (`OUT3/OUT4`) |
| `ENB` | `GPIO 32` | Right paddle PWM (remove jumper) |

### L298N #2 — Front Conveyor Ramp
| L298N Pin | ESP32 GPIO | Motor Output |
| --- | --- | --- |
| `ENA` | `GPIO 23` | Ramp motor A PWM (remove jumper) |
| `IN1` | `GPIO 22` | Ramp motor A direction (`OUT1/OUT2`) |
| `IN2` | `GPIO 21` | Ramp motor A direction (`OUT1/OUT2`) |
| `IN3` | `GPIO 19` | Ramp motor B direction (`OUT3/OUT4`) |
| `IN4` | `GPIO 18` | Ramp motor B direction (`OUT3/OUT4`) |
| `ENB` | `GPIO 14` | Ramp motor B PWM (remove jumper) |

*(If any motor spins backward, change its `invert` value from `false` to `true` in `ECOnova.ino` lines 59–62.)*

### HC-SR04 Ultrasonic Sensor (Trash Box Fill Level)
| HC-SR04 Pin | Connection | Notes |
| --- | --- | --- |
| `VCC` | `5V` buck | Needs `5 V` for reliable readings |
| `GND` | `GND` | Common ground |
| `TRIG` | **`GPIO 16`** | Direct connection is safe |
| `ECHO` | **`GPIO 34`** *(via divider!)* | **`GPIO 34` is 3.3 V max — NEVER wire `ECHO` directly** |

```text
HC-SR04 ECHO (5 V) ───[ 1 kΩ ]───┬───► ESP32 GPIO 34  (~3.3 V safe)
                                 │
                             [ 2 kΩ ]
                                 │
GND                ──────────────┴───► ESP32 GND
```

- Mounted vertically looking **straight down** into the trash box.
- Calibration constants in `ECOnova.ino`: `EMPTY_DISTANCE_CM = 10.7` (`0%`), `FULL_DISTANCE_CM = 3.0` (`100%`), `FULL_PERCENT = 100`, `RESET_PERCENT = 75`.

### MPU6050 IMU (Blue GY-521 Module)
| GY-521 Pin | ESP32 Pin | Notes |
| --- | --- | --- |
| `VCC` | **`5V` / `VIN`** *(recommended)* | Most blue GY-521 boards have a 3.3 V regulator that needs `5 V` (use `3V3` only if your board has no regulator) |
| `GND` | `GND` | Common ground |
| `SDA` | **`GPIO 5`** | Auto-recovers & tolerates swapped `5`/`15` |
| `SCL` | **`GPIO 15`** | Auto-recovers & tolerates swapped `5`/`15` |

> **Watch out:** On the 8-pin GY-521 header, the order is:
> `VCC` · `GND` · **`SCL`** · **`SDA`** · `XDA` · `XCL` · `AD0` · `INT`
> Connect to **`SCL` and `SDA`** — **not** `XCL` and `XDA`. Mount the board flat with the **X arrow pointing forward** (toward the ramp) and **Z pointing up**.

---

## 3. ESP32-CAM (`AI-Thinker`)

- **On the boat:** Only connect **`5V`** (from a steady 5 V buck regulator) and **`GND`**. No wires go to the main ESP32 DevKit.
- **Static IP:** `http://192.168.4.100:81/stream` (joins the `ECOnova` AP automatically).
- **Flashing:**
  - *ESP32-CAM-MB USB board:* plug in USB and upload **`ECOnova_Cam.ino`** with board **`AI Thinker ESP32-CAM`**.
  - *FTDI adapter:* `TX → U0R`, `RX → U0T`, `5V → 5V`, `GND → GND`, jumper **`GPIO 0 → GND`**, press `RESET`, upload, then **remove the `GPIO 0` jumper** and press `RESET`.

---

## 4. Quick Troubleshooting

| Symptom | Cause | Fix |
| --- | --- | --- |
| Motor spins the wrong way | Polarity reversed | Flip `false` → `true` for that motor in `ECOnova.ino` lines 59–62 |
| Ramp won't start (`Locked: waiting for HC-SR04`) | Sensor not reading or unplugged | Check `TRIG=16`, `ECHO=34` divider, or toggle off **Stop when full** to bench-test |
| `MPU6050 not found` even though LED is ON | Regulator dropout on `3V3` or wrong pins | Move `VCC` to **`5V` / `VIN`**, verify wires are on **`SCL`/`SDA`** (not `XCL`/`XDA`), check `GND` |
| Serial monitor says `Pins: G5=OPEN` | Loose/broken wire or unsoldered header | Reseat or solder the jumper pin on `GPIO 5` / `GPIO 15` |
| Camera offline | No power or not joined AP | Confirm `5V` buck power, `GPIO 0` jumper removed, and main ESP32 AP **`ECOnova`** is running |
| Video lags badly | Running old `VGA` firmware | Reflash [`ECOnova_Cam/ECOnova_Cam.ino`](ECOnova_Cam/ECOnova_Cam.ino) (`320×240` QVGA, `TCP_NODELAY`) |
| Phone browser shows `No response from boat` | Phone switched back to mobile data | Turn off mobile data / "switch automatically" and reconnect to Wi-Fi **`ECOnova`** (`cleanboat123`), then open `http://192.168.4.1` |
