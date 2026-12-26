#include "audio.h"
#include "hardware.h"
#include "dac.h"

// Определение статического члена (указатель на единственный экземпляр).
AudioEngine* AudioEngine::_instance = nullptr;

// ---------------------------------------------------------------------------
// begin(): инициализация ЦАП и таймера. Таймер настраивается, но НЕ запускается —
// запуск происходит в start() после загрузки WAV, чтобы фаза стартовала с нуля.
// ---------------------------------------------------------------------------
bool AudioEngine::begin() {
  _instance = this;

  // Сброс состояния голосов: ни один ещё не загружен.
  for (uint8_t i = 0; i < VOICE_COUNT; i++) {
    _voices[i].loaded = false;
    _voices[i].enabled = false;
    _voices[i].inSync = false;
    _voices[i].gain = 0;
    _voices[i].flashData = nullptr;
  }

  // --- ЦАП (A0) ---
  _dac12[0].init();   // настройка + open + start ЦАП

  // --- Таймер (периодическое прерывание SAMPLE_RATE) ---
  uint8_t type;
  int8_t ch = FspTimer::get_available_timer(type);
  if (ch < 0) {
    return false;
  }

  if (!_timer.begin(TIMER_MODE_PERIODIC, type, (uint8_t)ch,
                    (float)SAMPLE_RATE, 0.0f, &AudioEngine::_timerCb)) {
    return false;
  }
  _timer.setup_overflow_irq(12);   // приоритет прерывания
  if (!_timer.open()) {
    return false;
  }
  // Таймер ещё не запущен (start()).
  return true;
}

// ---------------------------------------------------------------------------
void AudioEngine::start() {
  _timer.start();
}

// ---------------------------------------------------------------------------
// Прерывание таймера: смешать голоса и записать в ЦАП.
// ---------------------------------------------------------------------------
void AudioEngine::_timerCb(timer_callback_args_t*) {
  if (_instance) {
    _instance->render();
  }
}

// ---------------------------------------------------------------------------
void AudioEngine::render() {
  uint16_t rp = _rp;
  uint16_t frac = _frac;
  uint16_t i1 = (rp + 1) & (RBUF_FRAMES - 1);
  uint8_t bpf = _bpf;

  int32_t mix = 0;

  for (uint8_t i = 0; i < VOICE_COUNT; i++) {
    Voice& v = _voices[i];

    // --- плавный фейд (без щелчков) ---
    uint16_t g = v.gain;
    int32_t target = (v.enabled && v.inSync) ? GAIN_MAX : 0;
    if (g < target) {
      g += RAMP_STEP;
      if (g > target) g = target;
    } else if (g > target) {
      g -= RAMP_STEP;
      if (g < target) g = target;
    }
    v.gain = g;

    // --- чтение + линейная интерполяция ---
    if (v.inSync && g > 0 && bpf != 0) {
      int32_t s0, s1;
      if (bpf == 1) {
        // 8-бит беззнаковый PCM -> знаковый в 16-битной шкале
        s0 = ((int32_t)v.ring[rp] - 128) << 8;
        s1 = ((int32_t)v.ring[i1] - 128) << 8;
      } else {
        // 16-бит знаковый PCM (little-endian)
        s0 = (int32_t)(int16_t)((uint16_t)v.ring[rp * 2] |
                                ((uint16_t)v.ring[rp * 2 + 1] << 8));
        s1 = (int32_t)(int16_t)((uint16_t)v.ring[i1 * 2] |
                                ((uint16_t)v.ring[i1 * 2 + 1] << 8));
      }
      // Линейная интерполяция (int64 — аппаратный SMULL на Cortex-M4).
      int32_t s = s0 + (int32_t)(((int64_t)(s1 - s0) * frac) >> 16);
      mix += (s * (int32_t)g) >> 8;
    }
  }

  // --- продвижение фазы ---
  uint32_t p = ((uint32_t)rp << 16) | frac;
  p += _step;
  _rp = (uint16_t)((p >> 16) & (RBUF_FRAMES - 1));
  _frac = (uint16_t)(p & 0xFFFF);

  // --- микс -> 12-битный ЦАП (центр 2048) ---
  mix >>= MASTER_SHIFT;
  int32_t dac = 2048 + (mix >> 4);
  if (dac < 0) dac = 0;
  if (dac > 4095) dac = 4095;
  _dac12[0].set((uint16_t)(dac << 4));
}

// ---------------------------------------------------------------------------
// Обслуживание в main loop.
// ---------------------------------------------------------------------------
void AudioEngine::update() {
  if (_loopFrames == 0) {
    return;   // WAV ещё не загружены
  }

  // 1) Состояния голосов: вкл -> бэкфилл, выкл + фейд завершён -> off.
  for (uint8_t i = 0; i < VOICE_COUNT; i++) {
    Voice& v = _voices[i];
    if (v.enabled && !v.inSync) {
      backfill(i);
    } else if (!v.enabled && v.inSync && v.gain == 0) {
      noInterrupts();
      v.inSync = false;
      interrupts();
    }
  }

  // 2) Продюсер: заполнение колец активных голосов.
  fillActive();
}

