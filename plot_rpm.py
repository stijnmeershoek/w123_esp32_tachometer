"""Plot rpm and raw_rpm over time, with a slider to cut off the start or end.

Usage:
    python plot_rpm.py                  # reads data_new_2.csv
    python plot_rpm.py other_file.csv
"""
import csv
import math
import sys

import matplotlib.pyplot as plt
from matplotlib.widgets import RangeSlider

# Part of the recording shown when the window opens, in seconds.
# None means the very start / very end.
START_S = None
END_S = None


def to_number(text):
    """Empty cells become NaN, which shows up as a gap in the line."""
    return float(text) if text else math.nan


path = sys.argv[1] if len(sys.argv) > 1 else "data.csv"

time_s, rpm, raw_rpm = [], [], []
rejected_total = 0

with open(path, newline="") as file:
    for row in csv.DictReader(file):
        time_s.append(int(row["ms"]) / 1000)  # milliseconds -> seconds
        rpm.append(to_number(row["rpm"]))
        raw_rpm.append(to_number(row["raw_rpm"]))
        rejected_total += int(row["rejected"])

fig, ax = plt.subplots(figsize=(14, 6))
fig.subplots_adjust(left=0.07, right=0.97, top=0.93, bottom=0.18)

# raw_rpm is drawn first so the rpm line sits on top of it.
ax.plot(time_s, raw_rpm, color="#eb6834", linewidth=1, label="Raw RPM")
ax.plot(time_s, rpm, color="#2a78d6", linewidth=1.8, label="RPM")

ax.set_title("RPM vs raw RPM", loc="left")
ax.set_title(f"Rejected: {rejected_total}", loc="right", fontsize=11)
ax.set_xlabel("Time (s)")
ax.set_ylabel("RPM")
ax.grid(True, color="#e5e5e5", linewidth=0.8)
ax.spines[["top", "right"]].set_visible(False)
ax.legend(loc="upper left", frameon=False)

start = time_s[0] if START_S is None else START_S
end = time_s[-1] if END_S is None else END_S


def show_range(limits):
    """Show only the chosen time range and fit the height to it."""
    low, high = limits
    if high <= low:
        return
    ax.set_xlim(low, high)
    visible = [
        value
        for t, a, b in zip(time_s, rpm, raw_rpm)
        if low <= t <= high
        for value in (a, b)
        if not math.isnan(value)
    ]
    top = max(visible, default=0)
    ax.set_ylim(0, top * 1.05 if top > 0 else 1)
    fig.canvas.draw_idle()


slider_area = fig.add_axes((0.15, 0.04, 0.7, 0.04))
slider = RangeSlider(
    slider_area,
    "Show (s)",
    time_s[0],
    time_s[-1],
    valinit=(start, end),
    valfmt="%.1f",
)
slider.on_changed(show_range)
show_range((start, end))

plt.show()
