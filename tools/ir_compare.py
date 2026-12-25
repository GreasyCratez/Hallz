#!/usr/bin/env python3
"""Compares impulse responses: ours (tests/ir_render.cpp) against recordings of a real unit.

    python tools/ir_compare.py --ours build/ir                       a table of our own programs
    python tools/ir_compare.py --ours build/ir --ref <folder>        side by side, for every WAV of the same name in both folders
    python tools/ir_compare.py --ours build/ir --ref <folder> --map names.json      { "our file": "their file" }

Per file: RT60 per octave (T30 of the Schroeder curve), EDT, build-up (when the 20 ms loudness peaks), clarity C80, spectrum per octave (dB,
1 kHz = 0) and echo density at 20 / 60 ms (1 = as dense as noise). Needs numpy. Reads 16 / 24 / 32 bit and float WAV. Nothing is downloaded: the
recordings are yours to provide, and are never added to this repo.
"""
import argparse
import json
import os
import struct
import sys

import numpy as np

BANDS = (125, 250, 500, 1000, 2000, 4000, 8000)


def load(path):
    with open(path, "rb") as f:
        b = f.read()
    if b[:4] != b"RIFF":
        sys.exit("not a WAV file: " + path)
    at, fmt, data = 12, None, b""
    while at + 8 <= len(b):
        name, size = b[at:at + 4], struct.unpack("<I", b[at + 4:at + 8])[0]
        if name == b"fmt ":
            fmt = struct.unpack("<HHIIHH", b[at + 8:at + 24])
            if fmt[0] == 0xFFFE:
                fmt = (struct.unpack("<H", b[at + 32:at + 34])[0],) + fmt[1:]
        elif name == b"data":
            data = b[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    kind, ch, fs, _, _, bits = fmt
    if kind == 3:
        x = np.frombuffer(data, "<f4" if bits == 32 else "<f8").astype(float)
    elif bits == 24:
        u = np.frombuffer(data[:len(data) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
        x = ((u[:, 0] | u[:, 1] << 8 | u[:, 2] << 16) ^ 0x800000).astype(float) / 8388608.0 - 1.0
    else:
        x = np.frombuffer(data, "<i%d" % (bits // 8)).astype(float) / 2.0 ** (bits - 1)
    return x[:len(x) // ch * ch].reshape(-1, ch), fs


def band(x, fs, fc):
    n = len(x) * 2
    f = np.fft.rfftfreq(n, 1 / fs)
    u = np.log2(np.maximum(f, 1e-3) / fc)
    g = np.where(np.abs(u) < 0.6, np.where(np.abs(u) < 0.4, 1.0, np.cos((np.abs(u) - 0.4) / 0.2 * np.pi / 2)), 0.0)
    return np.fft.irfft(np.fft.rfft(x, n, axis=0) * g[:, None], n, axis=0)[:len(x)]


def slope(x, fs, hi, lo):
    c = np.cumsum((x ** 2).sum(1)[::-1])[::-1]
    d = 10 * np.log10(c / c[0] + 1e-30)
    k = np.where((d <= hi) & (d >= lo))[0]
    return -60.0 / np.polyfit(k / fs, d[k], 1)[0] if len(k) > 16 else float("nan")


def density(x, fs, t):
    h, c = int(0.010 * fs), int(t * fs)
    a = x[max(0, c - h):c + h, 0]
    if len(a) < h or not a.any():
        return float("nan")
    w = np.hanning(len(a))
    return float((w * (np.abs(a) > np.sqrt((w * a * a).sum() / w.sum()))).sum() / w.sum() / 0.3173)


def measure(path):
    x, fs = load(path)
    p = (x ** 2).sum(1)
    start = int(np.argmax(p > p.max() * 1e-4))                      # the first sound: predelay and converter delay do not count
    x = x[start:]
    k = int(0.020 * fs)
    e = np.convolve((x ** 2).sum(1), np.ones(k) / k, "same")
    c80 = int(0.08 * fs)
    q = (x ** 2).sum(1)
    out = dict(first=1000 * start / fs, edt=slope(x, fs, -0.1, -10), top=1000 * float(np.argmax(e)) / fs, c80=10 * np.log10(q[:c80].sum() / max(q[c80:].sum(), 1e-20)),
               d20=density(x, fs, 0.02), d60=density(x, fs, 0.06), rt=[], sp=[])
    for fc in BANDS:
        if fc * 1.4 > fs / 2:
            continue
        b = band(x, fs, fc)
        out["rt"].append(slope(b, fs, -5, -35))
        out["sp"].append(10 * np.log10((b ** 2).sum() / fc + 1e-30))
    out["sp"] = [v - out["sp"][3] for v in out["sp"]]
    return out


def line(n, m):
    print("%-24s first %5.0f ms  top %4.0f ms  EDT %5.2f  C80 %+5.1f  density %.2f %.2f\n    RT60 %s\n    dB   %s" % (
        n[:24], m["first"], m["top"], m["edt"], m["c80"], m["d20"], m["d60"], " ".join("%6.2f" % v for v in m["rt"]), " ".join("%+6.1f" % v for v in m["sp"])))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ours", required=True)
    ap.add_argument("--ref")
    ap.add_argument("--map")
    a = ap.parse_args()
    names = json.load(open(a.map, encoding="utf-8")) if a.map else {}
    print("octaves: " + " ".join("%6d" % f for f in BANDS))
    seen = 0
    for f in sorted(os.listdir(a.ours)):
        if not f.lower().endswith(".wav"):
            continue
        n = os.path.splitext(f)[0]
        r = os.path.join(a.ref, os.path.splitext(names.get(n, n))[0] + ".wav") if a.ref else None
        if r and not os.path.isfile(r):
            continue
        seen += 1
        m = measure(os.path.join(a.ours, f))
        line(n, m)
        if r:
            q = measure(r)
            line("  reference", q)
            off = [100 * (x / y - 1) for x, y in zip(m["rt"], q["rt"])]
            print("    RT60 off by %s %%, tone by %.1f dB rms" % (" ".join("%+.0f" % v for v in off), float(np.sqrt(np.mean((np.array(m["sp"][:len(q["sp"])]) - np.array(q["sp"][:len(m["sp"])])) ** 2)))))
    if not seen:
        sys.exit("no WAV files" + (" with the same name in both folders" if a.ref else ""))


if __name__ == "__main__":
    main()
