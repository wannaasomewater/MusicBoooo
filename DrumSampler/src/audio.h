#pragma once
//
// Аудиодвижок: аппаратный ЦАП + таймер (FspTimer), микширование нескольких
// голосов, потоковое чтение WAV с SD и varispeed-ресэмплинг.
//
// Архитектура:
//  * Таймер генерирует прерывание с частотой SAMPLE_RATE. В прерывании
//    (ISR) вычисляется микс и пишется в ЦАП. Никакого SD/блокирующего кода
//    в прерывании нет.
//  * Каждый голос имеет кольцевой буфер (в кадрах). Продюсер в main loop
//    (update()) читает WAV с SD блоками и заполняет буферы.
//  * Все голоса используют ОБЩУЮ фазу (rp/frac), поэтому они всегда в лупе
//    синхронно друг с другом. Шаг фазы (step) зависит от BPM — это даёт
//    эффект ускорения/замедления с изменением высоты тона (varispeed).
//

#include <Arduino.h>
#include <SD.h>
#include <FspTimer.h>

#include "config.h"
#include "sd_manager.h"

class AudioEngine {
public:
  AudioEngine() : _rp(0), _frac(0), _step(0x10000),
                  _wp(0), _fileFrame(0), _bpf(0), _channels(0), _fileBits(0),
                  _loopFrames(0), _nativeRate(0) {}

  // Инициализация ЦАП и таймера (таймер ещё НЕ запущен).
  bool begin();

  // Запуск воспроизведения (после загрузки WAV).
  void start();

  // Обслуживание в main loop: бэкфилл вкл/выкл + заполнение буферов с SD.
  void update();

  // Привязать голос к WAV-файлу. Первый голос задаёт формат, остальные проверяются.
  WavError attachVoice(uint8_t idx, const char* path);

  // Привязать голос к PCM во внутреннем flash (моно 16-бит, формат общий).
  // HAT: не читается с SD -> не создаёт нагрузку на карту.
  WavError attachFlashVoice(uint8_t idx, const uint8_t* data, uint32_t frames);

  // Голос реально загружен (файл открыт и разобран)?
  bool voiceLoaded(uint8_t idx) const;

  // Включить/выключить голос (плавный фейд, без щелчков).
  // Включение неинициализированного голоса игнорируется.
  void setVoiceEnabled(uint8_t idx, bool enabled);
  bool voiceEnabled(uint8_t idx) const;

  // Шаг varispeed (16.16) — пишется из main loop, читается в ISR.
  void setStep(uint32_t stepFixed) { _step = stepFixed; }

  uint32_t nativeRate() const { return _nativeRate; }
  uint32_t loopFrames() const { return _loopFrames; }
  uint8_t  bytesPerFrame() const { return _bpf; }

private:
  struct Voice {
    File file;
    uint32_t dataStart;   // смещение PCM в файле
    uint32_t dataBytes;   // длина PCM в байтах
    const uint8_t* flashData;       // != nullptr: PCM во flash (моно 16-бит)
    uint8_t ring[RBUF_FRAMES * 2];  // кадры: 1 или 2 байта на кадр
    bool loaded;                    // файл успешно открыт и разобран
    volatile bool enabled;          // пользователь хочет слышать голос
    volatile bool inSync;           // кольцевой буфер заполнен и выровнен
    volatile uint16_t gain;         // текущая амплитуда 0..256 (фейд)
  };

  Voice _voices[VOICE_COUNT];
  uint8_t _scratch[RBUF_FRAMES * 2];     // временный буфер: моно-выход чтения SD
  uint8_t _rawScratch[RBUF_FRAMES * 6];  // временный буфер: сырые байты файла (стерео 24-бит)

  FspTimer _timer;
  static AudioEngine* _instance;

  volatile uint16_t _rp;     // общая фаза: индекс чтения в кольце (кадры)
  volatile uint16_t _frac;   // дробная часть фазы (16 бит)
  volatile uint32_t _step;   // шаг varispeed (16.16)

  uint16_t _wp;              // индекс записи в кольце (кадры, только main loop)
  uint32_t _fileFrame;       // следующий кадр лупа для записи (только main loop)

  uint8_t  _bpf;             // байт на моно-сэмпл в кольце (1 или 2) — общий для всех
  uint8_t  _channels;        // каналов в файле (1 или 2) — общий для всех голосов
  uint8_t  _fileBits;        // битность файла (8/16/24) — общая для всех голосов
  uint32_t _loopFrames;      // длина лупа в моно-кадрах — общая для всех голосов
  uint32_t _nativeRate;      // нативная частота сэмплов (Гц)

  static void _timerCb(timer_callback_args_t* arg);
  void render();                       // тело прерывания
  void backfill(uint8_t idx);          // выровнять и заполнить буфер при вкл.
  void fillActive();                   // продюсер: чтение SD и запись в кольца
  void readFrames(Voice& v, uint32_t frame, uint16_t n, uint8_t* dst);
  void convertSamples(const uint8_t* raw, uint8_t* dst, uint16_t frames);
};
