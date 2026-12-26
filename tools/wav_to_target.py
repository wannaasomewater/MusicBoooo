#!/usr/bin/env python3
"""
Конвертация WAV (float32/stereo, напр. 48 кГц) в наш формат:
моно, 16-бит PCM, 11025 Гц, ровно 64536 кадров (5.854 с), data @ 512.

Нужны numpy и scipy.
    python3 wav_to_target.py out.wav in.wav
"""

import os
import sys
import wave

import numpy as np
from scipy.io import wavfile
from scipy.signal import resample_poly

TARGET_SR = 11025
TARGET_FRAMES = 64536  # 5.854 c — как у kick/snare/bass


def convert(src: str, dst: str) -> None:
    sr, x = wavfile.read(src)
    print(f"{src}: {sr} Гц, dtype={x.dtype}, shape={x.shape}")

    if x.dtype == np.int16:
        x = x.astype(np.float64) / 32768.0
    elif x.dtype == np.int32:
        x = x.astype(np.float64) / 2147483648.0
    else:
        x = x.astype(np.float64)

    if x.ndim == 2:
        x = x.mean(axis=1)  # стерео -> моно (L+R)/2

    peak = float(np.max(np.abs(x))) if len(x) else 0.0
    print(f"  моно: {len(x)} кадров, peak={peak:.4f}")

    if sr != TARGET_SR:
        g = int(np.gcd(sr, TARGET_SR))
        x = resample_poly(x, TARGET_SR // g, sr // g)

    if len(x) > TARGET_FRAMES:
        x = x[:TARGET_FRAMES]
    elif len(x) < TARGET_FRAMES:
        x = np.pad(x, (0, TARGET_FRAMES - len(x)))

    if peak > 0.999:
        x = x / peak * 0.999

    y = np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2")

    with wave.open(dst, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(TARGET_SR)
        w.writeframes(y.tobytes())

    print(f"  -> {dst}: 11025 Гц, 16 бит, моно, {TARGET_FRAMES} кадров")

    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from MusicBoooo.tools.align_wav import align_wav
    align_wav(dst)


def main(argv):
    if len(argv) != 3:
        print("Использование: python3 wav_to_target.py out.wav in.wav")
        return 1
    convert(argv[2], argv[1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
