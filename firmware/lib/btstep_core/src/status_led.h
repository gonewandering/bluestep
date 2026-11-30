// What the RGB LED shows for each device condition.
#pragma once

#include <cstdint>

namespace led {

// Bit 0 red, bit 1 green, bit 2 blue.
enum class Color : uint8_t {
  Off = 0, Red = 1, Green = 2, Yellow = 3, Blue = 4, Magenta = 5, Cyan = 6, White = 7,
};

struct Pattern {
  Color color = Color::Off;
  uint16_t on_ms = 0;   // 0 with off_ms 0: steady
  uint16_t off_ms = 0;
};

struct View {
  bool fault = false;         // latched fault
  bool supply_20v = false;    // VBUS in the 20 V window
  bool starting = false;      // motor rail coming up
  bool enabled = false;       // driver ready, bridge on
  bool moving = false;
  bool warning = false;       // any warning bit that needs attention
};

//   red, fast blink     fault (send "clear")
//   blue, slow blink    no 20 V supply: radio only, motor unavailable
//   blue, steady        20 V present, motor off
//   green, steady       motor enabled and holding
//   green, fast blink   moving, or the motor rail is starting
//   yellow              as green, but with a warning (lost steps, derated current...)
Pattern patternFor(const View& v);

// LED state at a given time for a pattern.
Color colorAt(const Pattern& p, uint32_t now_ms);

}  // namespace led
