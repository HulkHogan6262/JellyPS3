#!/usr/bin/env python3
"""Presses keys in the RPCS3 running on the virtual screen of run-rpcs3.sh, and
takes screenshots. RPCS3's default keyboard pad: q=L1 e=R1 x=Cross v=Triangle...

    rpcs3-keys.py e shot:build/tab2.png v shot:build/fr.png
"""
import ctypes
import subprocess
import sys
import time

x11, xtst = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXtst.so.6")
x11.XOpenDisplay.restype = ctypes.c_void_p
x11.XDefaultRootWindow.restype = ctypes.c_ulong
dpy = ctypes.c_void_p(x11.XOpenDisplay(None))
if not dpy:
    sys.exit("no X display")

root = ctypes.c_ulong(x11.XDefaultRootWindow(dpy))
r, parent = ctypes.c_ulong(), ctypes.c_ulong()
kids, count = ctypes.POINTER(ctypes.c_ulong)(), ctypes.c_uint()
x11.XQueryTree(dpy, root, ctypes.byref(r), ctypes.byref(parent), ctypes.byref(kids), ctypes.byref(count))


class Attr(ctypes.Structure):
    _fields_ = [("x", ctypes.c_int), ("y", ctypes.c_int), ("w", ctypes.c_int), ("h", ctypes.c_int),
                ("rest", ctypes.c_byte * 256)]


best, area = None, 0
for i in range(count.value):
    a = Attr()
    x11.XGetWindowAttributes(dpy, ctypes.c_ulong(kids[i]), ctypes.byref(a))
    if a.w * a.h > area:
        best, area = kids[i], a.w * a.h
if best:  # there is no window manager to give it the focus
    x11.XRaiseWindow(dpy, ctypes.c_ulong(best))
    x11.XSetInputFocus(dpy, ctypes.c_ulong(best), 1, 0)
    x11.XSync(dpy, 0)
    time.sleep(0.2)

for arg in sys.argv[1:]:
    if arg.startswith("shot:"):
        time.sleep(0.5)  # let the animations settle
        subprocess.run(["magick", "import", "-window", "root", arg[5:]], check=True)
        continue
    code = x11.XKeysymToKeycode(dpy, ctypes.c_ulong(x11.XStringToKeysym(arg.encode())))
    for down in (1, 0):
        xtst.XTestFakeKeyEvent(dpy, code, down, 0)
        x11.XSync(dpy, 0)
        time.sleep(0.12)
