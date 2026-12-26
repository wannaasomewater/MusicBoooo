#include "sd_manager.h"
#include "hardware.h"

// ---------------------------------------------------------------------------
bool sdInit() {
  // SD по SPI: CS=D10, MOSI=D11, MISO=D12, SCK=D13.
  // 4 МГц: на длинных/неаккуратных проводах надёжнее, чем скорость по умолчанию,
  // при этом хватает на стриминг 4 голосов 22050 моно 16-бит.
  if (!SD.begin(4000000, PIN_SD_CS)) {
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
static uint32_t readU32(const uint8_t* p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t readU16(const uint8_t* p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}

// ---------------------------------------------------------------------------
WavError sdOpenWav(const char* path, File& file, WavInfo& info) {
  file = SD.open(path, FILE_READ);
  if (!file) {
    return WavError::FILE_NOT_FOUND;
  }

  // RIFF-заголовок: "RIFF" + size + "WAVE"
  uint8_t hdr[12];
  if (file.read(hdr, 12) != 12) {
    file.close();
    return WavError::NOT_WAV;
  }
  if (memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
    file.close();
    return WavError::NOT_WAV;
  }

  bool haveFmt = false;
  bool haveData = false;
  uint8_t chunk[8];

  while (file.position() < file.size()) {
    if (file.read(chunk, 8) != 8) break;

    uint32_t chunkSize = readU32(chunk + 4);

    if (memcmp(chunk, "fmt ", 4) == 0) {
      // Разбираем fmt-чанк (обычно 16 байт, берём первые 16).
      uint8_t fmt[16];
      uint32_t toRead = chunkSize < 16 ? chunkSize : 16;
      if (file.read(fmt, (uint16_t)toRead) != (int)toRead) {
        file.close();
        return WavError::NOT_WAV;
      }

      uint16_t audioFormat = readU16(fmt);        // PCM = 1
      uint16_t channels = readU16(fmt + 2);
      uint32_t sampleRate = readU32(fmt + 4);
      uint16_t bits = readU16(fmt + 14);

      if (audioFormat != 1) { file.close(); return WavError::NOT_PCM; }
      if (channels != 1 && channels != 2) { file.close(); return WavError::NOT_MONO; }
      if (bits != 8 && bits != 16 && bits != 24) { file.close(); return WavError::UNSUPPORTED_BITS; }

      info.sampleRate = sampleRate;
      info.channels = channels;
      info.bitsPerSample = bits;
      info.bytesPerFrame = bits / 8;
      haveFmt = true;

      // Пропускаем оставшуюся часть fmt-чанка (если она больше 16).
      if (chunkSize > 16) {
        uint32_t skip = chunkSize - 16;
        file.seek(file.position() + skip);
      }
    } else if (memcmp(chunk, "data", 4) == 0) {
      info.dataOffset = file.position();
      info.dataBytes = chunkSize;
      haveData = true;
      break;   // данные найдены, дальше не разбираем
    } else {
      // Пропускаем неизвестный чанк (LIST, fact и т.п.) + выравнивание.
      uint32_t skip = chunkSize;
      if (chunkSize & 1u) skip++;
      file.seek(file.position() + skip);
    }
  }

  if (!haveFmt || !haveData) {
    file.close();
    return WavError::NO_DATA;
  }

  file.seek(info.dataOffset);   // позиционируемся на начало PCM
  return WavError::OK;
}

// ---------------------------------------------------------------------------
const char* wavErrorText(WavError e) {
  switch (e) {
    case WavError::OK:               return "OK";
    case WavError::CARD_NOT_READY:   return "SD card not ready";
    case WavError::FILE_NOT_FOUND:   return "file not found";
    case WavError::NOT_WAV:          return "not a RIFF/WAVE file";
    case WavError::NOT_PCM:          return "not PCM";
    case WavError::NOT_MONO:         return "unsupported channels (mono or stereo only)";
    case WavError::UNSUPPORTED_BITS: return "unsupported bit depth (use 8, 16 or 24)";
    case WavError::NO_DATA:          return "no fmt/data chunks";
    case WavError::FORMAT_MISMATCH:  return "format differs from other samples";
    default:                         return "unknown error";
  }
}
