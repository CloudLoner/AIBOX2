import sys, time, serial

PORT = "COM3"
DUR = float(sys.argv[1]) if len(sys.argv) > 1 else 60.0
SKIP = ("rst:", "clk_drv", "ets Jun", "load:", "entry ", "configsip", "mode:DIO")

deadline = time.time() + DUR
ser = None
while time.time() < deadline:
    if ser is None:
        try:
            ser = serial.Serial(PORT, 115200, timeout=0.3)
            print("[open]", flush=True)
        except Exception:
            time.sleep(1.2)
            continue
    try:
        line = ser.readline().decode("utf-8", "ignore").strip()
        if line and not line.startswith(SKIP):
            print(line, flush=True)
    except Exception as e:
        print("[lost] %s" % e, flush=True)
        try:
            ser.close()
        except Exception:
            pass
        ser = None
        time.sleep(0.8)
if ser is not None:
    ser.close()
print("[done]", flush=True)
