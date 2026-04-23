import matplotlib.pyplot as plt

# -------- READ output.tr --------
time_ed       = []
ed            = []
latency_time  = []
latency       = []
wifi_on_time  = None
detect_time   = None
switch_time   = None

with open("output.tr") as f:
    for line in f:
        parts = line.split()
        if len(parts) < 2:
            continue

        if parts[1] == "ED":
            time_ed.append(float(parts[0]))
            ed.append(float(parts[2]))

        elif parts[1] == "SWITCH_LATENCY":
            latency_time.append(float(parts[0]))
            latency.append(float(parts[2]))

        elif parts[1] == "WIFI_ON":
            wifi_on_time = float(parts[0])

        elif parts[1] == "DETECT":
            detect_time = float(parts[0])

        elif parts[1] == "SWITCH":
            switch_time = float(parts[0])

# -------- READ throughput.tr --------
time_tp  = []
tp_kbps  = []

with open("throughput.tr") as f:
    for line in f:
        parts = line.split()
        if len(parts) == 2:
            time_tp.append(float(parts[0]))
            tp_kbps.append(float(parts[1]))

# ======== PLOT 1: Energy Detection vs Time ========
fig1, ax1 = plt.subplots(figsize=(10, 4))
ax1.plot(time_ed, ed, color="steelblue", linewidth=2, marker="o", markersize=4)
ax1.axhline(-80, color="red", linestyle="--", linewidth=1.2, label="CCA threshold (−80 dBm)")
if wifi_on_time:
    ax1.axvline(wifi_on_time, color="orange", linestyle=":", linewidth=1.5, label=f"WiFi ON  (t={wifi_on_time} s)")
if detect_time:
    ax1.axvline(detect_time, color="red", linestyle="-.", linewidth=1.5, label=f"Interference detected (t={detect_time:.1f} s)")
if switch_time:
    ax1.axvline(switch_time, color="green", linestyle="-.", linewidth=1.5, label=f"Channel switched (t={switch_time:.1f} s)")
ax1.set_xlabel("Time (s)", fontsize=12)
ax1.set_ylabel("Energy Detection (dBm)", fontsize=12)
ax1.set_title("IEEE 802.15.4 Coordinator — Energy Detection Level", fontsize=13)
ax1.legend(fontsize=9)
ax1.grid(True, alpha=0.4)
ax1.set_ylim(-110, -20)
plt.tight_layout()
plt.savefig("ed_plot.png", dpi=150)
print("Saved ed_plot.png")

# ======== PLOT 2: Zigbee Throughput vs Time ========
fig2, ax2 = plt.subplots(figsize=(10, 4))
ax2.plot(time_tp, tp_kbps, color="darkorange", linewidth=2, marker="s", markersize=4)
if wifi_on_time:
    ax2.axvline(wifi_on_time, color="orange", linestyle=":", linewidth=1.5, label=f"WiFi ON  (t={wifi_on_time} s)")
if switch_time:
    ax2.axvline(switch_time, color="green", linestyle="-.", linewidth=1.5, label=f"Channel switched (t={switch_time:.1f} s)")

# Shade interference region
if wifi_on_time and switch_time:
    ax2.axvspan(wifi_on_time, switch_time, alpha=0.12, color="red", label="Interference window")

ax2.set_xlabel("Time (s)", fontsize=12)
ax2.set_ylabel("Zigbee Throughput (kbps)", fontsize=12)
ax2.set_title("IEEE 802.15.4 Network Throughput — Interference & Recovery", fontsize=13)
ax2.set_ylim(bottom=0)
ax2.legend(fontsize=9)
ax2.grid(True, alpha=0.4)
plt.tight_layout()
plt.savefig("throughput_plot.png", dpi=150)
print("Saved throughput_plot.png")

# ======== PLOT 3: Switching Latency ========
fig3, ax3 = plt.subplots(figsize=(6, 4))
if latency_time and latency:
    ax3.bar(latency_time, latency, width=0.4, color="steelblue", edgecolor="navy")
    ax3.set_xlabel("Time (s)", fontsize=12)
    ax3.set_ylabel("Switching Latency (s)", fontsize=12)
    ax3.set_title(f"Channel Switching Latency = {latency[0]:.3f} s", fontsize=13)
    ax3.grid(True, alpha=0.4, axis="y")
plt.tight_layout()
plt.savefig("latency_plot.png", dpi=150)
print("Saved latency_plot.png")

plt.show()
