# ECOnova Upgrades & Engineering Roadmap

A practical, build-ready guide to taking **ECOnova** from a reliable remote-controlled river cleaner to an autonomous environmental monitoring boat. Every pin assignment below is matched to the current [`ECOnova/ECOnova.ino`](ECOnova/ECOnova.ino) firmware so nothing collides with existing motors or sensors.

---

## 1. ESP32 Pin & Bus Budget

### Already Used (`ECOnova.ino`)
| Subsystem | ESP32 GPIOs | Notes |
| --- | --- | --- |
| L298N #1 (Left & Right paddles) | `13, 27, 26, 32, 25, 33` | PWM on `13` (ENA), `32` (ENB) |
| L298N #2 (Ramp motors A & B) | `23, 22, 21, 14, 19, 18` | PWM on `23` (ENA), `14` (ENB) |
| HC-SR04 (Trash box level) | `16` (TRIG), `34` (ECHO) | `34` uses 1 kΩ / 2 kΩ divider |
| MPU6050 (IMU I²C bus) | `5` (SDA), `15` (SCL) | Shared bus — supports extra I²C sensors |

### Free & Safe While Wi-Fi Is On
| Pin / Bus | Type | Best For |
| --- | --- | --- |
| **`GPIO 35`** | ADC1, input-only | **12 V battery voltage divider** |
| **`GPIO 36` (`VP`)** | ADC1, input-only | TDS / turbidity / analog water sensor |
| **`GPIO 39` (`VN`)** | ADC1, input-only | JSN-SR04T ECHO (via divider) or leak sensor |
| **`GPIO 4`** | Digital I/O + PWM | `DS18B20` temp, LED MOSFET, servo gate, or HC-SR04 TRIG |
| **`GPIO 17`** | Digital I/O + UART2 TX | `JSN-SR04T` TRIG or `NEO-6M` GPS TX/RX |
| **`GPIO 2`** | Output after boot | Navigation LED MOSFET trigger (onboard LED pin) |
| **I²C (`GPIO 5 / 15`)** | Shared bus | `INA219`, `ADS1115`, `QMC5883L` compass, `SSD1306` OLED |

### Pins to Avoid
- **`GPIO 6–11`:** Connected to internal SPI flash — never use.
- **`GPIO 0, 12`:** Boot strapping pins — pulling them wrong prevents boot or flashing.
- **`GPIO 1, 3`:** USB Serial (`TX0` / `RX0`) — needed for debugging and uploading.
- **ADC2 pins (`0, 2, 4, 12–15, 25–27`):** Do **not** use `analogRead()` on them while Wi-Fi is active; stick to **ADC1** (`34, 35, 36, 39`).

---

## 2. Tier 1 — Software-Only Upgrades (Zero New Parts)

### 2.1 Auto-Straight Heading Hold
- **What it does:** Keeps ECOnova driving straight even with river current, wind, or slight motor speed differences between left and right paddles.
- **Files touched:** `ECOnova/ECOnova.ino`
- **How to build:**
  1. When `driveCmd == 'f'` (or `'b'`) begins, save `targetYaw = yawDeg;`.
  2. In `updateMotors()`, compute shortest signed error `err = wrap180(targetYaw - yawDeg)`.
  3. Apply a small proportional trim: `trim = constrain((int)(err * 2.5f), -45, 45);` (start with `kp = 2.5`).
  4. Balance the paddles: `left = drivePwm - trim; right = drivePwm + trim;` (flip signs if the boat curves harder instead of correcting).
  5. Disable trim during turns (`'l'` / `'r'`) and stop (`'s'`).
- **How to test:** Gently rotate the boat by hand while Forward is active — the outer paddle should automatically speed up to pull it back on heading.

### 2.2 Smooth Thumb Joystick & Curved Steering
- **What it does:** Adds proportional drag-to-steer control inside fullscreen camera mode so you can carve smooth arcs and control speed with one thumb.
- **Files touched:** `ECOnova/ECOnova.ino`, `preview/econova_preview.html`
- **How to build:**
  1. Add `int joyX = 0, joyY = 0; bool useJoy = false;` in `ECOnova.ino`.
  2. Add route `/api/joy?x=-100..100&y=-100..100` (calls `touchLink()` and sets `useJoy = true`).
  3. Mix differential thrust in `updateMotors()`:
     - `left = constrain((joyY + joyX) * 255 / 100, -255, 255)`
     - `right = constrain((joyY - joyX) * 255 / 100, -255, 255)`
  4. In the dashboard JS, draw a circular touch pad inside `.fsBoard`, send throttled updates every `80–100 ms`, and send `x=0&y=0` on `pointerup` / `pointercancel`.
  5. Clear `useJoy = false` whenever a D-pad button is pressed so both control modes coexist.
