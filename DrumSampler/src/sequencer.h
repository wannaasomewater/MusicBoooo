#pragma once
//
// Sequencer: чтение BPM с потенциометра, сглаживание и расчёт шага varispeed.
//

#include <Arduino.h>
#include <math.h>
#include "config.h"
#include "hardware.h"

class Sequencer {
public:
  Sequencer() : _bpm((float)BPM_REF), _nativeRate(0), _step(0x10000),
                _init(false), _lastUpdate(0) {}

  void setNativeRate(uint32_t rate) { _nativeRate = rate; }

  // Вызывать в loop(). Читает АЦП не чаще BPM_UPDATE_MS и пересчитывает шаг.
  void update() {
    unsigned long now = millis();
    if (now - _lastUpdate < BPM_UPDATE_MS) return;
    _lastUpdate = now;

    int raw = analogRead(PIN_BPM);
    float target = (float)BPM_MIN +
                   ((float)raw / 1023.0f) * (float)(BPM_MAX - BPM_MIN);

    if (!_init) {
      _bpm = target;
      _init = true;
    } else {
      _bpm += (target - _bpm) * BPM_SMOOTH;   // EMA-сглаживание
    }

    recomputeStep();
  }

  // Шаг varispeed в фиксированной точке 16.16.
  uint32_t step() const { return _step; }

  float bpm() const { return _bpm; }

private:
  void recomputeStep() {
    if (_nativeRate == 0) {
      _step = 0x10000;   // 1.0 (до загрузки WAV)
      return;
    }
    // step = (nativeRate / SAMPLE_RATE) * (bpm / BPM_REF)
    float f = ((float)_nativeRate / (float)SAMPLE_RATE) *
              (_bpm / (float)BPM_REF) * 65536.0f;
    if (f < 1.0f) f = 1.0f;
    _step = (uint32_t)lroundf(f);
  }

  float _bpm;
  uint32_t _nativeRate;
  uint32_t _step;
  bool _init;
  unsigned long _lastUpdate;
};
