//
// Drum Sampler — главный модуль (setup/loop и связывание модулей).
// Arduino UNO R4 WiFi (Renesas RA4M1).
//
// Органы управления:
//   KICK   (D2, синяя)  -> kick.wav
//   SNARE  (D3, красная)-> snare.wav
//   BASS   (D4, зелёная)-> bass.wav
//   SAMPLE (D5, жёлтая) -> sample.wav
//   BPM    (A1)         -> темп 40..240 BPM (varispeed)
//

#include <Arduino.h>

#include "hardware.h"
#include "config.h"
#include "buttons.h"
#include "sd_manager.h"
#include "sequencer.h"
#include "audio.h"
#include "hat_pcm.h"

// ---------------------------------------------------------------------------
Button kickButton(PIN_KICK);
Button snareButton(PIN_SNARE);
Button bassButton(PIN_BASS);
Button sampleButton(PIN_SAMPLE);

AudioEngine audio;
Sequencer sequencer;

static const char* const kSampleFiles[VOICE_COUNT] = {
  FILE_KICK, FILE_SNARE, FILE_BASS, FILE_SAMPLE
};
static const char* const kSampleNames[VOICE_COUNT] = {
  "KICK", "SNARE", "BASS", "HAT"
};

// Состояние SD и автоповтора (карта может «просыпаться» с задержкой).
static bool sdReady = false;
static bool voicesLoaded = false;
static unsigned long lastSdRetry = 0;

// ---------------------------------------------------------------------------
// Несколько попыток инициализации SD (на случай «просыпания» карты).
static bool tryInitSd() {
  for (int attempt = 0; attempt < 3; attempt++) {
    if (sdInit()) {
      return true;
    }
    delay(150);
  }
  return false;
}

// ---------------------------------------------------------------------------
// Загрузка всех WAV-голосов. Вызывается один раз, когда SD готова.
static void loadVoices() {
  int loaded = 0;

  // KICK, SNARE, BASS — с SD.
  for (int i = 0; i < VOICE_COUNT - 1; i++) {
    WavError e = audio.attachVoice(i, kSampleFiles[i]);
    if (e == WavError::OK) {
      Serial.print(F("  [OK] "));
      Serial.print(kSampleNames[i]);
      Serial.print(F("  "));
      Serial.println(kSampleFiles[i]);
      loaded++;
    } else {
      Serial.print(F("  [ERR] "));
      Serial.print(kSampleNames[i]);
      Serial.print(F(": "));
      Serial.println(wavErrorText(e));
    }
  }

  // HAT — из внутреннего flash (SD не нужен, SD-нагрузки не добавляет).
  WavError eh = audio.attachFlashVoice(VOICE_COUNT - 1, HAT_PCM, HAT_PCM_FRAMES);
  if (eh == WavError::OK) {
    Serial.println(F("  [OK] HAT  (flash)"));
    loaded++;
  } else {
    Serial.print(F("  [ERR] HAT: "));
    Serial.println(wavErrorText(eh));
  }

  if (loaded == 0) {
    Serial.println(F("ERROR: no valid WAV found. Format: mono/stereo PCM 8/16/24-bit."));
  } else {
    sequencer.setNativeRate(audio.nativeRate());
  }
  voicesLoaded = true;
}

// ---------------------------------------------------------------------------
// Переключение голоса с понятным логом (и защитой от «незагруженных» сэмплов).
static void toggleVoice(uint8_t idx, const __FlashStringHelper* name) {
  if (!audio.voiceLoaded(idx)) {
    Serial.print(name);
    Serial.println(F(": not loaded (file missing)"));
    return;
  }
  audio.setVoiceEnabled(idx, !audio.voiceEnabled(idx));
  Serial.print(name);
  Serial.println(audio.voiceEnabled(idx) ? F("ON") : F("OFF"));
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  // Небольшая пауза только в setup(), чтобы успел подняться Serial-мост
  // (ESP32) и пользователь открыл монитор. В основном цикле delay() нет.
  delay(500);

  Serial.println(F("== Drum Sampler =="));

  kickButton.begin();
  snareButton.begin();
  bassButton.begin();
  sampleButton.begin();

  if (!audio.begin()) {
    Serial.println(F("ERROR: audio init failed"));
  } else {
    Serial.println(F("Audio: DAC + timer OK"));
  }

  // --- MicroSD + WAV ---
  if (tryInitSd()) {
    Serial.println(F("SD: OK"));
    sdReady = true;
    loadVoices();
  } else {
    Serial.println(F("ERROR: SD init failed. Check card & wiring (CS=D10)."));
  }

  audio.start();
  Serial.println(F("Ready. Press pads to toggle loops."));
}

// ---------------------------------------------------------------------------
void loop() {
  // --- Автовосстановление SD: если карта не поднялась — пробуем снова ---
  if (!sdReady) {
    unsigned long now = millis();
    if (now - lastSdRetry >= 2000) {
      lastSdRetry = now;
      if (tryInitSd()) {
        Serial.println(F("SD: OK (recovered)"));
        sdReady = true;
        if (!voicesLoaded) {
          loadVoices();
        }
      }
    }
  }

  // --- Кнопки ---
  kickButton.update();
  snareButton.update();
  bassButton.update();
  sampleButton.update();

  if (kickButton.pressed()) {
    toggleVoice(0, F("KICK"));
  }
  if (snareButton.pressed()) {
    toggleVoice(1, F("SNARE"));
  }
  if (bassButton.pressed()) {
    toggleVoice(2, F("BASS"));
  }
  if (sampleButton.pressed()) {
    toggleVoice(3, F("HAT"));
  }

  // --- BPM ---
  sequencer.update();
  audio.setStep(sequencer.step());

  // --- Аудио (продюсер: чтение SD + заполнение буферов) ---
  audio.update();

  // --- Периодический вывод BPM (для отладки) ---
  static unsigned long lastStatus = 0;
  if (millis() - lastStatus >= 2000) {
    lastStatus = millis();
    Serial.print(F("BPM="));
    Serial.println((int)sequencer.bpm());
  }
}