- **How to test:** Drag straight up for equal speed, diagonally for curved forward turns, and release to stop immediately.

### 2.3 Auto-Collect Mode & Trip Counter
- **What it does:** One-tap harvesting mode that drives forward slowly with the ramp running, pauses automatically at `100%` full, and tracks total collected boxes and active run time.
- **Files touched:** `ECOnova/ECOnova.ino`, `preview/econova_preview.html`
- **How to build:**
  1. Track `bool autoCollect = false; int boxesCollected = 0; unsigned long activeMs = 0;`.
  2. When enabled, set `driveCmd = 'f'`, `drivePct = 45`, `rampOn = true`.
  3. On rising edge of `binFull` (transition from `false` to `true`), increment `boxesCollected++`, set `rampOn = false`, `driveCmd = 's'`, and `autoCollect = false`.
  4. Add `auto` and `boxes` keys to `sendStatus()` and display a compact session counter in the dashboard.
- **How to test:** Trigger `100%` with the trash box sensor (hand over HC-SR04 at `3 cm`) and confirm both ramp and paddles stop and `boxesCollected` increments by `1`.

### 2.4 Screen Wake Lock & Live Camera Quality Switch
- **What it does:** Prevents your phone screen from dimming mid-drive and lets you toggle between smooth `QVGA` (`320×240`) and sharper `VGA` (`640×480`) without reflashing.
- **Files touched:** `ECOnova/ECOnova.ino`, `ECOnova_Cam/ECOnova_Cam.ino`
- **How to build:**
  1. Add a `/control?size=qvga|vga&q=10..30` HTTP handler on port `81` in `ECOnova_Cam.ino` calling `sensor_t *s = esp_camera_sensor_get(); s->set_framesize(...); s->set_quality(...);`.
  2. Add a small `HD / Smooth` toggle button in `.cam-hud` on `ECOnova.ino` that fetches `http://192.168.4.100:81/control?...`.
  3. Note: `navigator.wakeLock.request('screen')` requires HTTPS on mobile browsers; over plain HTTP (`192.168.4.1`) keep it wrapped in `try/catch` as a progressive enhancement.
- **How to test:** Switch between `Smooth` and `HD` while watching the live feed and confirm sharpness vs. frame rate changes instantly.

---

## 3. Tier 2 — Low-Cost Hardware Upgrades ($1–$10)

### 3.1 Live 12 V Battery Meter *(Highest Value Upgrade)*
- **What it does:** Shows real-time battery voltage and percentage in the top rail and warns you before the battery dies far from shore.
- **Parts:** Either **2× 1/4 W resistors (`100 kΩ` + `22 kΩ`)** + optional `0.1 µF` ceramic cap, **OR** a ready-made blue **`0–25V` DC Voltage Sensor** module.
- **Wiring (`GPIO 35` — safe with Wi-Fi):**
  ```text
  Option A (Resistors — safe up to ~18 V):
  Battery + (12 V) ───[ 100 kΩ ]───┬───► ESP32 GPIO 35
                                   │
                               [ 22 kΩ ]   (optional 0.1 µF cap across R2)
                                   │
  Battery - (GND)  ────────────────┴───► ESP32 GND

  Option B (0–25V Sensor Module):
  Screw terminals: VCC → Battery +, GND → Battery -
  Header pins:     S → ESP32 GPIO 35, - → ESP32 GND (leave + unconnected)
  ```
  > Never connect `12 V` directly to an ESP32 pin — it will permanently damage the chip.
- **Files touched:** `ECOnova/ECOnova.ino` (`sendStatus()` already includes `bm`, `bv`, `bs` JSON fields ready to populate!)
- **How to build:**
  1. Average 20 readings of `analogReadMilliVolts(35)` every `500 ms` to ignore motor PWM noise.
  2. Multiply by divider ratio:
     - `100 kΩ / 22 kΩ`: `ratio = (100.0 + 22.0) / 22.0 = 5.545`
     - `0–25V` module (`30 kΩ / 7.5 kΩ`): `ratio = 5.0`
  3. Map voltage to `%`:
     - **3S Li-ion / LiPo (`3× 18650`):** `12.6 V = 100%`, `11.1 V = 50%`, `9.9 V = 0%` (warn below `10.5 V`).
     - **12 V Lead-Acid (SLA):** `12.7 V = 100%`, `12.2 V = 50%`, `11.4 V = 0%` (warn below `11.8 V`).
  4. Calibrate once with a multimeter and adjust `ratio` by `actualV / measuredV`.
- **How to test:** Measure the battery terminals with a multimeter and confirm `bv` in `/api/status` matches within `±0.15 V`.