// ---------------------------------------------------------------------------
// Включение голоса: заполняем кольцо текущим окном лупа, чтобы голос вошёл
// в фазу синхронно с остальными.
// ---------------------------------------------------------------------------
void AudioEngine::backfill(uint8_t idx) {
  Voice& v = _voices[idx];
  if (!v.loaded) {
    return;   // не загружен — включать нельзя (фиксим «писк» с пустого файла)
  }

  uint16_t rp0 = _rp;            // снимок (ISR продолжает продвигать _rp)
  uint16_t wp0 = _wp;            // стабильно во время этого вызова
  uint32_t fileFrame0 = _fileFrame;  // стабильно

  uint16_t depth = (wp0 - rp0) & (RBUF_FRAMES - 1);

  if (depth > 0) {
    uint32_t consumerFrame =
        (fileFrame0 - depth + _loopFrames) % _loopFrames;

    // Читаем [consumerFrame, fileFrame0) из файла голоса (с учётом заворота лупа).
    readFrames(v, consumerFrame, depth, _scratch);

    // Копируем в кольцо по кадрам (индекс кадра маскируется на RBUF_FRAMES).
    for (uint16_t k = 0; k < depth; k++) {
      uint16_t fidx = (rp0 + k) & (RBUF_FRAMES - 1);
      uint8_t* dst = &v.ring[fidx * _bpf];
      const uint8_t* src = &_scratch[k * _bpf];
      dst[0] = src[0];
      if (_bpf == 2) dst[1] = src[1];
    }
  }

  // Публикуем голос (все записи в ring видны после volatile-флага).
  noInterrupts();
  v.inSync = true;
  interrupts();
}

// ---------------------------------------------------------------------------
// Продюсер: читаем с SD блоками и пишем в кольца всех активных голосов.
// ---------------------------------------------------------------------------
void AudioEngine::fillActive() {
  for (;;) {
    uint16_t used = (_wp - _rp) & (RBUF_FRAMES - 1);
    uint16_t space = (RBUF_FRAMES - 1) - used;
    if (space < CHUNK_FRAMES) {
      break;   // буфер почти полон — ждём, пока ISR потребит данные
    }

    uint32_t frame = _fileFrame;
    for (uint8_t i = 0; i < VOICE_COUNT; i++) {
      if (_voices[i].inSync) {
        readFrames(_voices[i], frame, CHUNK_FRAMES, _scratch);
        for (uint16_t k = 0; k < CHUNK_FRAMES; k++) {
          uint16_t fidx = (_wp + k) & (RBUF_FRAMES - 1);
          uint8_t* dst = &_voices[i].ring[fidx * _bpf];
          const uint8_t* src = &_scratch[k * _bpf];
          dst[0] = src[0];
          if (_bpf == 2) dst[1] = src[1];
        }
      }
    }

    _wp = (_wp + CHUNK_FRAMES) & (RBUF_FRAMES - 1);
    _fileFrame = (_fileFrame + CHUNK_FRAMES) % _loopFrames;
  }
}

// ---------------------------------------------------------------------------
// Чтение n кадров из файла голоса, начиная с кадра `frame` (с заворотом лупа).
// ---------------------------------------------------------------------------
void AudioEngine::readFrames(Voice& v, uint32_t frame, uint16_t n, uint8_t* dst) {
  if (v.flashData != nullptr) {
    // Голос из flash: просто копируем моно 16-бит (с заворотом лупа).
    uint16_t done = 0;
    while (done < n) {
      uint32_t f = (frame + done) % _loopFrames;
      uint16_t run = (uint16_t)(n - done);
      if (run > (_loopFrames - f)) {
        run = (uint16_t)(_loopFrames - f);
      }
      memcpy(dst + (uint32_t)done * _bpf,
             v.flashData + (uint32_t)f * _bpf,
             (size_t)run * _bpf);
      done += run;
    }
    return;
  }

  uint16_t fileBpf = _channels * (_fileBits / 8);   // байт на кадр В ФАЙЛЕ
  uint16_t done = 0;
  while (done < n) {
    uint32_t f = (frame + done) % _loopFrames;
    uint16_t run = (uint16_t)(n - done);
    if (run > (_loopFrames - f)) {
      run = (uint16_t)(_loopFrames - f);
    }
    uint16_t rawBytes = run * fileBpf;
    v.file.seek(v.dataStart + f * fileBpf);
    int got = v.file.read(_rawScratch, rawBytes);
    if (got < 0) got = 0;
    if (got < (int)rawBytes) {
      // Недочитали (сбой SD) — недостающее заполняем тишиной, а не мусором.
      memset(_rawScratch + got, (_bpf == 1) ? 0x80 : 0x00, rawBytes - (size_t)got);
    }
    convertSamples(_rawScratch, dst + (uint32_t)done * _bpf, run);
    done += run;
  }
}

