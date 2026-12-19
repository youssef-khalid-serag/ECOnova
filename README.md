# ECOnova

River trash-collecting catamaran boat controlled over an offline ESP32 Wi-Fi access point with live video streaming, automatic full-box ramp shutoff, and an interactive 3D orientation dashboard.

## Hardware

- **Main controller:** ESP32 DevKit (`WROOM-32`) — Wi-Fi AP (`ECOnova`) + embedded web dashboard
- **Camera:** AI-Thinker `ESP32-CAM` — MJPEG stream on `http://192.168.4.100:81/stream`
- **Motor drivers:** 2× `L298N` driving 4× 12 V 300 RPM gear motors (2 rear paddle wheels + 2 front conveyor ramp motors)
- **Ultrasonic sensor:** `HC-SR04` (monitors trash box fill level and stops the ramp automatically when full)
- **IMU:** `MPU6050` (live roll, pitch, and heading driving the 3D boat model)
- **Buzzer:** 3.3 V active buzzer module (full-box alert)

## Project Structure

```text
ECOnova/
├── ECOnova/
│   └── ECOnova.ino            # Main ESP32 firmware + embedded offline dashboard
├── ECOnova_Cam/
│   └── ECOnova_Cam.ino        # AI-Thinker ESP32-CAM streaming firmware
├── preview/
│   └── econova_preview.html   # Standalone interactive UI simulator (no hardware needed)
├── .gitignore
└── README.md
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
| Active Buzzer | Signal | `4` | 3.3 V |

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
