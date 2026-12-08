"""Plot a Glove Piano recording (CSV from glove_piano_save.ino / glove_dump.py).

Setup (once):  pip3 install pandas matplotlib
Run:           python3 plot_recording.py rec001.csv
Save a PNG:    python3 plot_recording.py rec001.csv --save rec001.png

Shows one panel per key pin. If the pressed_mask column has any presses, the
shaded bands mark when the sketch decided that key was pressed. If the column
is all 0s (or missing), the script just plots the voltages.
"""
import argparse

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

parser = argparse.ArgumentParser(description="Plot a Glove Piano recording.")
parser.add_argument("csv", help="recording file, for example rec001.csv")
parser.add_argument("--save", help="save the figure to this image file instead of opening a window")
args = parser.parse_args()

df = pd.read_csv(args.csv)
if len(df) < 2:
    raise SystemExit("The file has fewer than 2 samples, so there is nothing to plot.")

t = (df["t_ms"] / 1000.0).to_numpy()                      # seconds
cols = [c for c in df.columns if c.startswith(("volts_", "touch_"))]
if not cols:
    raise SystemExit("No volts_ or touch_ columns found in this file.")
is_volts = cols[0].startswith("volts_")

# pressed_mask may be all 0s while the sketch is still being tuned, or missing
if "pressed_mask" in df.columns:
    mask = pd.to_numeric(df["pressed_mask"], errors="coerce").fillna(0).astype(int).to_numpy()
else:
    mask = np.zeros(len(df), dtype=int)
has_presses = bool(mask.any())
if not has_presses:
    print("pressed_mask is all 0s, so presses are not shaded or counted.")

duration = t[-1] - t[0]
print(f"{len(df)} samples, {duration:.1f} s, about {len(df) / duration:.0f} samples per second")

fig, axes = plt.subplots(len(cols), 1, sharex=True, figsize=(10, 1.7 * len(cols) + 1))
if len(cols) == 1:
    axes = [axes]

for i, (ax, col) in enumerate(zip(axes, cols)):
    ax.plot(t, df[col].to_numpy(), linewidth=1)
    ax.set_ylabel(col.split("_", 1)[1])                   # for example GPIO4
    if is_volts:
        ax.set_ylim(-0.1, 3.5)
    if has_presses:
        pressed = ((mask >> i) & 1).astype(bool)
        ax.fill_between(t, 0, 1, where=pressed, transform=ax.get_xaxis_transform(),
                        alpha=0.2, color="tab:orange", step="post")
        presses = int((pressed[1:] & ~pressed[:-1]).sum() + pressed[0])
        ax.text(0.995, 0.85, f"{presses} presses", transform=ax.transAxes,
                ha="right", va="top", fontsize=9)
        print(f"{col}: {presses} presses")

axes[-1].set_xlabel("Time (s)")
kind = "volts" if is_volts else "raw touch counts"
fig.suptitle(f"{args.csv}  ({kind}{'; shaded = pressed' if has_presses else ''})")
fig.tight_layout()

if args.save:
    fig.savefig(args.save, dpi=150)
    print(f"Saved {args.save}")
else:
    plt.show()