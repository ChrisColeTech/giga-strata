"""Drives the running app through the README GIF's story while wincap.py records it
(docs/README-MEDIA.md). Every step goes through UI Automation (uia.ps1) or posted window
messages, so no mouse or keyboard is used and the session may be disconnected.

    python scripts/readme/drive.py <pid> <capture dir> [--port 1234]

<capture dir>/raw/events.txt gets 'unix time<TAB>event<TAB>x,y,w,h' (control rectangles in capture
coordinates: screen minus the window frame's origin), which is how hero_gif.py's beats were timed.
The story: Qwen4-35B-A3B-Heretic-Q4_K_M's Model config -> Context: Custom -> 1048576 + Enter ->
Save -> Serve -> the rail's Serving -> wait for /health -> one chat request. It SAVES the model's
config (context 1M) and LOADS the model: back up %APPDATA%\\giga-strata\\models\\<model>.json first.
"""
import argparse
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

import wincap

MODEL = "Qwen4-35B-A3B-Heretic-Q4_K_M"
UIA = Path(__file__).with_name("uia.ps1")

ap = argparse.ArgumentParser()
ap.add_argument("pid", type=int)
ap.add_argument("cap", type=Path)
ap.add_argument("--port", type=int, default=1234)
A = ap.parse_args()
(A.cap / "raw").mkdir(parents=True, exist_ok=True)
EV = open(A.cap / "raw" / "events.txt", "w")
WIN, _ = wincap.main_window(A.pid)
FX, FY = wincap.frame(WIN)[:2]
URL = f"http://127.0.0.1:{A.port}"


def log(name, rect=""):
    EV.write(f"{time.time():.3f}\t{name}\t{rect}\n")
    EV.flush()
    print(name, rect, flush=True)


def uia(*args):
    out = subprocess.run(["powershell", "-ExecutionPolicy", "Bypass", "-File", str(UIA),
                          "-ProcId", str(A.pid), *args], capture_output=True, text=True).stdout.strip()
    if "-Rect" in args:
        x, y, w, h = out.split(",")
        return f"{int(x) - FX},{int(y) - FY},{w},{h}"
    if not out.startswith("OK"):
        sys.exit("uia failed: " + out)
    return out


def click(name, *more):
    log(f"click {name}", uia("-Name", name, *more, "-Rect"))
    uia("-Name", name, *more)


def chars(text):
    for ch in text:
        wincap.u32.PostMessageW(WIN, 0x0102, ord(ch), 1)  # WM_CHAR
        time.sleep(0.12)


time.sleep(3)
log("library")
time.sleep(2.5)
click(f"Model config for {MODEL}")
time.sleep(3.0)
click("Custom")
time.sleep(1.5)
field = ("-Type", "Edit", "-Name", "", "-Index", "2")  # Context tokens: the third unnamed field
log("field", uia(*field, "-Rect"))
uia(*field, "-Action", "value", "-Value", "")
log("typing")
chars("1048576")
time.sleep(0.6)
wincap.key(A.pid, 13)
log("enter")
time.sleep(4.0)
click("Save")
time.sleep(2.5)
click("Serve", "-Index", "3")  # the row of MODEL (the library is sorted by name)
time.sleep(1.6)
click("Serving")
t0 = time.time()
while True:
    try:
        urllib.request.urlopen(URL + "/health", timeout=2).read()
        break
    except OSError:
        time.sleep(0.5)
    if time.time() - t0 > 600:
        sys.exit("the server never became ready")
log("ready")
time.sleep(4)
log("request")
body = json.dumps({"messages": [{"role": "user", "content":
                   "Write a short story (about 500 words) about a lighthouse keeper who finds a map in a bottle."}],
                   "max_tokens": 900, "reasoning_effort": "none"}).encode()
req = urllib.request.Request(URL + "/v1/chat/completions", body, {"Content-Type": "application/json"})
res = json.loads(urllib.request.urlopen(req, timeout=600).read())
log("response", json.dumps(res.get("timings", {})))
time.sleep(8)
log("end")
