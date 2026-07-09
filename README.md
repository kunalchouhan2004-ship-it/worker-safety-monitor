# 🖥️ Worker Safety Monitor — Python GUI

Real-time dashboard for Worker Safety Monitor
running on ESP32 NodeMCU with Zephyr RTOS.

## 📋 What It Does

- Shows live sensor values every 2 seconds
- Real-time graphs for gas and health data
- Color-coded status indicators
- Alert log with timestamps
- Sound alert on PC when danger detected
- Fall counter and alert counter

## 🚀 How to Run

### Requirements
- Python 3.8+
- ESP32 connected via USB
- Worker Safety Monitor firmware flashed

### Install Dependencies
pip install -r requirements.txt

### Run
python gui.py

## 📦 Dependencies

| Library | Purpose |
|---------|---------|
| PySerial | Read ESP32 serial data |
| Matplotlib | Live sensor graphs |
| Tkinter | GUI framework (built-in) |

## 🔌 Connection

- Connect ESP32 via USB cable
- Select correct COM port in GUI
- Click Connect button
- Data updates every 2 seconds

## 🖼️ GUI Features

- Live gas sensor readings (SEN0568, MQ-135, MQ-7)
- Heart rate (BPM) and SpO2 display
- Fall detection status
- Real-time trend graphs
- Alert log with timestamps
- Sound notification on danger

## 👤 Author

**Kunal Chouhan**
GitHub: [@kunalchouhan2004-ship-it](https://github.com/kunalchouhan2004-ship-it)
