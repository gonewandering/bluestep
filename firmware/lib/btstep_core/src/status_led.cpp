#include "status_led.h"

namespace led {

Pattern patternFor(const View& v) {
  if (v.fault) return {Color::Red, 150, 150};
  if (!v.supply_20v) return {Color::Blue, 100, 1900};
  if (v.starting) return {Color::Green, 100, 100};
  if (v.enabled) {
    const Color c = v.warning ? Color::Yellow : Color::Green;
    return v.moving ? Pattern{c, 100, 100} : Pattern{c, 0, 0};
  }
  return v.warning ? Pattern{Color::Yellow, 0, 0} : Pattern{Color::Blue, 0, 0};
}

Color colorAt(const Pattern& p, uint32_t now_ms) {
  if (p.on_ms == 0 && p.off_ms == 0) return p.color;
  const uint32_t period = static_cast<uint32_t>(p.on_ms) + p.off_ms;
  return (now_ms % period) < p.on_ms ? p.color : Color::Off;
}

}  // namespace led
