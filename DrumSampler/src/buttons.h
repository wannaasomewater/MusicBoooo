#pragma once
//
// Кнопки: неблокирующая обработка с программным подавлением дребезга.
//

#include <Arduino.h>

class Button {
public:
  Button(uint8_t pin)
    : _pin(pin), _raw(HIGH), _stable(HIGH), _lastDebounce(0),
      _pressed(false), _released(false) {}

  void begin() {
    pinMode(_pin, INPUT_PULLUP);
  }

  // Вызывать в loop(). Обновляет флаги фронтов.
  void update() {
    _pressed = false;
    _released = false;

    bool raw = digitalRead(_pin);           // LOW = нажата (пин на GND)
    if (raw != _raw) {
      _raw = raw;
      _lastDebounce = millis();
    }

    if ((millis() - _lastDebounce) >= DEBOUNCE_MS) {
      if (raw != _stable) {
        _stable = raw;
        if (_stable == LOW) {
          _pressed = true;                  // фронт нажатия
        } else {
          _released = true;                 // фронт отпускания
        }
      }
    }
  }

  bool pressed() const { return _pressed; }     // только что нажата
  bool released() const { return _released; }   // только что отпущена
  bool isDown() const { return _stable == LOW; } // удерживается

private:
  uint8_t _pin;
  bool _raw;
  bool _stable;
  unsigned long _lastDebounce;
  bool _pressed;
  bool _released;
};
