# /// script
# dependencies = ["pyserial"]
# ///
"""
send a program to the bootrom, then act as its terminal

usage: uv run tools/send.py /dev/cu.usbserial-XXXX section4/build/uarttest.bin
"""
import sys 
import threading
import serial 

MAX = 0x30000 - 0x10054 

if len(sys.argv) != 3:
    sys.exit(__doc__)
with open(sys.argv[2], "rb") as f:
    image = f.read()
if len(image) > MAX:
    sys.exit(f"send: {len(image)} bytes, the board holds {MAX}")

port = serial.Serial(sys.argv[1], 115200)
input("press KEY0 on the board, then enter here ")
port.reset_input_buffer()

def show():
    while True:
        sys.stdout.write(port.read(1).decode("latin1"))
        sys.stdout.flush()

threading.Thread(target=show, daemon=True).start()
port.write(len(image).to_bytes(3, "little") + image)
port.flush()
print(f"sent {len(image)} bytes, ctrl-c quit")

try:
    for line in sys.stdin:
        port.write(line.encode())
except KeyboardInterrupt:
    pass
