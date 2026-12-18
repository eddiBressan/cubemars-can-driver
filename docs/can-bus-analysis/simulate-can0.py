import numpy as np
import matplotlib.pyplot as plt

BITRATE = 1_000_000.0
BITS_NOM = 142.0          # frame esteso 29-bit, 8 byte (medio)
BITS_WC = 160.0           # worst-case bit-stuffing
EMI_RETRY_FACTOR = 1.02   # +2% ritrasmissioni da disturbi EMI

# (Nome, frame/s totali)
scenarios = [
    ("Prudente\n(50/50/20 Hz)", (4*50 + 4*50 + 8*20) * 2),
    ("Bilanciato\n(100/50/25 Hz)", (4*100 + 4*50 + 8*25) * 2),
    ("Periodic RX 100Hz\n+ TX Bilanciato", (16*100) + (4*100 + 4*50 + 8*25)),
    ("Stress Uniform\n(100 Hz tutti)", 16 * 100 * 2),
    ("Stress Alto\n(200 Hz tutti)", 16 * 200 * 2),
]

labels = [s[0] for s in scenarios]
fps = np.array([s[1] for s in scenarios], dtype=float)
load_nom = (fps * BITS_NOM / BITRATE) * 100
load_wc = (fps * BITS_WC * EMI_RETRY_FACTOR / BITRATE) * 100

plt.style.use("seaborn-v0_8-whitegrid")
fig, (ax1, ax2, ax3) = plt.subplots(1, 3, figsize=(17, 5.2), dpi=150)

# --- Pannello 1: Saturazione per scenario ---
x = np.arange(len(labels))
w = 0.36
b1 = ax1.bar(x - w/2, load_nom, w, label="Nominale (~142 bit/frame)", color="#1f77b4")
b2 = ax1.bar(x + w/2, load_wc, w, label="Worst-case (160 bit + 2% EMI)", color="#d62728", alpha=0.85)
ax1.axhline(50, color="#2ca02c", ls="--", lw=1.4, label="Soglia ideale (50%)")
ax1.axhline(65, color="#ff7f0e", ls="--", lw=1.4, label="Limite max (65%)")
ax1.axhline(100, color="black", ls=":", lw=1.1)

for bar in b1:
    h = bar.get_height()
    ax1.text(bar.get_x() + bar.get_width()/2, h + 1.5, f"{h:.1f}%", ha="center", va="bottom", fontsize=7.5)
for bar in b2:
    h = bar.get_height()
    ax1.text(bar.get_x() + bar.get_width()/2, h + 1.5, f"{h:.1f}%", ha="center", va="bottom", fontsize=7.5)

ax1.set_xticks(x)
ax1.set_xticklabels(labels, fontsize=8)
ax1.set_ylabel("Occupazione bus can0 [%]")
ax1.set_title("1. Saturazione can0 (16 motori @ 1 Mbps)", fontweight="bold")
ax1.set_ylim(0, 118)
ax1.legend(fontsize=7.5, loc="upper left")

# --- Pannello 2: Ripartizione traffico (Barre impilate) ---
modes = ["Bilanciato\n(Multi-Rate)", "Uniform\n(100 Hz tutti)"]
traz = np.array([4*100*2, 4*100*2]) * BITS_NOM / BITRATE * 100
ster = np.array([4*50*2,  4*100*2]) * BITS_NOM / BITRATE * 100
sosp = np.array([8*25*2,  8*100*2]) * BITS_NOM / BITRATE * 100

ax2.bar(modes, traz, width=0.5, label="Trazione (4x AKA10-9)", color="#1f77b4")
ax2.bar(modes, ster, width=0.5, bottom=traz, label="Sterzo (4x AK45-36)", color="#ff7f0e")
ax2.bar(modes, sosp, width=0.5, bottom=traz + ster, label="Sospensioni (8x AK60-6)", color="#2ca02c")
ax2.axhline(50, color="#d62728", ls="--", lw=1.2, label="Soglia ideale (50%)")

totals = traz + ster + sosp
for i, tot in enumerate(totals):
    ax2.text(i, tot + 1.2, f"{tot:.1f}%", ha="center", va="bottom", fontweight="bold", fontsize=9)

ax2.set_ylabel("Contributo al carico [%]")
ax2.set_title("2. Impatto del Multi-Rate per sottosistema", fontweight="bold")
ax2.set_ylim(0, 62)
ax2.legend(fontsize=7.8, loc="upper left")

# --- Pannello 3: Latenza worst-case TX+RX (Burst vs TDMA Pacing) ---
motors = np.arange(1, 17)
frame_ms = (BITS_NOM / BITRATE) * 1000.0
lat_burst = motors * 2 * frame_ms                    # coda progressiva 1..16
lat_paced = np.full_like(motors, 2 * frame_ms + 0.05, dtype=float)

ax3.bar(motors, lat_burst, color="#d62728", alpha=0.8, label="Invio Burst (for loop)")
ax3.plot(motors, lat_paced, "o-", color="#2ca02c", lw=2, markersize=4.5, label="TDMA Pacing (slot 300 µs)")
ax3.set_xticks(np.arange(1, 17, 1))
ax3.set_xlabel("Indice motore nella sequenza")
ax3.set_ylabel("Ritardo bus worst-case [ms]")
ax3.set_title("3. Latenza di coda TX+RX su can0", fontweight="bold")
ax3.legend(fontsize=8, loc="upper left")

plt.tight_layout()
plt.savefig("docs/can-bus-analysis/can0_feasibility.png")
print("Salvato can0_feasibility.png")