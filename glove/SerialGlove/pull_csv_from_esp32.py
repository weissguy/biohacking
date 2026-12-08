"""Download a recording from the Glove Piano ESP32 and save it as a CSV on your computer.

Setup (once):   pip3 install pyserial
Find the port:  ls /dev/cu.*        (for example /dev/cu.usbserial-0001)
Run:            python3 glove_dump.py /dev/cu.usbserial-0001 1
                (the last number is the recording: 1 = rec001.csv)

Close the Arduino Serial Monitor and Serial Plotter first, because only one
program can use the port at a time.
"""
import sys
import time

import serial

if len(sys.argv) != 3:
    sys.exit("Usage: python3 glove_dump.py <port> <recording number>")

port, n = sys.argv[1], int(sys.argv[2])

ser = serial.Serial(port, 115200, timeout=5)
time.sleep(2)                       # opening the port resets the ESP32, so wait for it to boot
ser.write(b"stop\n")                # the reset starts a new recording; stop it
time.sleep(0.5)
ser.reset_input_buffer()
ser.write(f"dump {n}\n".encode())

lines, started = [], False
while True:
    line = ser.readline().decode(errors="ignore").strip()
    print(repr(line))
    if not line:                    # timeout: nothing more is coming
        break
    if line.startswith("BEGIN"):
        started = True
        continue
    if line.startswith("END"):
        break
    if started:
        lines.append(line)

if not lines:
    sys.exit("No data received. Check the port and the recording number (send: list).")

name = f"logs/rec{n:03d}.csv"
with open(name, "w") as f:
    f.write("\n".join(lines) + "\n")
print(f"Saved {len(lines)} lines to {name}")
