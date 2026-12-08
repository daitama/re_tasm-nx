#!/usr/bin/env python3
"""tasm-nx (2026-12-08): pictures of the running Ryujinx's window, port menus included (nfsmw_captura_* has the game's image
only). Asks the window itself to draw (PrintWindow), so other windows over it do not matter; a minimised one is put back
without taking the focus.

  python tools/ryujinx_window.py <out folder> <seconds> [<seconds> ...]   (after this script starts)"""
import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes as w

from PIL import Image

u, g = ctypes.windll.user32, ctypes.windll.gdi32
u.SetProcessDPIAware()
for f, r, a in ((u.GetWindowDC, w.HDC, [w.HWND]), (g.CreateCompatibleDC, w.HDC, [w.HDC]),
                (g.CreateCompatibleBitmap, w.HBITMAP, [w.HDC, ctypes.c_int, ctypes.c_int]),
                (g.SelectObject, w.HGDIOBJ, [w.HDC, w.HGDIOBJ]), (u.PrintWindow, w.BOOL, [w.HWND, w.HDC, w.UINT]),
                (g.GetDIBits, ctypes.c_int, [w.HDC, w.HBITMAP, w.UINT, w.UINT, ctypes.c_void_p, ctypes.c_void_p, w.UINT]),
                (g.DeleteObject, w.BOOL, [w.HGDIOBJ]), (g.DeleteDC, w.BOOL, [w.HDC]), (u.ReleaseDC, ctypes.c_int, [w.HWND, w.HDC])):
    f.restype, f.argtypes = r, a


def window():
    out = subprocess.run(['tasklist', '/fi', 'imagename eq Ryujinx.exe', '/fo', 'csv', '/nh'], capture_output=True, text=True).stdout
    pids = {int(l.split('","')[1]) for l in out.splitlines() if l.startswith('"')}
    best = [0, None]

    @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def each(h, _):
        pid = w.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(pid))
        if pid.value in pids and u.IsWindowVisible(h):
            if u.IsIconic(h):
                u.ShowWindow(h, 4)  # SW_SHOWNOACTIVATE
                time.sleep(1)
            r = w.RECT()
            u.GetWindowRect(h, ctypes.byref(r))
            area = (r.right - r.left) * (r.bottom - r.top)
            if area > best[0]:
                best[:] = [area, (h, r.right - r.left, r.bottom - r.top)]
        return True
    u.EnumWindows(each, 0)
    return best[1]


def shot(path):
    found = window()
    if not found:
        return print('no Ryujinx window')
    h, cx, cy = found
    dc = u.GetWindowDC(h)
    mem = g.CreateCompatibleDC(dc)
    bmp = g.CreateCompatibleBitmap(dc, cx, cy)
    g.SelectObject(mem, bmp)
    ok = u.PrintWindow(h, mem, 2)  # PW_RENDERFULLCONTENT
    head = (ctypes.c_uint32 * 10)(40, cx, (-cy) & 0xFFFFFFFF, 1 | 32 << 16, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(cx * cy * 4)
    g.GetDIBits(mem, bmp, 0, cy, buf, head, 0)
    Image.frombuffer('RGB', (cx, cy), buf, 'raw', 'BGRX', 0, 1).save(path)
    g.DeleteObject(bmp)
    g.DeleteDC(mem)
    u.ReleaseDC(h, dc)
    print(path, cx, cy, ok)


if __name__ == '__main__':
    start = time.time()
    os.makedirs(sys.argv[1], exist_ok=True)
    for s in map(float, sys.argv[2:]):
        time.sleep(max(0, start + s - time.time()))
        shot(os.path.join(sys.argv[1], 'window_%04d.png' % s))
