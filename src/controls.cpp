#include "controls.h"
#include <soc/gpio_struct.h>

static inline IRAM_ATTR uint8_t level(uint8_t pin) {
  return (pin < 32 ? GPIO.in >> pin : GPIO.in1.val >> (pin - 32)) & 1;
}

uint8_t IRAM_ATTR Encoder::read() const { return (level(_s1) << 1 | level(_s2)) ^ _invert; }

void IRAM_ATTR Encoder::isr(void* arg) {
  static const DRAM_ATTR int8_t DELTA[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  auto* e = static_cast<Encoder*>(arg);
  const uint8_t now = e->read();
  const int8_t d = DELTA[e->_state << 2 | now];
  e->_state = now;
  e->_acc += d;
  if (now == 3) {  // pozycja spoczynkowa: oba styki rozwarte
    if (e->_acc >= 2) e->_steps = e->_steps + 1;
    else if (e->_acc <= -2) e->_steps = e->_steps - 1;
    e->_acc = 0;
  }
}

void Encoder::begin() {
  const uint8_t mode = _invert ? INPUT_PULLDOWN : INPUT_PULLUP;
  pinMode(_s1, mode);
  pinMode(_s2, mode);
  delay(2);
  _state = read();
  attachInterruptArg(_s1, isr, this, CHANGE);
  attachInterruptArg(_s2, isr, this, CHANGE);
}

void Button::begin() { pinMode(_pin, _activeHigh ? INPUT_PULLDOWN : INPUT_PULLUP); }

bool Button::update() {
  const bool now = digitalRead(_pin) == (_activeHigh ? HIGH : LOW);
  if (now != _last) {
    _last = now;
    _since = millis();
  }
  if (now == _down || millis() - _since < 20) return false;
  _down = now;
  return true;
}