### 3.2 Front Obstacle Avoidance (`JSN-SR04T`)
- **What it does:** Automatically stops forward motion before hitting walls, docks, rocks, or riverbanks.
- **Parts:** Waterproof **`JSN-SR04T`** ultrasonic sensor + `1 kΩ` / `2 kΩ` voltage divider resistors.
- **Wiring:** `5V` → `5V buck`, `GND` → `GND`, `TRIG` → **`GPIO 17`**, `ECHO` → **`1 kΩ` → `GPIO 39` (`VN`) → `2 kΩ` → `GND`**.
- **Files touched:** `ECOnova/ECOnova.ino`
- **How to build:** Ping every `150 ms` (staggered away from the trash box HC-SR04 so sound echoes don't collide). When median distance `< 45 cm`, block `driveCmd == 'f'` while still allowing `'b'`, `'l'`, `'r'`, and `'s'`.
- **How to test:** Walk the boat toward a wall and verify it stops automatically ~`45 cm` away while still letting you reverse.

### 3.3 River Water Quality Monitoring (`TDS` + `DS18B20`, optional `pH` / Turbidity)
- **What it does:** Turns ECOnova into a live environmental research boat that measures water cleanliness (ppm TDS) and temperature while collecting trash.
- **Parts:**
  - Analog **TDS meter module** → **`GPIO 36` (`VP`)**, powered by `3.3 V` or `5 V` (use a divider if output can exceed `3.3 V`).
  - Waterproof **`DS18B20`** probe → **`GPIO 4`** with a **`4.7 kΩ` pull-up resistor** between data and `3.3 V`.
  - *(Optional)* Add an **`ADS1115`** 16-bit ADC on the shared I²C bus (**`GPIO 5 / 15`**) for **pH** and **turbidity** probes without running out of ESP32 ADC1 pins.
- **Files to add / touch:** Optional `ECOnova/WaterQuality.h` + `ECOnova/ECOnova.ino`
- **How to build:** Read temperature first (for TDS temperature compensation), sample TDS once per second, and append `temp` and `tds` keys to `sendStatus()` and a compact readout strip in the dashboard.
- **How to test:** Dip the probes into tap water vs. slightly salted water and verify temperature and ppm react smoothly.

### 3.4 Solar Panel Trickle Charger
- **What it does:** Extends run time on sunny water and tops up the battery between runs.
- **Parts:** Small **12 V / 10–20 W** monocrystalline panel + matching charge controller (PWM/MPPT for your exact battery chemistry — **never** wire a solar panel straight to Li-ion/LiPo without a proper charger/BMS).
- **Wiring:** Solar panel → charge controller solar input → controller battery terminals → boat 12 V battery (plus inline fuse).
- **How to test:** Place in sunlight with motors idle and verify battery voltage rises slightly on the live battery meter.

### 3.5 LED Navigation & Night Headlights
- **What it does:** Adds red (port), green (starboard), and white bow LEDs toggleable from the dashboard for evening visibility and clear heading orientation from shore.
- **Parts:** 5 mm / 12 V LED strip + **1× logic-level N-channel MOSFET** (e.g., `IRLZ44N` or `2N2222` NPN for small LEDs) + `220 Ω` gate resistor + `10 kΩ` pull-down.
- **Wiring:** **`GPIO 2`** → `220 Ω` → MOSFET gate (`10 kΩ` to `GND`); LED `-` → MOSFET drain; MOSFET source → `GND`; LED `+` → `12 V` (or `5 V`). **Do not power LED strips directly from a GPIO pin.**
- **Files touched:** `ECOnova/ECOnova.ino` (add `/api/lights?on=0|1` endpoint + header button).

### 3.6 Internal Moisture / Water Leak Alert
- **What it does:** Triggers an immediate red banner and phone alarm if water enters the electronics cylinder.
- **Parts:** Simple rain/water-drop sensor board (digital `DO` pin) or two bare copper probe wires at the lowest point of the housing.
- **Wiring:** `VCC` → `3.3 V`, `GND` → `GND`, `DO` → **`GPIO 39` (`VN`)** (or `GPIO 4` if unused).
- **Files touched:** `ECOnova/ECOnova.ino` (poll once per second; set `leak = 1` in `sendStatus()` and trigger the existing alert bar/beep).

---

## 4. Tier 3 — Advanced & Competition-Level Upgrades

### 4.1 GPS (`NEO-6M`) + Compass + Auto Return-to-Home (RTH)
- **What it does:** Saves your launch point automatically, plots live boat position, and steers back to shore when the trash box hits `100%`, battery is low, or Wi-Fi drops.
- **Parts:** `NEO-6M` / `M8N` GPS module (external ceramic antenna) + `QMC5883L` magnetometer.
- **Pin reassignment needed:**
  - Move HC-SR04 `TRIG` from `GPIO 16` → **`GPIO 4`** to free Hardware **`UART2`** (`GPIO 16` RX, `GPIO 17` TX) for GPS.
  - Attach `QMC5883L` to the existing shared I²C bus (**`GPIO 5 / 15`**, address `0x0D` — no conflict with MPU6050 `0x68`).
- **Files to add:** `ECOnova/GPS_Nav.h` (TinyGPS++ parser, haversine distance/bearing, launch-point save, RTH steering controller).
- **How to test:** Take the boat outdoors until GPS fix (`sats >= 5`), press **Save Home**, walk 15 m away, and test RTH steering direction on dry land before putting it in water.

### 4.2 Waypoint Patrol Mode
- **What it does:** Tap corners of a pond/river lane on an offline canvas map and let ECOnova sweep back and forth in a lawnmower pattern until the box fills or patrol finishes.
- **Depends on:** GPS + Compass (Section 4.1).
- **Files to add / touch:** `ECOnova/GPS_Nav.h` + route `/api/waypoints` in `ECOnova.ino` + offline map grid overlay in the dashboard.

### 4.3 Browser-Side AI Floating-Trash Detection
- **What it does:** Detects floating bottles, cans, and bags right on your phone or laptop using the live ESP32-CAM feed — **zero extra hardware needed on the boat**.
- **Files to add:** `ECOnova_AI/index.html` (standalone companion page served locally or opened on a laptop connected to `ECOnova` Wi-Fi).
- **How to build:**
  1. Grab frames from `http://192.168.4.100:81/stream` (already sends `Access-Control-Allow-Origin: *`).
  2. Run a lightweight cached model (**TensorFlow.js COCO-SSD** or **ONNX Runtime Web + YOLOv8n**) on your laptop/phone GPU.
  3. Draw bounding boxes over detected `bottle` / `cup` items.
  4. Optional: compute horizontal box offset and call `http://192.168.4.1/api/move?dir=l|f|r` to auto-steer toward trash!
- **Note:** Because ECOnova's Wi-Fi AP is offline, cache the model weights locally on the phone/laptop before heading to the river.

### 4.4 Long-Range Control (`300 m+`)
- **Option A — External Antenna ESP32:** Replace the DevKit with an **`ESP32-WROOM-32U` / `32UE`** board + waterproof `2.4 GHz` dipole antenna mounted high on the mast (easiest drop-in upgrade, ~3–4× range over open water).
- **Option B — Handheld ESP-NOW Remote:** Build a dedicated two-joystick controller with a second ESP32 and talk over connectionless **ESP-NOW** (`300–500 m` line-of-sight).
- **Files to add (Option B):** `ECOnova_Remote/ECOnova_Remote.ino` + ESP-NOW receiver callback in `ECOnova.ino`.

### 4.5 High-Efficiency Motor Drivers (`TB6612FNG` / `BTS7960`)
- **What it does:** `L298N` drops `~2 V` as heat (meaning your `12 V` motors only see `~10 V` and run hot). Switching to MOSFET-based drivers boosts torque, cuts heat inside the sealed cylinder, and extends battery life by **15–25%**.
- **Drop-in options:**
  - **`TB6612FNG`** (up to `1.2 A` continuous / `3.2 A` peak per channel — great for light gear motors; check stall current first!).
  - **`BTS7960`** (up to `43 A` — overkill, ice-cold, best for heavy river current motors).
- **Files touched:** None needed for `TB6612FNG` (same `IN1/IN2/PWM` pin mapping as `L298N`!).

### 4.6 Servo Auto-Dump Trash Gate
- **What it does:** Opens a hinged rear gate on the trash box from the dashboard so you can empty trash cleanly without lifting or unscrewing the box.
- **Parts:** Waterproof **`MG996R`** metal-gear servo + dedicated `5 V / 3 A` buck output (servos spike high current — don't share power directly with the ESP32 `3.3 V` rail).
- **Wiring:** Signal → **`GPIO 4`**, `VCC` → `5 V buck`, `GND` → common `GND`.
- **Files touched:** `ECOnova/ECOnova.ino` (add `/api/dump?open=0|1` endpoint + confirmation button in Trash box card).

---

## 5. Recommended Build Order

| Phase | Upgrades | Effort | Impact |
| --- | --- | --- | --- |
| **Phase 1 — Software Polish** | Heading Hold · Thumb Joystick · Auto-Collect & Stats | Low (0 parts) | Much smoother driving & demos |
| **Phase 2 — Power & Safety** | 12 V Battery Meter · Leak Sensor · Obstacle Avoidance | Low ($3–$8) | Safe multi-trip river operation |
| **Phase 3 — Smart Boat** | `DS18B20` + `TDS` Water Quality · LED Lights · Efficient Drivers | Medium ($8–$20) | Competition-grade environmental data |
| **Phase 4 — Autonomy & Range** | GPS + Compass RTH · Browser AI Trash Detection · ESP-NOW / Antenna | High ($20–$45) | Autonomous river cleanup showcase |
