#!/usr/bin/env python3
"""
Выравнивание WAV-данных на границу 512 байт (сектор SD-карты).

Зачем: старый SD-библиотечный sdfatlib читает посекторно. Если начало PCM
данных не кратно 512, то чтение куска 512 байт пересекает границу сектора,
и библиотека вынуждена читать 2 сектора вместо 1. Вставка пустого JUNK-чанка
перед data сдвигает данные на границу 512 — прошивка неизвестные чанки
пропускает (sd_manager.cpp), звук не меняется.

Использование:
    python3 align_wav.py file1.wav [file2.wav ...]

Скрипт перезаписывает файлы на месте (сначала можно скопировать).
"""

import struct
import sys

SECTOR = 512


def align_wav(path: str) -> bool:
    with open(path, "rb") as f:
        data = bytearray(f.read())

    if len(data) < 12 or data[0:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("не RIFF/WAVE")

    pos = 12
    n = len(data)
    while pos + 8 <= n:
        cid = bytes(data[pos:pos + 4])
        size = struct.unpack_from("<I", data, pos + 4)[0]

        if cid == b"data":
            data_pos = pos + 8
            if data_pos % SECTOR == 0:
                print(f"{path}: уже выровнено (data @ {data_pos})")
                return False

            # Вставляем JUNK: [ 'JUNK' ][ size(4) ][ size байт нулей ] перед data.
            # Нужно, чтобы (data_pos + 8 + size) % 512 == 0 и size был чётным.
            size = (SECTOR - ((data_pos + 8) % SECTOR)) % SECTOR
            while (data_pos + 8 + size) % SECTOR != 0 or (size % 2) != 0:
                size += 1

            junk = b"JUNK" + struct.pack("<I", size) + b"\x00" * size
            data = data[:pos] + junk + data[pos:]
            struct.pack_into("<I", data, 4, len(data) - 8)  # размер RIFF

            with open(path, "wb") as f:
                f.write(data)
            print(f"{path}: data {data_pos} -> {data_pos + 8 + size} (JUNK {size} Б)")
            return True

        pos += 8 + size + (size & 1)

    raise ValueError("data chunk не найден")


def main(argv):
    if len(argv) < 2:
        print("Использование: python3 align_wav.py file1.wav [file2.wav ...]")
        return 1
    for p in argv[1:]:
        try:
            align_wav(p)
        except Exception as e:
            print(f"{p}: ОШИБКА: {e}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
