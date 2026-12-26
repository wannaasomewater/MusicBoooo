#!/usr/bin/env python3
"""
Понижение частоты моно-16 WAV вдвое (22050 -> 11025) с усреднением пар
(простой анти-алиасинг, как box-filter) + выравнивание на 512.

Зачем: вдвое меньше кадров в секунду -> вдвое меньше обращений к SD.
Прошивка читает sampleRate из заголовка (nativeRate) и сама пересчитает
шаг varispeed: step = (11025/22050) * (BPM/164) = 0.5 при 164 BPM —
темп остаётся прежним.

Использование:
    python3 wav_to_11025.py out_dir file1.wav [file2.wav ...]
"""

import os
import sys
import wave
from array import array


def downsample(src: str, dst: str, factor: int = 2) -> None:
    with wave.open(src, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        n = w.getnframes()
        raw = w.readframes(n)

    if ch != 1 or sw != 2:
        raise ValueError("нужен моно 16-бит WAV")
    if sr % factor != 0:
        raise ValueError(f"частота {sr} не делится на {factor}")

    a = array("h")
    a.frombytes(raw)
    cnt = len(a) // factor
    out = array("h", [0]) * cnt
    for i in range(cnt):
        s = 0
        base = i * factor
        for k in range(factor):
            s += int(a[base + k])
        out[i] = s // factor

    with wave.open(dst, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr // factor)
        w.writeframes(out.tobytes())

    print(f"{src} -> {dst}: {sr} -> {sr // factor} Гц, кадров {n} -> {cnt}")


def main(argv):
    if len(argv) < 3:
        print("Использование: python3 wav_to_11025.py out_dir file1.wav ...")
        return 1
    outdir = argv[1]
    os.makedirs(outdir, exist_ok=True)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from MusicBoooo.tools.align_wav import align_wav

    for src in argv[2:]:
        dst = os.path.join(outdir, os.path.basename(src))
        downsample(src, dst, 2)
        align_wav(dst)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
