#!/usr/bin/env python3
"""
Upload full 6,910-glyph GB2312 Chinese fonts (cn14.bin -> slot 64, cn16.bin -> slot 65)
into AIBOX 11MB FATFS /storage via lossless PSRAM-buffered @AIBOX protocol.
"""
import base64
import os
import sys
import time
import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = [
    (96, os.path.join(REPO, "desk-companion", "dist", "fonts", "cn14.bin")),
    (97, os.path.join(REPO, "desk-companion", "dist", "fonts", "cn16.bin")),
]


def upload_one(ser: serial.Serial, slot: int, path: str):
    data = open(path, "rb").read()
    name = os.path.basename(path)
    print(f"Uploading {name} ({len(data)/1024:.1f} KB) -> slot {slot} ...", flush=True)
    ser.reset_input_buffer()
    ser.write(f'@AIBOX:{{"t":"apf_begin","slot":{slot}}}\n'.encode("utf-8"))
    ser.flush()
    time.sleep(0.05)

    chunk = 252
    total_chunks = (len(data) + chunk - 1) // chunk
    for idx, off in enumerate(range(0, len(data), chunk)):
        b64 = base64.b64encode(data[off:off + chunk]).decode("ascii")
        line = f'@AIBOX:{{"t":"apf_chunk","slot":{slot},"b64":"{b64}"}}\n'.encode("ascii")
        ser.write(line)
        if (idx & 3) == 3:
            ser.flush()
            time.sleep(0.010)
        if (idx + 1) % 800 == 0 or (idx + 1) == total_chunks:
            print(f"  {name}: {idx+1}/{total_chunks} chunks ({(idx+1)*100//total_chunks}%)", flush=True)

    ser.flush()
    time.sleep(0.05)
    ser.write(f'@AIBOX:{{"t":"apf_end","slot":{slot}}}\n'.encode("utf-8"))
    ser.flush()

    # Wait up to 4s for ESP32 confirmation log
    t0 = time.time()
    while time.time() - t0 < 4.0:
        line = ser.readline().decode("utf-8", "ignore").strip()
        if line:
            print("  [AIBOX]", line, flush=True)
            if "Saved /storage/" in line or "Loaded /storage/" in line:
                time.sleep(0.3)
                break


def main():
    ser = serial.Serial()
    ser.port = PORT
    ser.baudrate = 115200
    ser.timeout = 0.4
    ser.dtr = False
    ser.rts = False
    ser.open()
    time.sleep(0.2)
    try:
        for slot, path in FONTS:
            upload_one(ser, slot, path)
    finally:
        ser.close()
    print("Done uploading full GB2312 Chinese fonts to /storage!")


if __name__ == "__main__":
    main()