// ---------------------------------------------------------------------------
// Декодирование одного сэмпла из файла (8/16/24-бит) в знаковый int32.
// ---------------------------------------------------------------------------
static int32_t decodeSample(const uint8_t* p, uint8_t bs) {
  if (bs == 1) {
    return p[0];   // 8-бит беззнаковый 0..255
  } else if (bs == 2) {
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));   // 16-бит знаковый
  } else {
    // 24-бит знаковый little-endian + знаковое расширение
    int32_t v = (int32_t)p[0] | ((int32_t)p[1] << 8) | ((int32_t)p[2] << 16);
    if (v & 0x800000) v |= 0xFF000000;
    return v;
  }
}

// ---------------------------------------------------------------------------
// Преобразование сырых байтов файла в моно-сэмплы формата кольца.
// raw: frames файловых кадров; dst: frames моно-сэмплов (_bpf байт каждый).
// ---------------------------------------------------------------------------
void AudioEngine::convertSamples(const uint8_t* raw, uint8_t* dst, uint16_t frames) {
  const uint8_t bs = _fileBits / 8;   // байт на сэмпл в файле (1/2/3)
  for (uint16_t i = 0; i < frames; i++) {
    const uint8_t* p = raw + (uint32_t)i * _channels * bs;
    int32_t L = decodeSample(p, bs);
    int32_t R = (_channels == 2) ? decodeSample(p + bs, bs) : L;

    if (_bpf == 1) {
      // 8-бит беззнаковый (только когда файл 8-бит)
      dst[i] = (uint8_t)((L + R) / 2);
    } else {
      // 16-бит знаковый: 24-бит -> усредняем и отбрасываем младший байт
      int32_t mono = (bs == 3) ? ((L + R) >> 9) : ((L + R) / 2);
      int16_t s = (int16_t)mono;
      dst[i * 2]     = (uint8_t)(s & 0xFF);
      dst[i * 2 + 1] = (uint8_t)((s >> 8) & 0xFF);
    }
  }
}

// ---------------------------------------------------------------------------
WavError AudioEngine::attachVoice(uint8_t idx, const char* path) {
  File f;
  WavInfo info;
  WavError e = sdOpenWav(path, f, info);
  if (e != WavError::OK) {
    return e;
  }

  // Первый голос задаёт общий формат; остальные должны совпадать.
  if (_loopFrames == 0) {
    _fileBits = info.bitsPerSample;      // битность файла: 8/16/24
    _channels = info.channels;           // каналов в файле: 1/2
    _bpf = (_fileBits == 8) ? 1 : 2;     // формат кольца: 8-бит или 16-бит
    _loopFrames = info.dataBytes / (_channels * (info.bitsPerSample / 8));
    _nativeRate = info.sampleRate;
  } else {
    if (info.bitsPerSample != _fileBits ||
        info.channels != _channels ||
        info.sampleRate != _nativeRate ||
        (info.dataBytes / (info.channels * (info.bitsPerSample / 8))) != _loopFrames) {
      f.close();
      return WavError::FORMAT_MISMATCH;
    }
  }

  Voice& v = _voices[idx];
  v.file = f;                       // File без деструктора — владение переходит сюда
  v.dataStart = info.dataOffset;
  v.dataBytes = info.dataBytes;
  v.flashData = nullptr;

  // Тишина в кольце: 8 бит -> 0x80 (центр), 16 бит -> 0.
  memset(v.ring, (_bpf == 1) ? 0x80 : 0x00, sizeof(v.ring));
  v.enabled = false;
  v.inSync = false;
  v.gain = 0;
  v.loaded = true;

  return WavError::OK;
}

// ---------------------------------------------------------------------------
// Flash-голос (HAT): PCM лежит в памяти программ (моно 16-бит, little-endian).
// Не использует SD. Формат должен совпадать с остальными голосами.
// ---------------------------------------------------------------------------
WavError AudioEngine::attachFlashVoice(uint8_t idx, const uint8_t* data, uint32_t frames) {
  if (idx >= VOICE_COUNT) {
    return WavError::FORMAT_MISMATCH;
  }

  if (_loopFrames == 0) {
    // SD-голоса ещё не задали формат — задаём его по flash-голосу.
    _bpf = 2;
    _channels = 1;
    _fileBits = 16;
    _loopFrames = frames;
    _nativeRate = 11025;
  } else if (_bpf != 2 || frames != _loopFrames) {
    return WavError::FORMAT_MISMATCH;
  }

  Voice& v = _voices[idx];
  v.flashData = data;
  memset(v.ring, 0x00, sizeof(v.ring));   // 16-бит тишина = 0
  v.enabled = false;
  v.inSync = false;
  v.gain = 0;
  v.loaded = true;

  return WavError::OK;
}

// ---------------------------------------------------------------------------
bool AudioEngine::voiceLoaded(uint8_t idx) const {
  return (idx < VOICE_COUNT) ? _voices[idx].loaded : false;
}

void AudioEngine::setVoiceEnabled(uint8_t idx, bool enabled) {
  if (idx < VOICE_COUNT && _voices[idx].loaded) {
    _voices[idx].enabled = enabled;
  }
}

bool AudioEngine::voiceEnabled(uint8_t idx) const {
  return (idx < VOICE_COUNT) ? _voices[idx].enabled : false;
}
