#pragma once

#include <cstdint>

#include "esp_err.h"

namespace printsphere {

enum class PowerKeyPress : uint8_t { kNone, kShort, kLong };

struct PowerSnapshot {
  bool available = false;
  bool battery_present = false;
  uint8_t battery_percent = 0;
  bool charging = false;
  bool usb_present = false;
  float temperature_c = 0.0f;
};

class PmuManager {
 public:
  esp_err_t initialize();
  PowerSnapshot sample() const;
  // PWR side button: the AXP2101 latches short and long presses as IRQ flags
  // (a long press fires at its IRQ level, well before the hardware power-off).
  void enable_power_key_events();
  PowerKeyPress consume_power_key_press();
  bool is_ready() const { return initialized_; }

 private:
  bool initialized_ = false;
};

}  // namespace printsphere
