"""Records the app's window for the README GIF (docs/README-MEDIA.md).

    python scripts/readme/wincap.py size <pid> <w> <h>       # the main window's visible frame to w x h px at (15, 0)
    python scripts/readme/wincap.py cap <pid> <out.mkv> <ctl> # record until <ctl> says 'stop'
    python scripts/readme/wincap.py key <pid> <vk>            # post a key (13 = Enter) to the main window

cap: PrintWindow (PW_RENDERFULLCONTENT) of the process's visible windows, the main window first and any
other window over it at its offset, at the main window's own size, piped raw to ffmpeg (FFV1). <out>.times
gets 'index<TAB>unix time' per frame. <ctl> holds the frame rate (default 12) or 'stop'. PrintWindow, not a
screen copy: it works while the window is covered or off screen, and in a disconnected session.
"""
import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

u32, g32, dwm = ctypes.windll.user32, ctypes.windll.gdi32, ctypes.windll.dwmapi
u32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))  # per-monitor v2: physical pixels
FF = os.environ.get("FFMPEG") or (
    r"C:\ffmpeg\bin\ffmpeg.exe" if Path(r"C:\ffmpeg\bin\ffmpeg.exe").exists() else "ffmpeg")
TITLE = "Giga Strata"


def frame(h):
    """The visible frame (DWMWA_EXTENDED_FRAME_BOUNDS): the window rect minus its invisible borders."""
    r = wt.RECT()
    dwm.DwmGetWindowAttribute(h, 9, ctypes.byref(r), ctypes.sizeof(r))
    return r.left, r.top, r.right, r.bottom


def windows(pid):
    out = []

    @ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
    def cb(h, _):
        p = wt.DWORD()
        u32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and u32.IsWindowVisible(h) and not u32.IsIconic(h):
            r = frame(h)
            if r[2] - r[0] > 50 and r[3] - r[1] > 50:
                out.append(h)
        return True
    u32.EnumWindows(cb, 0)  # z-order, topmost first
    return out


def main_window(pid):
    ws = windows(pid)
    buf = ctypes.create_unicode_buffer(256)
    for h in ws:
        u32.GetWindowTextW(h, buf, 256)
        if buf.value == TITLE:
            return h, ws
    sys.exit(f"no '{TITLE}' window in process {pid}")


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [("biSize", wt.DWORD), ("biWidth", wt.LONG), ("biHeight", wt.LONG), ("biPlanes", wt.WORD),
                ("biBitCount", wt.WORD), ("biCompression", wt.DWORD), ("biSizeImage", wt.DWORD),
                ("biXPelsPerMeter", wt.LONG), ("biYPelsPerMeter", wt.LONG), ("biClrUsed", wt.DWORD),
                ("biClrImportant", wt.DWORD)]


def grab(h):
    """The window's visible frame as an image, and the frame's screen rectangle."""
    wr = wt.RECT()
    u32.GetWindowRect(h, ctypes.byref(wr))
    w, hh = wr.right - wr.left, wr.bottom - wr.top
    sdc = u32.GetDC(0)
    dc = g32.CreateCompatibleDC(sdc)
    bmp = g32.CreateCompatibleBitmap(sdc, w, hh)
    g32.SelectObject(dc, bmp)
    u32.PrintWindow(h, dc, 2)
    bi = BITMAPINFOHEADER(ctypes.sizeof(BITMAPINFOHEADER), w, -hh, 1, 32, 0, 0, 0, 0, 0, 0)
    data = ctypes.create_string_buffer(w * hh * 4)
    g32.GetDIBits(dc, bmp, 0, hh, data, ctypes.byref(bi), 0)
    g32.DeleteObject(bmp)
    g32.DeleteDC(dc)
    u32.ReleaseDC(0, sdc)
    img = Image.frombuffer("RGB", (w, hh), data, "raw", "BGRX", 0, 1)
    f = frame(h)
    return img.crop((f[0] - wr.left, f[1] - wr.top, f[2] - wr.left, f[3] - wr.top)), f


def size(pid, w, h):
    m, _ = main_window(pid)
    u32.ShowWindow(m, 9)  # SW_RESTORE
    wr, f = wt.RECT(), frame(m)
    u32.GetWindowRect(m, ctypes.byref(wr))
    bl, bt = f[0] - wr.left, f[1] - wr.top
    br, bb = wr.right - f[2], wr.bottom - f[3]
    u32.MoveWindow(m, 15 - bl, 0 - bt, w + bl + br, h + bt + bb, True)
    time.sleep(0.5)
    print("frame", frame(m))


def key(pid, vk):
    m, _ = main_window(pid)
    u32.PostMessageW(m, 0x0100, vk, 0x001C0001)  # WM_KEYDOWN
    u32.PostMessageW(m, 0x0101, vk, 0xC01C0001)  # WM_KEYUP


def cap(pid, out, ctl):
    ctl = Path(ctl)
    m, _ = main_window(pid)
    ow, oh = grab(m)[0].size
    ff = subprocess.Popen([FF, "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24",
                           "-s", f"{ow}x{oh}", "-r", "12", "-i", "-", "-c:v", "ffv1", out],
                          stdin=subprocess.PIPE)
    n = 0
    with open(out + ".times", "w") as times:
        while True:
            c = ctl.read_text().strip() if ctl.exists() else "12"
            if c == "stop":
                break
            t0 = time.time()
            base, mf = grab(m)
            _, ws = main_window(pid)
            for h in reversed([x for x in ws if x != m]):  # bottom-most first
                im, f = grab(h)
                base.paste(im, (f[0] - mf[0], f[1] - mf[1]))
            if base.size != (ow, oh):
                base = base.resize((ow, oh), Image.BILINEAR)
            ff.stdin.write(base.tobytes())
            times.write(f"{n}\t{t0:.3f}\n")
            times.flush()
            n += 1
            time.sleep(max(0.0, 1 / float(c) - (time.time() - t0)))
    ff.stdin.close()
    ff.wait()
    print("frames", n)


if __name__ == "__main__":
    a = sys.argv
    if len(a) == 5 and a[1] == "size":
        size(int(a[2]), int(a[3]), int(a[4]))
    elif len(a) == 5 and a[1] == "cap":
        cap(int(a[2]), a[3], a[4])
    elif len(a) == 4 and a[1] == "key":
        key(int(a[2]), int(a[3]))
    else:
        sys.exit(__doc__)
