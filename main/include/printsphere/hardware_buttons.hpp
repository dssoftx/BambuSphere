#pragma once

#include <atomic>
#include <cstdint>

namespace printsphere {

class PmuManager;

// The AMOLED 1.75's two side buttons, as actions. PWR (the upper button, read
// through the AXP2101): press = next page, hold = main page (a much longer hold
// stays the PMU's own hardware power-off). BOOT (the lower button, GPIO0):
// press = screen off / on, hold = chamber light.
enum class HardwareButtonEvent : uint8_t {
  kNone = 0,
  kNextPage = 1,
  kMainPage = 2,
  kScreenToggle = 3,
  kLightToggle = 4,
};

class HardwareButtons {
 public:
  // Starts a small polling task. A no-op on hardware without the buttons.
  void start(PmuManager* pmu);
  // false: PWR short = next page, PWR long = main, BOOT short = screen, BOOT hold = light.
  // true:  BOOT short = next page, BOOT hold = main, PWR short = screen, PWR long = light.
  void set_swapped(bool swapped) { swapped_ = swapped; }
  // One pending event (oldest kind first), or kNone.
  HardwareButtonEvent consume();
  bool has_pending() const { return pending_.load() != 0U; }

 private:
  static void task_entry(void* arg);
  void run();
  void push(HardwareButtonEvent event);

  PmuManager* pmu_ = nullptr;
  bool started_ = false;
  bool swapped_ = false;
  std::atomic<uint32_t> pending_{0};
};

// The one instance (the main loop's wait polls it to react without delay).
HardwareButtons& hardware_buttons();

}  // namespace printsphere
