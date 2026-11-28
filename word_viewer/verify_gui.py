"""Smoke test: launch the viewer, click navigation buttons, capture window shots."""
import ctypes
import os
import struct
import subprocess
import time
from ctypes import wintypes

HERE = os.path.dirname(os.path.abspath(__file__))
EXE = os.path.join(HERE, "COCAWordViewer.exe")

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32

user32.FindWindowW.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p]
user32.FindWindowW.restype = ctypes.c_void_p
user32.GetDlgItem.argtypes = [ctypes.c_void_p, ctypes.c_int]
user32.GetDlgItem.restype = ctypes.c_void_p
user32.SendMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
user32.SendMessageW.restype = ctypes.c_void_p
user32.GetWindowTextW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_int]
user32.GetWindowRect.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.RECT)]
user32.IsWindowEnabled.argtypes = [ctypes.c_void_p]
user32.SetForegroundWindow.argtypes = [ctypes.c_void_p]
gdi32.CreateCompatibleBitmap.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
gdi32.CreateCompatibleBitmap.restype = ctypes.c_void_p
gdi32.CreateCompatibleDC.argtypes = [ctypes.c_void_p]
gdi32.CreateCompatibleDC.restype = ctypes.c_void_p
user32.GetDC.argtypes = [ctypes.c_void_p]
user32.GetDC.restype = ctypes.c_void_p
user32.ReleaseDC.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
gdi32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
gdi32.SelectObject.restype = ctypes.c_void_p
gdi32.BitBlt.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                         ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int,
                         ctypes.c_uint32]
gdi32.GetDIBits.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint,
                            ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p,
                            ctypes.c_uint]
gdi32.DeleteObject.argtypes = [ctypes.c_void_p]
gdi32.DeleteDC.argtypes = [ctypes.c_void_p]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
        ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
        ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
        ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
        ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
        ("biClrImportant", wintypes.DWORD),
    ]


def screenshot(hwnd, path):
    rect = wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    x, y = rect.left, rect.top
    w, h = rect.right - rect.left, rect.bottom - rect.top
    hdc = user32.GetDC(0)
    mdc = gdi32.CreateCompatibleDC(hdc)
    bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mdc, bmp)
    gdi32.BitBlt(mdc, 0, 0, w, h, hdc, x, y, 0x00CC0020)

    bi = BITMAPINFOHEADER()
    bi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bi.biWidth, bi.biHeight = w, h
    bi.biPlanes, bi.biBitCount, bi.biCompression = 1, 32, 0
    row = ((w * 32 + 31) // 32) * 4
    bi.biSizeImage = row * h
    bits = ctypes.create_string_buffer(bi.biSizeImage)
    gdi32.GetDIBits(mdc, bmp, 0, h, bits, ctypes.byref(bi), 0)
    header = struct.pack("<2sIHHI", b"BM", 54 + ctypes.sizeof(bi) + bi.biSizeImage,
                         0, 0, 54 + ctypes.sizeof(bi))
    with open(path, "wb") as f:
        f.write(header)
        f.write(bytes(bi))
        f.write(bits.raw)
    gdi32.DeleteObject(bmp)
    gdi32.DeleteDC(mdc)
    user32.ReleaseDC(0, hdc)
    print("captured", path)


def child_text(hwnd, control_id):
    buf = ctypes.create_unicode_buffer(2048)
    user32.GetWindowTextW(user32.GetDlgItem(hwnd, control_id), buf, 2048)
    return buf.value


proc = subprocess.Popen([EXE])
try:
    time.sleep(2.0)
    hwnd = user32.FindWindowW("COCAWordViewerClass", None)
    print("window handle:", hwnd)
    if not hwnd:
        raise SystemExit("main window not created")
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.4)
    print("initial:", child_text(hwnd, 1001), "|", child_text(hwnd, 1002)[:60])
    screenshot(hwnd, os.path.join(HERE, "_shot_first.bmp"))

    for control_id, name, shot in [(1006, "next", "_shot_next.bmp"),
                                   (1006, "next", None),
                                   (1007, "last", "_shot_last.bmp"),
                                   (1004, "first", None)]:
        button = user32.GetDlgItem(hwnd, control_id)
        print("  %s enabled=%s" % (name, bool(user32.IsWindowEnabled(button))))
        user32.SendMessageW(button, 0x00F5, 0, 0)  # BM_CLICK
        time.sleep(0.25)
        print("after %-5s -> %s | %s" % (name, child_text(hwnd, 1001),
                                         child_text(hwnd, 1002)[:60]))
        if shot:
            screenshot(hwnd, os.path.join(HERE, shot))
finally:
    proc.terminate()
    proc.wait(timeout=5)
