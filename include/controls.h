#pragma once
#include <Arduino.h>
#include "pins.h"

// Enkoder kwadraturowy na przerwaniach; drgania styków znoszą się w tablicy przejść
class Encoder {
public:
  Encoder(uint8_t s1, uint8_t s2, bool activeHigh) : _s1(s1), _s2(s2), _invert(activeHigh ? 3 : 0) {}
  void begin();
  int32_t steps() const { return _steps; }  // ząbki

private:
  static void isr(void* arg);
  uint8_t read() const;  // bity S1, S2; 1 = styk rozwarty
  uint8_t _s1, _s2, _invert;
  uint8_t _state = 3;
  int8_t _acc = 0;
  volatile int32_t _steps = 0;
};

class Button {
public:
  explicit Button(uint8_t pin, bool activeHigh = false) : _pin(pin), _activeHigh(activeHigh) {}
  void begin();
  bool update();  // true, gdy stan się zmienił; wywoływać w pętli
  bool down() const { return _down; }

private:
  uint8_t _pin;
  bool _activeHigh;
  bool _down = false, _last = false;
  uint32_t _since = 0;
};
