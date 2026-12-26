#!/usr/bin/env bash
#
# Установка зависимостей для Drum Sampler (Arduino UNO R4 WiFi).
# Запускать один раз:  ./setup.sh
#
set -e

echo "== Drum Sampler: установка зависимостей =="

# 1) Проверяем arduino-cli
if ! command -v arduino-cli >/dev/null 2>&1; then
  echo "arduino-cli не найден. Установите его:"
  echo "  brew install arduino-cli"
  exit 1
fi
echo "arduino-cli: $(arduino-cli version 2>/dev/null | head -1)"

# 2) Плата UNO R4 (Renesas RA4M1)
echo ">> Обновление индекса плат..."
arduino-cli core update-index
echo ">> Установка платы arduino:renesas_uno ..."
arduino-cli core install arduino:renesas_uno

# 3) Библиотека SD
echo ">> Установка библиотеки SD ..."
arduino-cli lib install SD

echo ""
echo "Готово. Теперь скомпилируйте и загрузите:"
echo "  cd DrumSampler"
echo "  arduino-cli compile -b arduino:renesas_uno:unor4wifi ."
echo "  arduino-cli compile -u -p /dev/cu.usbmodemXXXX -b arduino:renesas_uno:unor4wifi ."
