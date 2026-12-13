"""
通过 USB 串口抓取 AIBOX 实时屏幕画面并保存为 PNG（纯 Python 标准库 + pyserial，零 Pillow 依赖）。
用法：python scripts/screenshot.py [COM3] [output.png]
"""
import base64
import struct
import sys
import time
import zlib
import serial


def write_png_rgb(path: str, width: int, height: int, rgb_bytes: bytes) -> None:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)  # filter type 0
        raw.extend(rgb_bytes[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def rgb565_to_rgb888(data: bytes) -> bytes:
    out = bytearray(len(data) // 2 * 3)
    j = 0
    for i in range(0, len(data), 2):
        v = data[i] | (data[i + 1] << 8)
        r = ((v >> 11) & 0x1F) * 255 // 31
        g = ((v >> 5) & 0x3F) * 255 // 63
        b = (v & 0x1F) * 255 // 31
        out[j] = r
        out[j + 1] = g
        out[j + 2] = b
        j += 3
    return bytes(out)


def main() -> int:
    port = sys.argv[1] if len(sys.argv) > 1 else "COM3"
    out_path = sys.argv[2] if len(sys.argv) > 2 else "desk-companion/screenshot.png"

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 0.5
    ser.write_timeout = 1.0
    ser.dtr = False
    ser.rts = False
    ser.open()

    ser.reset_input_buffer()
    ser.write(b'@AIBOX:{"t":"shot"}\n')
    ser.flush()

    w, h = 0, 0
    rows = {}
    deadline = time.time() + 12.0
    started = False

    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", "ignore").strip()
        if line.startswith("@AIBOX_SHOT_BEGIN "):
            parts = line.split()
            w, h = int(parts[1]), int(parts[2])
            started = True
        elif started and line.startswith("@AIBOX_SHOT_ROW "):
            parts = line.split(" ", 2)
            if len(parts) == 3:
                try:
                    y = int(parts[1])
                    raw_row = base64.b64decode(parts[2])
                    if len(raw_row) == w * 2:
                        rows[y] = raw_row
                except Exception:
                    pass
        elif started and line == "@AIBOX_SHOT_END":
            break

    ser.close()

    if not started or w <= 0 or h <= 0 or len(rows) < int(h * 0.9):
        print(f"SHOT_FAIL started={started} size={w}x{h} rows={len(rows)}/{h}")
        return 1

    rgb = bytearray()
    last_row = b"\x00" * (w * 3)
    for y in range(h):
        if y in rows:
            last_row = rgb565_to_rgb888(rows[y])
        rgb.extend(last_row)

    write_png_rgb(out_path, w, h, bytes(rgb))
    print(f"SHOT_OK {out_path} ({w}x{h}, {len(rows)} rows)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
