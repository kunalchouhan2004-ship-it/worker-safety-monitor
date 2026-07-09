import tkinter as tk
from tkinter import scrolledtext, ttk
import serial
import serial.tools.list_ports
import threading
import re
from datetime import datetime
import matplotlib.pyplot as plt
from matplotlib.backends.backend_tkagg import FigureCanvasTkAgg
from collections import deque
import winsound

# ══════════════════════════════════════════
# Configuration
# ══════════════════════════════════════════
BAUD_RATE     = 115200
MAX_POINTS    = 60       # 60 data points on graph
UPDATE_MS     = 100      # GUI refresh rate

# ══════════════════════════════════════════
# Colors
# ══════════════════════════════════════════
BG_DARK       = "#1e1e2e"
BG_CARD       = "#2a2a3e"
BG_HEADER     = "#12122a"
COLOR_GREEN   = "#00ff88"
COLOR_ORANGE  = "#ffaa00"
COLOR_RED     = "#ff4444"
COLOR_BLUE    = "#4488ff"
COLOR_WHITE   = "#ffffff"
COLOR_GRAY    = "#888899"
COLOR_YELLOW  = "#ffdd00"

class WorkerSafetyGUI:
    def __init__(self):
        self.root = tk.Tk()
        self.root.title("Worker Safety Monitor — ESP32 Dashboard")
        self.root.geometry("1100x750")
        self.root.configure(bg=BG_DARK)
        self.root.resizable(True, True)

        self.ser      = None
        self.running  = False
        self.alert_count   = 0
        self.fall_count    = 0
        self.start_time    = datetime.now()

        # Data history for graphs
        self.h2s_data   = deque([0]*MAX_POINTS, maxlen=MAX_POINTS)
        self.mq135_data = deque([0]*MAX_POINTS, maxlen=MAX_POINTS)
        self.mq7_data   = deque([0]*MAX_POINTS, maxlen=MAX_POINTS)
        self.hr_data    = deque([0]*MAX_POINTS, maxlen=MAX_POINTS)
        self.spo2_data  = deque([0]*MAX_POINTS, maxlen=MAX_POINTS)
        self.time_data  = deque(range(MAX_POINTS), maxlen=MAX_POINTS)
        self.time_counter = MAX_POINTS

        self.build_ui()
        self.update_uptime()

    # ══════════════════════════════════════
    # UI Builder
    # ══════════════════════════════════════
    def build_ui(self):
        self.build_header()
        self.build_main()
        self.build_footer()

    def build_header(self):
        header = tk.Frame(self.root, bg=BG_HEADER, pady=10)
        header.pack(fill=tk.X)

        tk.Label(header,
            text="🛡️  WORKER SAFETY MONITOR",
            font=("Segoe UI", 22, "bold"),
            fg=COLOR_YELLOW, bg=BG_HEADER
        ).pack(side=tk.LEFT, padx=20)

        tk.Label(header,
            text="ESP32 · Zephyr RTOS",
            font=("Segoe UI", 10),
            fg=COLOR_GRAY, bg=BG_HEADER
        ).pack(side=tk.LEFT)

        # Right side: uptime + alerts
        right = tk.Frame(header, bg=BG_HEADER)
        right.pack(side=tk.RIGHT, padx=20)

        tk.Label(right, text="UPTIME",
            font=("Segoe UI", 8), fg=COLOR_GRAY,
            bg=BG_HEADER).grid(row=0, column=0, padx=10)
        tk.Label(right, text="ALERTS",
            font=("Segoe UI", 8), fg=COLOR_GRAY,
            bg=BG_HEADER).grid(row=0, column=1, padx=10)
        tk.Label(right, text="FALLS",
            font=("Segoe UI", 8), fg=COLOR_GRAY,
            bg=BG_HEADER).grid(row=0, column=2, padx=10)

        self.uptime_lbl = tk.Label(right, text="00:00",
            font=("Segoe UI", 14, "bold"),
            fg=COLOR_GREEN, bg=BG_HEADER)
        self.uptime_lbl.grid(row=1, column=0, padx=10)

        self.alert_lbl = tk.Label(right, text="0",
            font=("Segoe UI", 14, "bold"),
            fg=COLOR_ORANGE, bg=BG_HEADER)
        self.alert_lbl.grid(row=1, column=1, padx=10)

        self.fall_lbl = tk.Label(right, text="0",
            font=("Segoe UI", 14, "bold"),
            fg=COLOR_RED, bg=BG_HEADER)
        self.fall_lbl.grid(row=1, column=2, padx=10)

    def build_main(self):
        main = tk.Frame(self.root, bg=BG_DARK)
        main.pack(fill=tk.BOTH, expand=True, padx=10, pady=5)

        # Left column
        left = tk.Frame(main, bg=BG_DARK)
        left.pack(side=tk.LEFT, fill=tk.BOTH, expand=False)

        self.build_connection(left)
        self.build_gas_card(left)
        self.build_health_card(left)
        self.build_fall_card(left)

        # Right column
        right = tk.Frame(main, bg=BG_DARK)
        right.pack(side=tk.RIGHT, fill=tk.BOTH, expand=True, padx=(5,0))

        self.build_graphs(right)
        self.build_log(right)

    def build_connection(self, parent):
        card = tk.Frame(parent, bg=BG_CARD,
                        relief=tk.FLAT, bd=0)
        card.pack(fill=tk.X, pady=3, padx=3,
                  ipadx=8, ipady=6)

        tk.Label(card, text="SERIAL CONNECTION",
            font=("Segoe UI", 8, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD
        ).pack(anchor=tk.W, padx=8, pady=(5,0))

        row = tk.Frame(card, bg=BG_CARD)
        row.pack(fill=tk.X, padx=8, pady=5)

        self.status_dot = tk.Label(row, text="●",
            font=("Segoe UI", 16),
            fg=COLOR_RED, bg=BG_CARD)
        self.status_dot.pack(side=tk.LEFT)

        self.status_lbl = tk.Label(row,
            text="Disconnected",
            font=("Segoe UI", 10, "bold"),
            fg=COLOR_RED, bg=BG_CARD)
        self.status_lbl.pack(side=tk.LEFT, padx=5)

        # Port dropdown
        ports = [p.device for p in
                 serial.tools.list_ports.comports()]
        self.port_var = tk.StringVar()
        if ports:
            self.port_var.set(ports[0])

        port_menu = ttk.Combobox(row,
            textvariable=self.port_var,
            values=ports if ports else ["No ports"],
            width=8, state="readonly")
        port_menu.pack(side=tk.LEFT, padx=5)

        self.conn_btn = tk.Button(row,
            text="⚡ Connect",
            command=self.toggle_connection,
            bg=COLOR_GREEN,
            fg=BG_DARK,
            font=("Segoe UI", 9, "bold"),
            relief=tk.FLAT,
            padx=12, pady=3,
            cursor="hand2")
        self.conn_btn.pack(side=tk.RIGHT, padx=5)

    def make_card(self, parent, title, width=380):
        outer = tk.Frame(parent, bg=BG_CARD)
        outer.pack(fill=tk.X, pady=3, padx=3,
                   ipadx=5, ipady=5)

        tk.Frame(outer, bg=COLOR_BLUE,
                 height=2).pack(fill=tk.X)

        tk.Label(outer, text=title,
            font=("Segoe UI", 9, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD
        ).pack(anchor=tk.W, padx=10, pady=(5,2))

        return outer

    def build_gas_card(self, parent):
        card = self.make_card(parent, "💨 GAS SENSORS")

        self.h2s_row   = self.make_sensor_row(card, "H2S",   "mV", "500 | 1000 | 3000")
        self.mq135_row = self.make_sensor_row(card, "MQ-135","mV", "1000 | 2000 | 3000")
        self.mq7_row   = self.make_sensor_row(card, "MQ-7",  "mV", "900 | 1800 | 3000")

    def make_sensor_row(self, parent, name, unit, thresholds):
        row = tk.Frame(parent, bg=BG_CARD)
        row.pack(fill=tk.X, padx=10, pady=2)

        tk.Label(row, text=f"{name}:",
            font=("Courier", 9),
            fg=COLOR_GRAY, bg=BG_CARD,
            width=7, anchor=tk.W
        ).pack(side=tk.LEFT)

        val = tk.Label(row, text=f"-- {unit}",
            font=("Segoe UI", 13, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD,
            width=10, anchor=tk.W)
        val.pack(side=tk.LEFT, padx=5)

        sts = tk.Label(row, text="⚪ Waiting",
            font=("Segoe UI", 9),
            fg=COLOR_GRAY, bg=BG_CARD)
        sts.pack(side=tk.LEFT, padx=5)

        tk.Label(row, text=thresholds,
            font=("Segoe UI", 7),
            fg="#444466", bg=BG_CARD
        ).pack(side=tk.RIGHT)

        return (val, sts)

    def build_health_card(self, parent):
        card = self.make_card(parent, "❤️ HEALTH MONITORING")

        # Heart rate row
        hr_row = tk.Frame(card, bg=BG_CARD)
        hr_row.pack(fill=tk.X, padx=10, pady=2)

        tk.Label(hr_row, text="Heart Rate:",
            font=("Courier", 9), fg=COLOR_GRAY,
            bg=BG_CARD, width=11, anchor=tk.W
        ).pack(side=tk.LEFT)

        self.hr_val = tk.Label(hr_row,
            text="-- BPM",
            font=("Segoe UI", 18, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD)
        self.hr_val.pack(side=tk.LEFT, padx=5)

        self.hr_sts = tk.Label(hr_row,
            text="⚪ Waiting",
            font=("Segoe UI", 9),
            fg=COLOR_GRAY, bg=BG_CARD)
        self.hr_sts.pack(side=tk.LEFT)

        # SpO2 row
        spo2_row = tk.Frame(card, bg=BG_CARD)
        spo2_row.pack(fill=tk.X, padx=10, pady=2)

        tk.Label(spo2_row, text="SpO2:",
            font=("Courier", 9), fg=COLOR_GRAY,
            bg=BG_CARD, width=11, anchor=tk.W
        ).pack(side=tk.LEFT)

        self.spo2_val = tk.Label(spo2_row,
            text="-- %",
            font=("Segoe UI", 18, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD)
        self.spo2_val.pack(side=tk.LEFT, padx=5)

        self.spo2_sts = tk.Label(spo2_row,
            text="⚪ Waiting",
            font=("Segoe UI", 9),
            fg=COLOR_GRAY, bg=BG_CARD)
        self.spo2_sts.pack(side=tk.LEFT)

    def build_fall_card(self, parent):
        card = self.make_card(parent, "🚨 FALL DETECTION")

        self.fall_big = tk.Label(card,
            text="✅  WORKER ACTIVE",
            font=("Segoe UI", 14, "bold"),
            fg=COLOR_GREEN, bg=BG_CARD)
        self.fall_big.pack(pady=8)

    def build_graphs(self, parent):
        card = tk.Frame(parent, bg=BG_CARD)
        card.pack(fill=tk.BOTH, expand=True,
                  pady=3, padx=3)

        tk.Frame(card, bg=COLOR_BLUE,
                 height=2).pack(fill=tk.X)

        tk.Label(card, text="📈 LIVE SENSOR TRENDS",
            font=("Segoe UI", 9, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD
        ).pack(anchor=tk.W, padx=10, pady=(5,2))

        fig, (self.ax1, self.ax2) = plt.subplots(
            2, 1, figsize=(5.5, 3.5),
            facecolor=BG_CARD)
        fig.tight_layout(pad=2.0)

        for ax in [self.ax1, self.ax2]:
            ax.set_facecolor(BG_DARK)
            ax.tick_params(colors=COLOR_GRAY,
                           labelsize=7)
            ax.spines['bottom'].set_color(COLOR_GRAY)
            ax.spines['left'].set_color(COLOR_GRAY)
            ax.spines['top'].set_visible(False)
            ax.spines['right'].set_visible(False)

        self.line_h2s,   = self.ax1.plot(
            list(self.time_data),
            list(self.h2s_data),
            color="#ff6644", lw=1.5,
            label="H2S")
        self.line_mq135, = self.ax1.plot(
            list(self.time_data),
            list(self.mq135_data),
            color="#44ff88", lw=1.5,
            label="MQ135")
        self.line_mq7,   = self.ax1.plot(
            list(self.time_data),
            list(self.mq7_data),
            color="#4488ff", lw=1.5,
            label="MQ7")

        self.ax1.set_ylabel("mV",
            color=COLOR_GRAY, fontsize=8)
        self.ax1.legend(loc="upper left",
            fontsize=7, facecolor=BG_CARD,
            labelcolor=COLOR_WHITE)
        self.ax1.set_ylim(0, 3500)

        self.line_hr,   = self.ax2.plot(
            list(self.time_data),
            list(self.hr_data),
            color="#ff4488", lw=1.5,
            label="HR(BPM)")
        self.line_spo2, = self.ax2.plot(
            list(self.time_data),
            list(self.spo2_data),
            color="#44ddff", lw=1.5,
            label="SpO2(%)")

        self.ax2.set_ylabel("Value",
            color=COLOR_GRAY, fontsize=8)
        self.ax2.legend(loc="upper left",
            fontsize=7, facecolor=BG_CARD,
            labelcolor=COLOR_WHITE)
        self.ax2.set_ylim(0, 120)

        self.canvas = FigureCanvasTkAgg(fig, card)
        self.canvas.get_tk_widget().pack(
            fill=tk.BOTH, expand=True,
            padx=5, pady=5)

        self.update_graph()

    def build_log(self, parent):
        card = tk.Frame(parent, bg=BG_CARD)
        card.pack(fill=tk.X, pady=3, padx=3)

        tk.Frame(card, bg=COLOR_ORANGE,
                 height=2).pack(fill=tk.X)

        hdr = tk.Frame(card, bg=BG_CARD)
        hdr.pack(fill=tk.X, padx=8, pady=(4,0))

        tk.Label(hdr, text="📋 ALERT LOG",
            font=("Segoe UI", 9, "bold"),
            fg=COLOR_GRAY, bg=BG_CARD
        ).pack(side=tk.LEFT)

        tk.Button(hdr, text="Clear",
            command=self.clear_log,
            bg=BG_DARK, fg=COLOR_GRAY,
            font=("Segoe UI", 8),
            relief=tk.FLAT, padx=8,
            cursor="hand2"
        ).pack(side=tk.RIGHT)

        self.log_box = scrolledtext.ScrolledText(
            card, height=6,
            font=("Courier", 8),
            bg=BG_DARK, fg=COLOR_GREEN,
            relief=tk.FLAT,
            insertbackground=COLOR_GREEN)
        self.log_box.pack(fill=tk.X,
                          padx=5, pady=5)

        # Tag colors
        self.log_box.tag_config("alert",
            foreground=COLOR_RED)
        self.log_box.tag_config("warn",
            foreground=COLOR_ORANGE)
        self.log_box.tag_config("ok",
            foreground=COLOR_GREEN)
        self.log_box.tag_config("info",
            foreground=COLOR_GRAY)

    def build_footer(self):
        footer = tk.Frame(self.root,
                          bg=BG_HEADER, pady=4)
        footer.pack(fill=tk.X, side=tk.BOTTOM)

        tk.Label(footer,
            text="Worker Safety Monitor  |  ESP32 + Zephyr RTOS  |  ADXL345 + MAX30102 + MQ Gas Sensors",
            font=("Segoe UI", 8),
            fg=COLOR_GRAY, bg=BG_HEADER
        ).pack()

    # ══════════════════════════════════════
    # Graph Update
    # ══════════════════════════════════════
    def update_graph(self):
        try:
            x = list(self.time_data)

            self.line_h2s.set_data(x,
                list(self.h2s_data))
            self.line_mq135.set_data(x,
                list(self.mq135_data))
            self.line_mq7.set_data(x,
                list(self.mq7_data))
            self.line_hr.set_data(x,
                list(self.hr_data))
            self.line_spo2.set_data(x,
                list(self.spo2_data))

            self.ax1.set_xlim(min(x), max(x)+1)
            self.ax2.set_xlim(min(x), max(x)+1)

            self.canvas.draw_idle()
        except Exception:
            pass

        self.root.after(UPDATE_MS, self.update_graph)

    # ══════════════════════════════════════
    # Uptime
    # ══════════════════════════════════════
    def update_uptime(self):
        delta = datetime.now() - self.start_time
        mins  = int(delta.total_seconds() // 60)
        secs  = int(delta.total_seconds() % 60)
        self.uptime_lbl.config(
            text=f"{mins:02d}:{secs:02d}")
        self.root.after(1000, self.update_uptime)

    # ══════════════════════════════════════
    # Connection
    # ══════════════════════════════════════
    def toggle_connection(self):
        if self.running:
            self.disconnect()
        else:
            self.connect()

    def connect(self):
        port = self.port_var.get()
        try:
            self.ser = serial.Serial(
                port, BAUD_RATE, timeout=1)
            self.running = True
            self.status_dot.config(
                fg=COLOR_GREEN)
            self.status_lbl.config(
                text="Connected",
                fg=COLOR_GREEN)
            self.conn_btn.config(
                text="⛔ Disconnect",
                bg=COLOR_RED)
            self.log_msg(
                f"✅ Connected to {port} "
                f"@ {BAUD_RATE} baud", "ok")
            threading.Thread(
                target=self.read_serial,
                daemon=True).start()
        except Exception as e:
            self.log_msg(
                f"❌ Error: {str(e)}", "alert")

    def disconnect(self):
        self.running = False
        if self.ser:
            self.ser.close()
        self.status_dot.config(fg=COLOR_RED)
        self.status_lbl.config(
            text="Disconnected", fg=COLOR_RED)
        self.conn_btn.config(
            text="⚡ Connect", bg=COLOR_GREEN)
        self.log_msg("Disconnected", "info")

    # ══════════════════════════════════════
    # Serial Reading
    # ══════════════════════════════════════
    def read_serial(self):
        while self.running:
            try:
                raw = self.ser.readline()
                line = raw.decode(
                    'utf-8', errors='ignore').strip()
                if line:
                    self.root.after(
                        0, self.parse_line, line)
            except Exception as e:
                if self.running:
                    self.root.after(0,
                        self.log_msg,
                        f"❌ {str(e)}", "alert")
                break

    # ══════════════════════════════════════
    # Parser
    # ══════════════════════════════════════
    def parse_line(self, line):
        # ── Gas Sensors ──
        g = re.search(
            r'Gas\s+\|\s+H2S:(\d+)mV\s+'
            r'MQ135:(\d+)mV\s+MQ7:(\d+)mV',
            line)
        if g:
            h2s   = int(g.group(1))
            mq135 = int(g.group(2))
            mq7   = int(g.group(3))
            self.time_counter += 1
            self.time_data.append(
                self.time_counter)
            self.h2s_data.append(h2s)
            self.mq135_data.append(mq135)
            self.mq7_data.append(mq7)
            self.update_gas(h2s, mq135, mq7)
            return

        # ── Heart Rate ──
        h = re.search(
            r'Heart\s+\|\s+BPM:(\d+)\s+'
            r'SpO2:(\d+)%',
            line)
        if h:
            bpm  = int(h.group(1))
            spo2 = int(h.group(2))
            self.hr_data.append(bpm)
            self.spo2_data.append(spo2)
            self.update_health(bpm, spo2)
            return

        # ── Fall Detection ──
        f = re.search(
            r'Fall\s+\|\s+State:(\d+)\s+'
            r'Active:(YES|NO)',
            line)
        if f:
            state  = int(f.group(1))
            active = f.group(2)
            self.update_fall(state, active)
            return

        # ── Critical Alerts ──
        if 'FALL DETECTED' in line:
            self.fall_count += 1
            self.fall_lbl.config(
                text=str(self.fall_count))
            self.alert_count += 1
            self.alert_lbl.config(
                text=str(self.alert_count))
            self.log_msg(
                "🚨🚨 FALL DETECTED! 🚨🚨",
                "alert")
            self.play_alarm()
            return

        if 'CRITICAL' in line and \
           '<err>' in line:
            self.alert_count += 1
            self.alert_lbl.config(
                text=str(self.alert_count))
            self.log_msg(
                f"🔴 {line[-70:]}", "alert")
            return

        if 'WARNING ALARM' in line or \
           'ALARM SET' in line:
            self.log_msg(
                f"⚠️ {line[-70:]}", "warn")

    # ══════════════════════════════════════
    # Sensor Display Update
    # ══════════════════════════════════════
    def update_gas(self, h2s, mq135, mq7):
        self.update_gas_row(
            h2s, self.h2s_row,   500, 1000)
        self.update_gas_row(
            mq135, self.mq135_row, 1000, 2000)
        self.update_gas_row(
            mq7, self.mq7_row,   900, 1800)

    def update_gas_row(self, mv, row, w, d):
        val_lbl, sts_lbl = row
        val_lbl.config(text=f"{mv} mV")
        if mv < w:
            val_lbl.config(fg=COLOR_GREEN)
            sts_lbl.config(
                text="✅ Safe",
                fg=COLOR_GREEN)
        elif mv < d:
            val_lbl.config(fg=COLOR_ORANGE)
            sts_lbl.config(
                text="⚠️ Warning",
                fg=COLOR_ORANGE)
        else:
            val_lbl.config(fg=COLOR_RED)
            sts_lbl.config(
                text="🔴 DANGER!",
                fg=COLOR_RED)

    def update_health(self, bpm, spo2):
        # Heart rate
        if bpm == 0:
            self.hr_val.config(
                text="-- BPM", fg=COLOR_GRAY)
            self.hr_sts.config(
                text="⚪ No finger",
                fg=COLOR_GRAY)
        elif 60 <= bpm <= 100:
            self.hr_val.config(
                text=f"{bpm} BPM",
                fg=COLOR_GREEN)
            self.hr_sts.config(
                text="✅ Normal",
                fg=COLOR_GREEN)
        elif bpm < 60:
            self.hr_val.config(
                text=f"{bpm} BPM",
                fg=COLOR_ORANGE)
            self.hr_sts.config(
                text="⚠️ Low",
                fg=COLOR_ORANGE)
        else:
            self.hr_val.config(
                text=f"{bpm} BPM",
                fg=COLOR_ORANGE)
            self.hr_sts.config(
                text="⚠️ High",
                fg=COLOR_ORANGE)

        # SpO2
        if spo2 == 0:
            self.spo2_val.config(
                text="-- %", fg=COLOR_GRAY)
            self.spo2_sts.config(
                text="⚪ No finger",
                fg=COLOR_GRAY)
        elif spo2 >= 95:
            self.spo2_val.config(
                text=f"{spo2} %",
                fg=COLOR_GREEN)
            self.spo2_sts.config(
                text="✅ Normal",
                fg=COLOR_GREEN)
        else:
            self.spo2_val.config(
                text=f"{spo2} %",
                fg=COLOR_RED)
            self.spo2_sts.config(
                text="⚠️ Low",
                fg=COLOR_RED)

    def update_fall(self, state, active):
        if state == 3:
            self.fall_big.config(
                text="🚨  FALL DETECTED!",
                fg=COLOR_RED)
        elif state == 4:
            self.fall_big.config(
                text="⚠️  WORKER INACTIVE",
                fg=COLOR_ORANGE)
        elif active == "YES":
            self.fall_big.config(
                text="✅  WORKER ACTIVE",
                fg=COLOR_GREEN)
        else:
            self.fall_big.config(
                text="⚪  MONITORING...",
                fg=COLOR_GRAY)

    # ══════════════════════════════════════
    # Alarm Sound
    # ══════════════════════════════════════
    def play_alarm(self):
        def _beep():
            for _ in range(3):
                winsound.Beep(1000, 300)
        threading.Thread(
            target=_beep, daemon=True).start()

    # ══════════════════════════════════════
    # Log
    # ══════════════════════════════════════
    def log_msg(self, msg, tag="info"):
        t = datetime.now().strftime("%H:%M:%S")
        self.log_box.insert(
            tk.END, f"[{t}] {msg}\n", tag)
        self.log_box.see(tk.END)

    def clear_log(self):
        self.log_box.delete(1.0, tk.END)

    # ══════════════════════════════════════
    # Run
    # ══════════════════════════════════════
    def run(self):
        self.root.mainloop()

# ══════════════════════════════════════════
# Entry Point
# ══════════════════════════════════════════
if __name__ == "__main__":
    app = WorkerSafetyGUI()
    app.run()