#!/usr/bin/env python3
"""
Перевод стерео 16-бит WAV в моно 16-бит (усреднение L+R) + выравнивание на 512.

Зачем: прошивка всё равно сводит стерео в моно, но с SD при этом читаются оба
канала (вдвое больше данных). Моно-версия уменьшает поток данных вдвое.

Использование:
    python3 wav_to_mono.py out_dir file1.wav [file2.wav ...]
"""

import os
import sys
import wave
from array import array


def convert(src: str, dst: str) -> None:
    with wave.open(src, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        n = w.getnframes()
        raw = w.readframes(n)

    if sw != 2:
        raise ValueError("поддерживается только 16-бит PCM")
    if ch == 1:
        raise ValueError("файл уже моно")

    if ch == 2:
        a = array("h")
        a.frombytes(raw)
        out = array("h", [0]) * (len(a) // 2)
        for i in range(len(out)):
            out[i] = (int(a[2 * i]) + int(a[2 * i + 1])) // 2
        mono = out.tobytes()
    else:
        raise ValueError(f"неподдерживаемое число каналов: {ch}")

    with wave.open(dst, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(mono)

    print(f"{src} -> {dst}: {ch}ch -> 1ch, {sr} Гц, {n} кадров")


def main(argv):
    if len(argv) < 3:
        print("Использование: python3 wav_to_mono.py out_dir file1.wav ...")
        return 1
    outdir = argv[1]
    os.makedirs(outdir, exist_ok=True)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from MusicBoooo.tools.align_wav import align_wav

    for src in argv[2:]:
        dst = os.path.join(outdir, os.path.basename(src))
        convert(src, dst)
        align_wav(dst)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
