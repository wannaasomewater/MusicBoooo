#pragma once
//
// Работа с microSD и разбор WAV-файлов.
//

#include <Arduino.h>
#include <SD.h>

enum class WavError : uint8_t {
  OK = 0,
  CARD_NOT_READY,      // карта не инициализирована
  FILE_NOT_FOUND,      // файл не найден/не открылся
  NOT_WAV,             // не RIFF/WAVE
  NOT_PCM,             // не PCM
  NOT_MONO,            // не моно
  UNSUPPORTED_BITS,    // битность не 8 и не 16
  NO_DATA,             // нет chunks fmt/data
  FORMAT_MISMATCH,     // формат отличается от остальных сэмплов
};

struct WavInfo {
  uint32_t sampleRate;
  uint16_t bitsPerSample;
  uint16_t channels;
  uint8_t  bytesPerFrame;   // = bitsPerSample / 8 (для моно)
  uint32_t dataOffset;      // смещение начала PCM в файле
  uint32_t dataBytes;       // размер PCM в байтах
};

// Инициализация SD-карты. Возвращает true при успехе.
bool sdInit();

// Открывает WAV и разбирает заголовок. При успехе file позиционирован на начало PCM.
WavError sdOpenWav(const char* path, File& file, WavInfo& info);

// Человекочитаемое описание ошибки.
const char* wavErrorText(WavError e);
