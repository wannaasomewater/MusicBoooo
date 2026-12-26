#pragma once
//
// Аппаратная конфигурация пинов.
// ВНИМАНИЕ: не менять распиновку без явного согласования — она привязана к схеме.
//

// --- Кнопки (подключены между пином и GND, используются INPUT_PULLUP) ---
#define PIN_KICK     2     // синяя   -> kick.wav
#define PIN_SNARE    3     // красная -> snare.wav
#define PIN_BASS     4     // зелёная -> bass.wav
#define PIN_SAMPLE   5     // жёлтая  -> sample.wav

// --- Потенциометр BPM ---
#define PIN_BPM      A1    // средняя ножка на A1 (5V / GND по краям)

// --- MicroSD (SPI) ---
#define PIN_SD_CS    10    // CS
// MOSI=D11, MISO=D12, SCK=D13 — используются стандартной библиотекой SD.

// --- Аудиовыход ---
#define PIN_DAC      A0    // выход 12-битного ЦАП RA4M1 -> вход R PAM8403

// --- Имена WAV-файлов на SD (маленькими буквами, как на карте) ---
#define FILE_KICK     "kick.wav"
#define FILE_SNARE    "snare.wav"
#define FILE_BASS     "bass.wav"
#define FILE_SAMPLE   "hat.wav"
