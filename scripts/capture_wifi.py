import sys, time, serial

PORT = "COM3"
DUR = float(sys.argv[1]) if len(sys.argv) > 1 else 40.0
KEYS = ("net_svc", "scan", "wifi", "ota", "AIBOX", "heap", "app_rt", "ui:")

deadline = time.time() + DUR
ser = None
while time.time() < deadline:
    if ser is None:
        try:
            ser = serial.Serial(PORT, 115200, timeout=0.4)
            print("[open] COM3 ok", flush=True)
        except Exception as e:
            print("[wait] %s" % e, flush=True)
            time.sleep(1.5)
            continue
    try:
        line = ser.readline().decode("utf-8", "ignore").strip()
        if line and any(k in line for k in KEYS):
            print(line, flush=True)
    except Exception as e:
        print("[lost] %s" % e, flush=True)
        try:
            ser.close()
        except Exception:
            pass
        ser = None
        time.sleep(1.0)
if ser is not None:
    ser.close()
print("[done]", flush=True)
