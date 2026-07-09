# 🛡️ Worker Safety Monitor

Real-time worker safety monitoring system built on ESP32 NodeMCU with Zephyr RTOS.

## 📋 What It Does

- 💨 Detects toxic gases (H2S via SEN0568, CO via MQ-7, Air Quality via MQ-135)
- ❤️ Monitors heart rate and SpO2 (MAX30102)
- 🚨 Detects falls and inactivity (ADXL345)
- 🔔 Local alarms (Buzzer + LED)
- 🖥️ Python GUI dashboard with live graphs

## 📁 Branches

| Branch | Contents |
|--------|----------|
| master | ESP32 Zephyr RTOS firmware |
| gui    | Python dashboard application |

## 🔧 Hardware Components

| Component | Model | Purpose |
|-----------|-------|---------|
| Microcontroller | ESP32 NodeMCU | Main processor + BLE |
| H2S Gas Sensor | SEN0568 | H2S gas detection |
| Air Quality Sensor | MQ-135 | CO2, NH3, Benzene detection |
| CO Gas Sensor | MQ-7 | Carbon monoxide detection |
| Heart Rate Sensor | MAX30102 | Heart rate + SpO2 monitoring |
| Accelerometer | ADXL345 | Fall detection |
| Passive Buzzer | Generic | Audio alarm |
| Red LED | 5mm | Warning indicator |
| Green LED | 5mm | System OK indicator |

**Total Cost: ~₹1330**

## 📌 Pin Configuration

| GPIO Pin | Component | Function |
|----------|-----------|----------|
| GPIO21 | MAX30102 + ADXL345 | I2C SDA |
| GPIO22 | MAX30102 + ADXL345 | I2C SCL |
| GPIO25 | Passive Buzzer | PWM Audio Alarm |
| GPIO26 | Red LED | Warning Indicator |
| GPIO27 | Green LED | System OK |
| GPIO32 | SEN0568 | ADC Channel 4 |
| GPIO33 | MQ-135 | ADC Channel 5 |
| GPIO34 | MQ-7 | ADC Channel 6 |

## 🏗️ System Architecture

ESP32 NodeMCU (Zephyr RTOS)

- ADC → SEN0568 (H2S) on GPIO32
- ADC → MQ-135 (Air Quality) on GPIO33
- ADC → MQ-7 (CO) on GPIO34
- I2C → MAX30102 (HR + SpO2) on GPIO21/22
- I2C → ADXL345 (Fall Detection) on GPIO21/22
- PWM → Buzzer on GPIO25
- GPIO → Red LED on GPIO26
- GPIO → Green LED on GPIO27
- USB Serial → Python GUI

## ⚙️ How It Works

### Gas Detection
- Three gas sensors read air quality via 12-bit ADC
- Classified into SAFE / WARNING / DANGER / CRITICAL levels
- Alarm triggers immediately when threshold is crossed
- All sensors must return SAFE before alarm clears
- Sensors require 3-minute warmup for accurate readings

| Sensor | Gas | WARNING | DANGER | CRITICAL |
|--------|-----|---------|--------|----------|
| SEN0568 | H2S | 500 mV | 900 mV | 3000 mV |
| MQ-135 | Air Quality | 1000 mV | 2000 mV | 3000 mV |
| MQ-7 | CO | 900 mV | 1800 mV | 3000 mV |

### Fall Detection
- Two-stage algorithm using ADXL345 accelerometer
- Stage 1 — Free Fall: total acceleration < 400 mg for at least 50 ms
- Stage 2 — Impact: total acceleration > 2500 mg within 500 ms
- Both stages required to confirm fall
- Inactivity detection: no movement for 10 seconds triggers alert

### Heart Rate Monitoring
- MAX30102 reads PPG signal via I2C
- 400 samples collected over 4-second window
- Peak detection algorithm calculates BPM
- Ratio-of-ratios method calculates SpO2

| Parameter | Normal | WARNING | CRITICAL |
|-----------|--------|---------|----------|
| Heart Rate | 60–100 BPM | 50–59 or 110–130 | <40 or >130 |
| SpO2 | ≥95% | 90–94% | <90% |

### Alarm System
- WARNING severity → Buzzer at 1000 Hz
- CRITICAL severity → Buzzer at 2500 Hz
- Highest severity always wins
- Per-alarm severity tracked separately

## 🖥️ Python GUI Features

- Live sensor values updated every 2 seconds
- Real-time Matplotlib graphs (gas + health trends)
- Color-coded status indicators
- Alert log with timestamps
- Sound alert on PC when danger detected
- Fall counter and alert counter

## 🚀 Getting Started

### Firmware Requirements
- Zephyr RTOS v4.3.99
- Zephyr SDK 0.17.4
- west build tool

### Build and Flash Firmware
1. Clone repository
2. Open firmware branch
3. Run:
   west build -b esp32_devkitc/esp32/procpu
   west flash

### Python GUI Requirements
- Python 3.8+
- Windows OS

### Run Python GUI
1. Switch to gui branch
2. Install requirements:
   pip install -r requirements.txt
3. Run:
   python gui.py

## 🛠️ Software Stack

| Software | Purpose |
|----------|---------|
| Zephyr RTOS v4.3.99 | Real-time operating system |
| Python 3.x | GUI application |
| Tkinter | GUI framework |
| Matplotlib | Live graphs |
| PySerial | Serial communication |

## 🧵 Multi-Threading (Zephyr RTOS)

| Thread | Poll Rate | Purpose |
|--------|-----------|---------|
| Gas Thread | 500 ms | Read ADC gas sensors |
| HR Thread | 6 seconds | Read MAX30102 |
| Fall Thread | 50 ms | Read ADXL345 |
| Main Thread | 2 seconds | Health report + GUI update |

## 📄 License

MIT License — free to use and modify

## 👤 Author

**Kunal Chouhan**  
GitHub: [@kunalchouhan2004-ship-it](https://github.com/kunalchouhan2004-ship-it)
