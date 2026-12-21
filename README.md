# ECOnova

River trash-collecting catamaran boat controlled over an offline ESP32 Wi-Fi access point with live video streaming, automatic full-box ramp shutoff, and an interactive 3D orientation dashboard.

## Hardware

- **Main controller:** ESP32 DevKit (`WROOM-32`) — Wi-Fi AP (`ECOnova`) + embedded web dashboard
- **Camera:** AI-Thinker `ESP32-CAM` — low-latency `320×240` QVGA MJPEG stream on `http://192.168.4.100:81/stream`
- **Motor drivers:** 2× `L298N` driving 4× 12 V 300 RPM gear motors (2 rear paddle wheels + 2 front conveyor ramp motors)
- **Ultrasonic sensor:** `HC-SR04` (monitors trash box fill level from `10.7 cm` empty to `3.0 cm` at `100%` full and stops the ramp automatically at `100%`)
- **IMU:** `MPU6050` (auto-recovering I²C on `GPIO 5 / 15`, live roll, pitch, and heading driving the 3D boat model)

## Project Structure

```text
ECOnova/
├── ECOnova/
│   └── ECOnova.ino            # Main ESP32 firmware + embedded offline dashboard
├── ECOnova_Cam/
│   └── ECOnova_Cam.ino        # AI-Thinker ESP32-CAM streaming firmware
├── preview/
│   └── econova_preview.html   # Standalone interactive UI simulator (no hardware needed)
├── cad/
│   ├── stl/                   # 15 3D-printable part STLs
│   ├── plates/                # 4 print plates (220×220 mm), preview & PRINT_COST.md
│   ├── dxf/                   # 5 mm laser-cut deck & ramp side plates
│   └── *.py                   # CAD, print-plate, preview & PDF generator scripts
├── docs/
│   ├── River_Cleaner_Boat_Assembly_Guide.pdf   # English step-by-step build guide
│   ├── Build_Guide_Step_by_Step_AR.pdf         # Arabic step-by-step build guide
│   └── *.png                  # Assembly, parts, laser-cut & dimension drawings
├── .gitignore
├── README.md
├── WIRING.md                  # Full power, pinout, divider diagrams & troubleshooting
└── UPGRADES.md                # Free-pin budget & step-by-step upgrade roadmap
```

## Pinout (`ECOnova.ino`)

| Component | Signal | ESP32 GPIO | Notes |
| --- | --- | --- | --- |
| L298N #1 (Left paddle) | `ENA` / `IN1` / `IN2` | `13` / `27` / `26` | Remove ENA jumper |
| L298N #1 (Right paddle) | `ENB` / `IN3` / `IN4` | `32` / `25` / `33` | Remove ENB jumper |
| L298N #2 (Ramp motor A) | `ENA` / `IN1` / `IN2` | `23` / `22` / `21` | Remove ENA jumper |
| L298N #2 (Ramp motor B) | `ENB` / `IN3` / `IN4` | `14` / `19` / `18` | Remove ENB jumper |
| `HC-SR04` | `TRIG` | `16` | 5 V VCC |
| `HC-SR04` | `ECHO` | `34` | **Use 1 kΩ / 2 kΩ voltage divider (5 V → 3.3 V)** |
| `MPU6050` | `SDA` / `SCL` | `5` / `15` | 3.3 V VCC |

Tie all grounds together (battery `GND`, both L298Ns, 5 V buck converter, ESP32 DevKit, and ESP32-CAM).

## Quick Start

1. Flash `ECOnova/ECOnova.ino` to your **ESP32 Dev Module** (Arduino IDE).
2. Flash `ECOnova_Cam/ECOnova_Cam.ino` to your **AI Thinker ESP32-CAM** (if not already flashed).
3. Power the boat and keep it still for ~1 second while the `MPU6050` calibrates.
4. Connect your phone or laptop to Wi-Fi **`ECOnova`** (password: **`cleanboat123`**).
5. Open **`http://192.168.4.1`** in your browser.
   - Tap **Full screen** on the camera card to open the cockpit control board (D-pad, Boat speed, Ramp speed, Box %, Ramp toggle).
   - Send `1`–`4` over Serial Monitor (`115200`) to test individual motors (`0` stops).

## Dashboard Preview

Open `preview/econova_preview.html` directly in any browser to test the full UI, 3D boat model, conveyor animation, fullscreen cockpit overlay, and trash box alerts without connecting to hardware.

## Documentation

- **[WIRING.md](WIRING.md)** — Power distribution, full pinout tables, `HC-SR04` voltage divider diagram, `MPU6050` GY-521 notes, `ESP32-CAM` flashing, and troubleshooting.
- **[UPGRADES.md](UPGRADES.md)** — Free ESP32 pin budget and step-by-step guides for software upgrades, 12 V battery meter, water quality sensors, obstacle avoidance, GPS Return-to-Home, browser AI trash detection, and long-range control.
- **[docs/River_Cleaner_Boat_Assembly_Guide.pdf](docs/River_Cleaner_Boat_Assembly_Guide.pdf)** — English mechanical assembly guide.
- **[docs/Build_Guide_Step_by_Step_AR.pdf](docs/Build_Guide_Step_by_Step_AR.pdf)** — Arabic step-by-step build guide.
- **[cad/plates/PRINT_COST.md](cad/plates/PRINT_COST.md)** — 3D print plate breakdown, filament weight, and estimated cost.
